# xnulinux → x86_64 / Tahoe 26: feasibility report (Phase 0)

As of 2026-12-06. This phase only read and queried; nothing was installed, built or changed on the test machine.
`AFK-surf/xnulinux` @ `448198f` was cloned into `xnulinux/`. The upstream tree listings of
`apple-oss-distributions/xnu` were read through the GitHub API without downloading source code.

This report describes the state **before** any implementation work. For what has happened since, see [README.md](README.md).
The milestone plan in §10 is the original proposal; the README has the current numbering.

**Legend:** [G] = checked in the repository or on the test machine. [S] = estimate/inference from architecture knowledge, not verified.

---

## 1. Verdict

**Maybe, and as a research project. It is not a port in the sense of "adapt and build".**

- **Feasible [S]:** all the architecture code XNU needs for x86_64 is present in Apple's public tree [G].
  The kexts are mostly C++/IOKit and therefore architecture-neutral. The Metal→Vulkan chain is essentially
  architecture-neutral, and according to `vulkaninfo`, ANV on Alder Lake offers all recognisably required extensions [G].
- **Hard [S]:** the core idea of the project is that XNU takes over the CPU *beside* an unmodified Linux. That
  relies on arm64 properties that x86 does not have (see §3). On x86_64 it is a different, considerably more
  invasive problem. The Linux part (`fki_arm64.c`, `world.S`, ~1100 lines) and a large share of the 12 400-line
  machine-layer patch (`0001`) have to be rewritten, not ported.
- **Effort [S]:** first visible success (XNU kernel runs, console output) about 2–3 months full time, a
  macOS desktop with software rendering about 9–15 months, with GPU acceleration about 12–18 months. It would take one
  person with deep kernel experience. The range is rough. The upstream project apparently achieved this for arm64 with
  a head start from macOS-DroidVM (a finished 4K-page XNU base, Linux toolchain); nothing like that exists for x86_64.
- **The test machine only barely qualifies [G]:** 15 GiB RAM visible (project: 16 GB minimum, 8 GB of it for XNU).

---

## 2. What was read (architecture summary) [G]

```
macOS processes | Linux processes
XNU (source-built, "LINUX64" machine layer, kexts)
   ↕ linux64 hostcalls (linux64_abi.h)
xnu.ko (APSL)  ↔  fki.ko (GPL): CPUs, memory, faults, IPIs, files, network, hostcalls
unmodified arm64 Linux kernel (4K pages, PAC)
```

- Each hosted CPU is a Linux kernel thread pinned to a Linux CPU. XNU runs at the same exception level (EL1) as
  Linux. **Linux keeps its own exception vectors**; `fki.ko` forwards faults and user exceptions to XNU's handlers.
  There is no hypervisor.
- Memory: a physically contiguous CMA block managed by XNU's own pmap.
- XNU runs on the Linux task stack. A "world switch" (`xnu_world_call` in `world.S`) swaps callee registers,
  PAC keys, `TTBR0`/`TCR` and the TLB.
- Boot scope: 22 XNU patches (`xnu-patches/`), `xnu-ko` (~2700 lines of C + 350 lines of ASM), `fki-ko` (~2400 lines),
  kexts: CPU, Disk, Display, Input, Ethernet, Chan, Drm, EAN, SysCfg, CpuMetal.
- The project uses **XNU 12377.121.6 + its own patches** and builds against a **macOS 27 kernel cache** (arm64e).
  Apple's kexts (APFS, AMFI, IOHIDFamily, IOSurface ...) are linked from the kernel cache of the user's own macOS
  (`scripts/apple-kc/keep.txt`, 39 entries).

---

## 3. Arm64-specific parts and their x86_64 counterparts

| # | Area | arm64 today [G] | x86_64 counterpart [S] | Difficulty |
|---|---|---|---|---|
| 1 | **Who holds the exception vectors?** | Linux keeps `VBAR_EL1`. XNU code runs with Linux's vectors, faults are passed on to XNU (`xnu_fault_tramp`). This works because both kernels share the same vector mechanism and XNU uses TPIDR_EL0 instead of TPIDR_EL1. | x86 has **one IDT** per CPU, and Linux's entry code is full of assumptions (`swapgs`, IST stacks, KPTI CR3 switch, IBT, NMI nesting). On every entry into XNU, `lidt`/GDT/TSS/`GS_BASE` must be switched to XNU's set and back on exit, and NMI/MCE/#DB in that window must be caught cleanly. | **Very high** (central risk, see §9) |
| 2 | **Syscall entry from macOS userland** | `SVC` → Linux's EL0 vector → fki → XNU | `SYSCALL` jumps through `MSR_LSTAR` into *Linux's* `entry_SYSCALL_64`. While macOS user code runs, `LSTAR/STAR/SFMASK` must point at XNU's entry (XNU uses RAX classes 0x1000000/0x2000000). That means `wrmsr` on every switch between Linux and macOS userspace, or fixed per CPU for the duration of XNU time. Also: `SYSENTER`, `int 0x80`, `int 0x81/82` (Mach traps), `cpuid`/`rdtsc` behaviour. | High |
| 3 | **MMU / page tables** | Two halves: `TTBR0` (user) is swapped in the world switch, `TTBR1` (kernel) stays Linux's. XNU and Linux share the kernel VA space. 4K host granule, XNU page size 16K via PAGE_RATIO (patch `0004`, `vm16k`). | There is only **one `CR3`**. XNU's kernel VA (`0xFFFFFF80…`) collides with Linux's direct map/vmalloc. Realistically: a separate kernel address space in its own `CR3`, world switch with a trampoline mapped in both spaces. Advantage: the x86 pmap is **natively 4K**, so the 16K problem of the arm64 variant disappears. Using **PCID/INVPCID** from both worlds is feasible (XNU has its own PCID management, `pmap_pcid.c`). | High |
| 4 | **KPTI / SMEP / SMAP** | n/a (PAN/PXN equivalents run under Linux's rules) | Linux host: KPTI on [G: `CONFIG_MITIGATION_PAGE_TABLE_ISOLATION=y`], SMEP, SMAP, UMIP, PKU present [G]. XNU has its own shadow mapping (`cpu_shadowmap`, user/kernel CR3) and sets CR4 itself. CR4 bits must be swapped per world. For userland access (`copyio`) XNU sets `AC` (STAC/CLAC). Feasible, but many details. | Medium |
| 5 | **PAC** | Separate keys per world, `fki` rejects CPUs without PAC. | **Not applicable.** No PAC on x86. Instead there is **CET**: the host kernel runs with **IBT active** [G: flag `ibt`, `CONFIG_X86_KERNEL_IBT=y`]. XNU code has no `ENDBR64` at indirect branch targets, hence #CP. `S_CET` must be turned off during the world switch and restored afterwards (`wrmsr`). Shadow stacks (`user_shstk`) only affect Linux userland. | Medium (relief on PAC, new load from CET) |
| 6 | **Interrupts** | XNU does not touch GIC/AIC. Virtual interrupt flag per CPU (`LINUX64_CPU_SLOT`), IPIs via `LINUX64_CALL_IPI`, Linux IPI as a kick. | XNU x86 drives **LAPIC/IOAPIC directly** (`lapic_native.c`, `x2apic`, vectors 0x30–0xFF, TSC deadline timer). Linux owns the APIC hardware. XNU needs a **virtual LAPIC layer** (patch to `osfmk/i386/lapic*.c`, `pmCPU`, `mp.c`), IPIs via hostcalls, timer via Linux hrtimer. The arm64 port's "virtual interrupt mask" idea carries over. | High |
| 7 | **Timers** | The generic timer belongs to Linux (patch `0007`), XNU asks via hostcall. | TSC/TSC deadline: replace calibration (`tsc_init`, HPET/PIT/PMTimer) with host values, `rtclock` on a hostcall. The TSC itself is `constant_tsc`+`nonstop_tsc` [G], which helps. | Medium |
| 8 | **SMP start** | The `XnuCPU` kext registers CPUs, `cpu_start` asks the host, a Linux thread starts `linux64_cpu_entry`. | No INIT/SIPI. Again one pinned Linux thread per CPU. `XnuCPU` must be rewritten for x86 (`cpu_topology`, `cpuid` topology), not via IOCPU/AppleARMCPU as on arm64. **Alder Lake is hybrid (i5-1245U: 2P+8E, 12 threads)**, XNU x86 knows no hybrid topology (Hackintosh setups need patches for it). Initially: 1 CPU. | Medium–high |
| 9 | **Boot without firmware** | Patch `0003`: boot without iBoot, the ADT (`xnu-ko/adt.c`) is reconstructed, `/chosen` UUIDs. | XNU x86 expects `boot_args` with EFI memory map, EFI system table, ACPI RSDP, framebuffer info, kernel collection path (from `boot.efi`). `xnu.ko` has to build all of that itself. Platform: without Apple's `AppleACPIPlatform`/`AppleSMC` (platform kexts that assume real ACPI/PCI hardware), a custom `IOPlatformExpert` is needed. | High |
| 10 | **Memory carve-out** | `mem=` + `nokaslr`, CMA block, fixed offset. | `memmap=…$` / `mem=` / CMA also work on x86. All variants need a **kernel command line change + reboot**, hence VM only at first. | Low |
| 11 | **Kernel collection format** | arm64e, `DYLD_CHAINED_PTR_64_KERNEL_CACHE`, `scripts/kclink` (Python) | x86_64 KC (Tahoe: Boot KC + System KC + Aux KC, classic rebases, no chained fixups, no arm64e). `kclink/macho.py` has to be redone for x86. Simpler than arm64e, since there is no pointer signing. | Medium |
| 12 | **FPU/SIMD state** | NEON, `fki` preserves `kernel_neon` state | Save XSAVE/AVX2 [G: avx2, xsave, no avx512] between the worlds. Linux uses `kernel_fpu_begin`. | Medium |
| 13 | **Shared region / userland specifics** | arm64e userland, 16K | x86_64 userland (Tahoe still has full x86_64 slices). Probably less work than arm64, because userland binary compatibility already works on Hackintosh setups [S]. | Low |

**In context:** on arm64 the key point was that Linux and XNU use **the same exception vector structure**, so Linux may
stay "in the way". On x86, control of the CPU effectively has to be **taken over and handed back**
(IDT, GDT, GS, CR3, MSRs, CR4, CET), while remaining exposed to everything Linux triggers asynchronously (NMI, MCE,
perf events, the `hardlockup` detector). That is closer to a mini hypervisor without VMX than to the arm64 design.
The alternative architecture would be VMX (XNU as a KVM guest); that is an entirely different project (not "XNU beside
Linux" but a VM, as in OSX-KVM) and gives no GPU acceleration through Linux drivers.

---

## 4. Upstream XNU, Tahoe and the kexts

### 4.1 XNU for x86_64 [G]
- `apple-oss-distributions/xnu` has tags `xnu-12377.1.9` … `xnu-12377.121.6`. Both checked tags (`.1.9`, `.121.6`)
  contain `config/MASTER.x86_64`, **144 files in `osfmk/i386/`** and **31–32 files in `osfmk/x86_64/`**.
  So the x86_64 code is still in the public tree of macOS 26 / 27. Not checked: whether it builds unmodified.
  Apple's release tree has historically been buildable for x86_64, but the kexts and some private headers are always missing.
- **Which tag matches a given Tahoe installation?** Open at the time of this report. The kexts in the kernel cache must match
  the KPI version of the kernel. The upstream project pins `12377.121.6`. The installed version (`uname -v`) decides.
- The upstream project patches the tree for 4K pages + "LINUX64" (`config/MASTER.arm64.bcm2837`, patch `0001` touches
  ~75 files: `osfmk/arm*`, `vm/*`, `bsd/*`, `iokit/*`). For x86_64 this would be a **new machine-layer variant**
  (`osfmk/i386` + `osfmk/x86_64`) with its own patch series. The generic parts (`vm_fault`, `kern/*`, IOKit memory
  descriptors, the `corecrypto` replacement on Mbed TLS, denylists, the ABI header `linux64_abi.h`) can be reused.
  Estimated 25–35 % of the patch volume [S].

### 4.2 The project's kexts [G, as far as source was read]
| Kext | Lines | arm64 dependency | x86_64 effort [S] |
|---|---|---|---|
| XnuDisk | 218 | Hostcall block device, neutral | 1–2 days |
| XnuChan | 289 | Byte channel, neutral | 1–2 days |
| XnuEthernet | 207 | Linux netdev via FKI, neutral | ~1 week |
| XnuInput | 389 | Host events → IOHID, neutral | ~1 week |
| XnuDisplay | 1533 | Framebuffer + `AppleCLCD2` class name, **plus macOS 27 behaviour**: Tahoe x86 has different display classes/`IOGraphics` paths | 2–4 weeks |
| XnuDrm | 513 | Mapping Linux pages into the task (cache attributes, pmap) | 2–3 weeks |
| XnuCPU | 134 | **heavily arm64** (IOCPU, `ml_processor_register`, MPIDR) | Rewrite, 3–5 weeks |
| XnuEAN, XnuSysCfg, XnuCpuMetal | 273/34/55 | Platform/machine identity (`VirtualMac2,1`, `/product`) | 1–3 weeks, x86 identity differs (`MacBookPro…`/`iMac…`, SMBIOS) |

- **Apple kexts** (APFS, AMFI, sandbox, IOHIDFamily, IOSurface, …): simpler without arm64e problems (no PAC), and they
  come from **your own licensed macOS Tahoe installation** (`/System/Library/KernelCollections/*.kc`). That satisfies the
  rule "only from your own installation". The upstream method (downloading the kernel cache with `im4p.py` from the Apple
  IPSW URL) should **not** be adopted for x86; read directly from the local volume instead. Not checked: whether all
  39 kext dependencies exist like this in Tahoe x86.
- **macOS 27 dependencies already visible in the upstream project [G]:** patch `0004-linux64-macos27-userland.patch`
  (295 lines), disk construction from an **Apple Virtualization VM disk** (`mk-macvm-disk.sh`), machine identity
  `VirtualMac2,1`, `kc-amfi-platform.py` (AMFI platform version), the Metal plugin findings (IOGPUMetalDevice,
  `MTLDeviceSPI`). None of this would apply 1:1 to Tahoe x86. Building the disk is **simpler**: the APFS container of an
  x86 installation is already a real x86 system. In exchange, the virtual hardware assumptions of "VirtualMac" go away.

---

## 5. GPU path Metal → Vulkan → Mesa ANV

**Flow in the upstream project [G]:** Metal API → `XnuCpuMetalDevice` (Metal plugin) → metal2vulkan (AIR→SPIR-V) →
Vulkan loader → (a) lavapipe on the CPU, or (b) the Mesa **Venus** driver (built for macOS) → `libxnudrm` → kext `XnuDrm`
→ hostcall → `xnudrmd` (Linux) → **virglrenderer Venus on the host's Vulkan driver** (`xnudrmd_virgl.c`, which is how it
runs on the DGX Spark with NVIDIA) or virtio-gpu (Apple Silicon host).

- **Architecture-independent:** the Linux part (`xnudrmd`, virglrenderer) and the Venus protocol layer are. On the test
  machine ANV is an ordinary Vulkan driver, so it is the same route as on the DGX Spark.
- **Not architecture-independent, but solvable [G]:** all build scripts under `gpu/xnu-cpu-metal/scripts` and
  `gpu/venus/build-darwin.sh` are designed for arm64/arm64e (among others `build-llvm-arm64e.sh`, ~40 min, a gallivm
  JIT PAC patch). For x86_64 the PAC part disappears, but the scripts need adjustments and an **x86_64 macOS build host** (§7).
- **Biggest GPU risk, unchecked [S]:** the Metal plugin depends on private frameworks (`IOGPUMetalDevice`, `MTLDeviceSPI`)
  and on what Metal.framework expects in **Tahoe x86**, which differs on Intel Macs from Apple Silicon macOS 27
  (different driver models, different compiler service paths). This can only be checked with a running Tahoe (Phase 1+).

**ANV on the test machine [G, `vulkaninfo`]:** `Intel(R) Iris(R) Xe Graphics (ADL GT2)`, Vulkan 1.4.363, Mesa 26.3.1.

Present: `external_memory_host`, `external_memory_fd`, `external_memory_dma_buf`, `image_drm_format_modifier`,
`buffer_device_address`, `descriptor_indexing`, `descriptor_buffer`, `dynamic_rendering`, `timeline_semaphore`,
`extended_dynamic_state3`, `fragment_shader_interlock`, `conservative_rasterization`, `shader_atomic_float`,
`shaderInt64`, `geometryShader`, `tessellationShader`, `subgroupSizeControl`, `multiDrawIndirect`, `sparseBinding`.

Missing: `shaderFloat64` (Metal has no `double`, not critical), `VK_EXT_mesh_shader`, `VK_KHR_ray_query` (Alder Lake has no
RT hardware). Mesh shaders and ray tracing exist in Metal 3 but are not needed for a desktop (WindowServer, Safari/Chrome
via ANGLE) [S].

**Gap in this check:** the exact list of what metal2vulkan *requires* is in its Rust source, which the upstream project only
fetches from GitHub at build time (`fetch-sources.sh`). It was not downloaded. The upstream repository itself only mentions
`external_memory_host` (12×), `fragment_shader_interlock`, `physical_device_drm`, `map_memory_placed`, `host_image_copy`,
all present on ANV or not mandatory. The Venus coupling is an additional bottleneck: the documentation mentions copies for
`newBufferWithBytesNoCopy` because Venus does not offer `external_memory_host`.

---

## 6. Test machine hardware and host [G]

| Item | Finding | Assessment |
|---|---|---|
| CPU | i5-1245U (Alder Lake, 2P+8E, 12 threads), `vmx`, `pcid`, `invpcid`, `smep`, `smap`, `umip`, `pku`, `x2apic`, `tsc_deadline_timer`, `constant_tsc`, `nonstop_tsc`, `avx2`; no AVX-512 | suitable for x86 XNU. The hybrid topology is an extra problem |
| RAM | 15 GiB visible, 5.3 GiB in use, 31 GiB swap | **tight**: the upstream project requires a 16 GB host, 8 GB for XNU (the DGX Spark test ran with 8 GiB). Probably workable with a ~5–6 GiB carve-out, but tight. About 24 GB had been assumed, yet the host shows only ~16 GB. See open questions |
| Kernel | `7.3.6-arch1-2`; `CONFIG_CMA`, `DMA_CMA`, `KALLSYMS_ALL`, `KPROBES` on | fits the `fki` tricks (`kallsyms_lookup_name` via kprobe, CMA) |
| Kernel CET | `X86_KERNEL_IBT=y` and the CPU has `ibt` | extra work (switching S_CET) |
| KPTI | `MITIGATION_PAGE_TABLE_ISOLATION=y` | entry code has to cooperate |
| FRED | Kernel has `X86_FRED=y`, Alder Lake has no FRED | irrelevant |
| Secure Boot | EFI variable `SecureBoot` = 0 → **off** | ok |
| Module signing | `CONFIG_MODULE_SIG=y`, but **no** `MODULE_SIG_FORCE`, `sig_enforce=N`, lockdown `[none]`, `modules_disabled=0` | **unsigned modules can be loaded** (the kernel is marked "tainted", as the upstream project intends) |
| GPU | Intel Iris Xe (`8086:46a8`), `i915` and `xe` as modules, `renderD128` present, `/dev/kvm` present | good for VM development and for `xnudrmd` |

---

## 7. Build path without a real Mac

- **Building XNU on a Linux host:** the upstream project builds on Linux with the toolchain scaffolding of macOS-DroidVM
  (cctools/ld64, LLVM 21, `libclang_rt.cc_kext` from the **Apple CLTools package**, `setup-appleclang.py fetch`). The latter
  downloads Apple binaries from the network; that contradicts this project's rules and it should **not** be run. The XNU
  build itself also needs a macOS SDK (headers). Both can be obtained from your own licensed macOS Tahoe installation with
  your own Apple account (Xcode or Command Line Tools), with no third-party download.
- **A Hackintosh as build host:** yes, **for all macOS-side parts** (Metal plugin, Mesa/Venus for Darwin, libxnudrm,
  kexts as Mach-O). For the GPU parts the upstream project assumes an "Apple Silicon Mac with Xcode". On a Hackintosh this
  would work for x86_64 (Xcode 26 runs on Intel Tahoe), but without GPU acceleration and with little RAM, i.e. slowly.
  An LLVM build etc. is not needed because there is no arm64e.
- **Kernel + `fki`/`xnu.ko` themselves:** buildable on Arch/Linux. According to the upstream project, `xnu.ko` is built
  against the running kernel.
- **No Mac with Xcode needed** for the early milestone (§10) when using the upstream project's PureDarwin userland concept
  (`docs/free-kc.md`): free kernel + own kexts + PureDarwin, without Apple binaries. Whether PureDarwin provides a usable
  x86_64 userland build was not checked.
- **Keeping the rule "no third-party Apple binaries":** the scripts `apple-kc/im4p.py` (downloads a kernel cache from the
  IPSW URL) and `setup-appleclang.py fetch` would violate it. They would have to be replaced or removed before any of
  this runs.

---

## 8. Work packages (rough estimate, 1 experienced person, full time [S])

| WP | Content | Weeks |
|---|---|---|
| A | **Development environment**: Arch VM under QEMU/KVM with the same kernel, serial console, GDB stub, snapshot workflow; bare metal later | 1–2 |
| B | **Build XNU x86_64** from `xnu-12377.x` on Linux (toolchain without Apple downloads, SDK from your own installation), kernel collection skeleton (x86 `kclink`) | 3–6 |
| C | **`fki-x86.ko`**: carve-out, world switch (CR3, GDT/IDT/TSS, GS, CR4, S_CET, MSRs, XSAVE), fault/NMI forwarding, hostcalls | 8–14 |
| D | **XNU machine layer "linux64" for x86**: virtual LAPIC/IPI/timer, TSC calibration, boot without EFI (`boot_args`), platform expert, SMP, `pmap` in its own CR3 | 12–20 |
| E | **Syscall/exception entry for macOS userland** (LSTAR switching, `copyio`, signals, `commpage`) | 6–10 |
| F | **Kexts**: Disk, Chan, Ethernet, Input, Display, new CPU, SysCfg/identity | 6–10 |
| G | **Link Apple kexts from your own Tahoe KC**, AMFI/SIP/trust cache/sealed volume handling, daemons without hardware | 6–12 |
| H | **Userland bring-up** to loginwindow/Dock (with CPU rendering) | 6–12 |
| I | **GPU**: Mesa/Venus + Metal plugin + `libxnudrm` for Darwin x86_64, `xnudrmd`+virglrenderer on ANV, `XnuDrm` kext, Metal compatibility in Tahoe x86 | 8–16 |
| J | Hybrid P/E cores, performance, stability, stress tests | 4–8 |

Total about 60–110 weeks, with overlap rather 40–80 calendar weeks for one person. That matches the range in §1.

---

## 9. Biggest risks / possible showstoppers

1. **Sharing the CPU without a hypervisor on x86 (showstopper candidate).** NMI, MCE, perf events, watchdogs and Linux's
   IST/KPTI/`swapgs` entry code hit a CPU whose IDT/GS/CR3 currently belong to XNU. A single unexpected NMI in the wrong
   window means a triple fault or corrupted data. Countermeasures (an NMI handler in XNU's IDT that hands back to Linux;
   watchdog off; IRQs off) are feasible, but proof is still outstanding.
   → This is exactly the point that should be decided **in the first milestone**.
2. **Apple's platform kexts** (ACPI, SMC, PCI) assume real hardware and collide with Linux owning the same devices.
   A custom platform expert is needed. Scope unclear until XNU x86 actually starts.
3. **Metal plugin on Tahoe x86 unchecked.** The findings in the upstream project come from macOS 27 / Apple Silicon.
4. **Tahoe is the last Intel release**: the target platform is dying and security updates will end in the foreseeable
   future. The work cannot be carried over to newer macOS versions (they are arm64-only), although the Linux part (`fki`)
   could be for a possible later backport.
5. **RAM:** 15 GiB are only usable with discipline given a 5–8 GiB carve-out. Open whether the machine has 16 or 24 GB.
6. **Version drift:** XNU tag, kernel cache and system volume must match each other; kexts need the matching KPI.
7. **Legal (for context only):** the XNU source code is under APSL 2.0. Apple's macOS license permits macOS only on Apple
   hardware. A Hackintosh installation is already affected by that; the upstream project explicitly places responsibility
   on the user.
8. **Maintenance effort:** the upstream project is arm64-only and changes quickly (22 patches, daily commits).
   An x86 fork would be an independent project without upstream support.

---

## 10. Proposal: smallest first milestone (M0)

**"x86_64 world-switch smoke test in a QEMU/KVM VM", without XNU, without Apple binaries.**

1. Arch guest under QEMU/KVM (same kernel as the host, serial console, snapshot). Change nothing on the host.
2. A small GPL module `fki-x86.ko`: allocate a carve-out via CMA, set up its own `CR3`, IDT/GDT/TSS and `GS_BASE`,
   disable `S_CET`, hand NMIs back to Linux.
3. Enter a tiny self-built 64-bit image ("hello kernel"), print a character via hostcall, artificially trigger a timer
   interrupt, an NMI (`perf`/`nmi_watchdog`) and a page fault along the way, and return cleanly to Linux.
4. Keep this stable over many iterations (1 million switches, under load).

**Success criterion:** debug output from the "foreign" world in the guest's `dmesg`, without a Linux oops, including the
NMI test. Effort about 3–5 weeks [S]. This decides risk 1 (the showstopper candidate) before months go into XNU patches.

**M1:** the world switch carries real XNU x86_64 code: `xnu.ko` loads a kernel built from source, which runs up to
`kernel_bootstrap()` and prints text to `dmesg` via `kprintf`→hostcall (no IOKit, no kexts).
**M2:** PureDarwin console (see `docs/free-kc.md` upstream), if an x86_64 PureDarwin userland is available.
**M3:** Apple kexts from your own Tahoe installation, then loginwindow.

---

## 11. Questions open at the time of this report

1. **Which Tahoe version exactly?** (`uname -v` and `sw_vers` in the installation). This determines the XNU tag and the kexts.
2. **RAM:** the test machine shows 15 GiB. Is the assumed "about 24 GB" a mistake, or is not all memory visible
   (e.g. 8 GB onboard + SO-DIMM)? This decides whether an 8 GB carve-out is realistic.
3. **Goal:** is a working macOS userspace with a desktop (CPU rendering) enough as an intermediate goal, or is GPU
   acceleration required for success?
4. **Vulkan requirement list:** this would need reading the metal2vulkan sources (GPL, GitHub), i.e. one more clone,
   no build and no Apple binary.
5. **Hackintosh use:** should Tahoe on the test machine keep running as an independent triple-boot system? That is
   possible, since the work changes nothing in the OpenCore setup, but it should be confirmed before the disk layout is
   planned in Phase 1.

---

## 12. Not checked

- Whether `xnu-12377.x` actually builds for x86_64 (file listings only, no source from the upstream tree).
- Source of metal2vulkan, Mesa Venus, virglrenderer (the upstream project fetches them only at build time).
- Tahoe x86 kernel cache and kext contents (no access to a macOS partition in this phase).
- The full `0001` patch file line by line. The affected files and the load-bearing parts (`world.S`, `fki_arm64.c`, docs)
  were read, not all 12 400 lines.
- The effort figures are estimates from experience with kernel work, not measurements.
