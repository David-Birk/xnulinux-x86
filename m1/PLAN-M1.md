# M1: real XNU x86_64 `kernel_bootstrap` (as of 2026-12-06)

This is a chronological work log. Later entries supersede earlier ones. A `patches/` directory mentioned in the log is the
predecessor of today's `overlay/`.

Goal: build XNU 12377.x (osfmk/i386 + osfmk/x86_64) as a kernel, load it into the M0 foreign world, and get as far as `kernel_bootstrap` + serial output (QEMU).

## Findings
- `xnu/` = apple-oss-distributions/xnu, tag xnu-12377.1.9 (source code, APSL, no Apple binary).
- `dvm/` = Droid-VM/macOS-DroidVM (read only, NOTHING executed). Its Linux build targets iPhoneOS/arm64 and
  downloads Apple compiler runtime archives by URL in `setup-appleclang.py`: exactly "Apple binaries from third-party sources" -> do not use.
  Reusable as a template: patches for building XNU on Linux (`compat/xnu-linux/linux/patches`), host tool setup, Makefile fragment.
- The XNU makefiles call `xcrun` for SDK, clang, mig, ctfconvert etc. -> Linux needs replacements (xcrun shim, cctools-port, bootstrap_cmds/mig, upstream clang).

## Required inputs (from your own licensed macOS Tahoe installation)
1. `uname -v` and `sw_vers` from that installation (the exact XNU version running there determines the source tag).
2. The macOS SDK (MacOSX26.x.sdk) from that installation (Xcode or Command Line Tools) as a tar, e.g. copied with scp to `m1/sdk/`. Only headers/.tbd are needed.
3. Open-source tools to clone: apple-oss-distributions/{bootstrap_cmds,dtrace,libplatform} and tpoechtrager/cctools-port (all source code, built locally).

## Following steps
a) Toolchain: upstream clang/lld, cctools-port (ld, libtool, lipo), mig, xcrun shim. b) `make ARCH_CONFIGS=X86_64 KERNEL_CONFIGS=DEVELOPMENT` up to `kernel.development`.
c) Loader: Mach-O -> memory (pure Linux module), extend the PML4 from M0 with the kernel mapping. d) boot_args/EFI stub, serial console. e) Target: "Darwin Kernel Version" in the QEMU log.

## Update 2026-12-06: inputs available
- macOS Tahoe VM (QEMU/KVM, set up separately), SSH `ssh -i ~/.ssh/tahoe_vm -p 2222 <user>@localhost`.
- macOS 26.7.3 (25G342), kernel xnu-12377.161.15.701.48~2 (newer than the public sources); source used: tag xnu-12377.121.6 (highest public one).
- SDK from that installation: m1/sdk/MacOSX26.5.sdk (CLT, 303 MB). Clang in the VM: Apple clang 21.0.0 (not copied; build with upstream clang).

## Status 2026-12-06 evening: build attempts
**Linux host build (clang 23 + cctools-port + locally built migcom):** header export (exporthdrs, X86_64 DEVELOPMENT) completes (build-xnu.sh, xnu-linux.mk,
5 Linux host patches from DroidVM, availability.pl from AvailabilityVersions in the SDK copy, tcsh/unifdef via brew). The kernel build fails: XNU uses
Apple clang builtins (__builtin_xnu_types_compatible among others) that upstream clang does not know -> a Linux host build is only possible with Apple clang.
**Native build in the Tahoe VM (Xcode clang 21, mig, iig, libtool, unifdef present):** ~/xnu, ~/vm-build.sh (WERROR=, SDK copy ~/sdk with availability.pl,
empty iBoot/kernel/platform/AppleFeatures dirs). Compiles; stops at internal headers contained in neither the CLT nor the Xcode SDK:
TrustCache/API.h (TCCapabilities_t...), CoreEntitlements/V2/{API,Kernel}.h, os/firehose_buffer_private.h, CodeSignature/Entitlements.h.
DroidVM patch 0003 ("use KDK headers instead of stubs") takes them from the **Kernel Debug Kit** (Apple Developer download, requires your own account).
-> Next step: install a KDK matching 26.x (/Library/Developer/KDKs) and add its PrivateHeaders to the SDK copy.

## RESULT 2026-12-06: kernel.development (X86_64) built
Natively in the Tahoe VM (Xcode clang 21), source xnu-12377.121.6 UNmodified (no patches), SDK copy ~/sdk (CLT 26.5 + KDK 26.7.3 PrivateHeaders/platform
from the downloaded DMG via pkgutil --expand-full, without installing + libdispatch firehose headers (OS_FIREHOSE_SPI=1) + a locally built libfirehose_kernel.a from
libdispatch src/firehose/firehose_buffer.c + availability.pl from AvailabilityVersions + empty iBoot/kernel/AppleFeatures dirs). make options: WERROR= DO_CTFMERGE=0.
Artifacts: m1/out/kernel.development (24.7 MB, Mach-O x86_64, text 0xffffff8000200000), kernel.development.unstripped (27 MB).
Version: "Darwin Kernel Version 25.6.0 ... DEVELOPMENT_X86_64". No Apple binaries used; the KDK only as a source of headers.

## First M1 boot in QEMU (2026-12-06): boot/stub.c + boot/run.sh
Custom Multiboot loader (ELF32, QEMU -kernel stub.elf -initrd kernel.development -append "-v serial=3 cpus=1"): copies the Mach-O segments to vmaddr-0xffffff8000000000,
builds boot_args (offsets measured with a host program against pexpert/i386/boot.h: DT 1072, MemoryMap 1032, EFIST 1104 ...), a synthetic EFI memory map,
a minimal device tree (/chosen/random-seed, /chosen/memory-map, /efi/platform FSBFrequency), a fake EFI system table with the ACPI RSDP (BIOS area),
boot_args+map+DT+EST DIRECTLY after the kernel within kaddr+ksize (only that is mapped early; otherwise #PF), jump to pstart 0x100000 with eax=boot_args.
Order of panics: DT missing -> random-seed missing -> boot_args outside the mapping (#PF/triple) -> EFI system table/CRC32 -> (now) kalloc_type_view_parse.
The kernel boots: vstart, i386_init, pmap (PCID/SMEP/SMAP), TSC via KVM, 2 GB memory, vm_page_bootstrap, zone_init, "VM bootstrap done".
Current panic (kalloc.c:1189): "couldn't parse kalloc_type_view structs for kc_format = 2": x86_64 XNU expects a Kernel Collection (MH_FILESET) as primary KC
(PE_get_primary_kc_format: only MH_FILESET -> fileset, otherwise dynamic). Next step: build a boot KC with the kernel as fileset entry (kmutil create in the Tahoe VM
or a custom linker) and set KC_hdrs_vaddr/revision 1 in boot_args; the loader then loads the KC segments.
Debug recipe: qemu monitor (unix socket), info registers, x/..gx at RSP, resolve nm symbols; the panic text is in debug_buf_base if the console is not up yet.
NEVER pkill qemu-system-x86*: the Tahoe VM has the same process name; kill only your own PID (run.sh does that).

## M1 status (2026-12-06, later): kernel boots up to kernel_bootstrap/interrupt enable
Fixed one after another in the loader: MH_FILESET KC header (+ LC_SEGMENT_64 __TEXT, MH_DYLIB_IN_CACHE in the kernel header, KC_hdrs_vaddr), ACPI region (type 9) in the memory map,
RSDP copy in a mapped EFI area with the checksum zeroed over 36 bytes (XNU checks sizeof(RSDP_DESCRIPTOR)=36 even for v1).
Output now: kalloc/zone/OSLog/Firehose/mig_table "TSC Deadline Timer supported and enabled", then a triple fault.
Diagnosis (boot/first-exception.gdb; QEMU -S -gdb, KVM, gdb "set architecture i386:x86-64"; read the double-map base from _dblmap_base, then hbreak at base+0x2790 (idt64_double_fault) etc.):
the first exception is a #DF in _ml_set_interrupts_enabled+0x16 (IF being set) with RSP=RBP=0xffffffffffffcfa0 (stack at the very top of the VA space, kmem_ptr_range_0 ends at 0xffffffffffffd000),
unmapped there (reads fail), CR2=0, CR3=0x1ac7000 (idle PML4). Conclusion: the kernel is running on an unmapped stack (thread stack allocation/mapping).
CPU models: Skylake-Client/Cascadelake -> this crash; Haswell-noTSX/host -> an earlier hang (panic spin), not investigated further.
TCG is unsuitable for this kernel (no KVM time page, tsc_init assert N!=0).
Next steps: (1) find which function sets the stack (breakpoint on Switch_context/machine_stack_attach/stack_alloc, check rsp); (2) check whether stack pages
are missing in the idle page tables (pmap_enter/kernel stack map for addresses above 0xffffffff00000000), possibly boot-arg/memory map/ksize assumptions; (3) NEVER pkill qemu-system-x86*.

## CORRECTION + status (2026-12-06, after stack debugging)
The stack hypothesis above was WRONG. gdb (i386:x86-64 against the QEMU stub) shows rsp/rbp truncated (0xffffffffffffcfa8); the real value from monitor "info registers" is e.g. ffffffeb62398fa8,
and the stack is mapped (4 pages + guard, checked with gva2gpa). Real cause of the #DF: the 8259 PIC (unmasked after SeaBIOS) delivered IRQ0 on vector 8 = XNU's #DF gate, without error code, LAPIC ISR/IRR empty.
Fix in the stub: outb(0x21,0xff); outb(0xa1,0xff) before the jump. (Note: do not trust gdb's register display under this stub, use the monitor; at most 4 hbreaks.)
Next: IOKit start (PE_init_iokit -> KLDBootstrap::readStartupExtensions) panicked because the fake KC header has no __PRELINK_INFO,__info (prelinkInfoSect->size, CR2=0x28).
Fix in the stub: empty __PRELINK_INFO segment/section (size 0) in build_kc -> readBooterExtensions path. After that the VM threads (swapout/swapfile) start.
NEXT BLOCKER: #PF CR2=0x150 in vm_map_store_crypto_init (STARTUP EARLY_BOOT) -> crypto_random_kmem_ctx_size() -> g_crypto_funcs==NULL.
corecrypto (com.apple.kec.corecrypto) is a closed-source kext that registers itself through register_crypto_functions(); it is not in the XNU sources. Options:
 (a) a minimal replacement implementation/patch of libkern/crypto (crypto_random_* on a trivial PRNG, AES/SHA stubs) -> source no longer unmodified;
 (b) link the corecrypto kext from your own Tahoe installation (BootKernelExtensions.kc) into the KC -> needs a real KC build (kmutil refused without an installed KDK) or a custom kext loader.
The choice between them was open at this point.

## Status (evening, unattended): corecrypto replacement works, IOKit matches
Patches in patches/: 0001 (corecrypto_rand fallback), 0002 (prng_random.c bringup cckprng_funcs), new/bringup_corecrypto.c+bringup_sha.h+sha_consts.inc (mini corecrypto: SHA1/256/384/512 tested against hashlib,
ccdigest generic, random, ccrng; entry in libkern/conf/files "libkern/crypto/bringup_corecrypto.c optional crypto"; STARTUP(TUNABLES, FIRST)).
Copy into the VM with scp (the VM's xnu tree is not a git repository, macOS patch is broken); an incremental build takes ~4 min.
Option b) checked: the installed Tahoe kernel is xnu-12377.161.15.701.48, the newest public tag only 12377.121.6 -> the kexts of the installed KC are linked against a different kernel; b) only with a custom relinker.
The boot now reaches IOKit (_IOConfigThread, "name" not a kext): panic "Unable to find driver for this platform: m1-x86" (IOPanicPlatform). Next step: a built-in platform expert.

## M1 REACHED (2026-12-06 ~19:45): XNU kernel_bootstrap runs to idle in QEMU/KVM
Stub fixes: mask the PIC, KC header with __PRELINK_INFO. Kernel patches (patches/): 0001/0002 crypto+prng, new/bringup_corecrypto.c (+sha), new/BringupPlatform.cpp
(IOPlatformExpert, personality in iokit/KernelConfigTables.cpp, entry in iokit/conf/files). Result: IOKit matching runs, "IOServicePH ... systemPowerChange", then a stable machine_idle (HLT=1).
Script boot/cycle.sh N: waits for the VM build, fetches the kernel, boots it, resolves the backtrace.
Next target (precursor to M2): RAM disk root (/chosen/memory-map RAMDisk + rd=md0, HFS+ built into the kernel) with a custom static Mach-O as /sbin/launchd -> proof of the transition to userspace.

## Status ~20:30: bsd_init runs up to the root mount
New patches (patches/new): BringupPlatform calls ml_set_max_cpus(1) + publishResource IORTC/IONVRAM; kern_trustcache.c (runtime without Image4/AMFI disabled);
bringup_pthread.c (+bsd_conf_files; stub pthread_functions); IOService.cpp (setRootMedia/publishHiddenMedia without IOStorageFamily); stub: empty __LINKEDIT in the fake KC;
bringup_aes.h (AES ECB/CBC tested against openssl) in the mini corecrypto -> tcp_init (TFO key) ok. Network stack (lo0,gif0,stf0) initialised, "BSD root: md0" detected.
Blocker: "cannot mount root, errno = 19": in XNU 12377 HFS is no longer part of the kernel (separate kext, source apple-oss-distributions/hfs). Only devfs/nullfs/bindfs/nfs are built in.
Options: (1) compile the hfs sources into the kernel + vfs_fsadd before vfs_mountroot, (2) a minimal custom read-only FS, (3) NFS root.

## ~21:45: ROOT MOUNTED ("hfs: mounted ROOT on device b(1, 0)")
HFS (apple-oss-distributions/hfs core/) compiled into the kernel (patches/new/hfs_kext, hfs_encodings, bringup_hfs.c, vfs_subr.c hook, kext-config.h shims), mini corecrypto extended with AES+MD5,
the stub copies the RAM disk behind the boot structures (only kaddr..kaddr+ksize is mapped early). pid 1 (init) exists; next fault in ux_handler_setup/set_exception_ports_validation (CR2=0x1c0).

## ~22:00: KERNEL -> USERSPACE REACHED
Boot: RAM disk (HFS+) as root, `load_init_program: /sbin/launchd`, the custom static Mach-O (userland/init.c) runs in ring 3 (CS=0x7),
does write/getpid/exit(42); the kernel reports "pid 1 exited -- (signal 0, exit 42)" (boot71.log). None of the program's boot output (write to fd 1) appears
on the serial console: no /dev/console (devfs not mounted) -> next step.
Additional patches: patches/new/IOKitBSDInit.cpp + IOUserClient.cpp (amfi==NULL guards), bringup_corecrypto.c/bringup_sha.h/md5_consts.inc (MD5), hfs_kext/*, hfs_encodings/*.
Rebuilding the image: VM ~/init.c -> clang -target x86_64-apple-macos12 -ffreestanding -nostdlib -static -Wl,-e,_start -> ~/rdroot/sbin/launchd -> hdiutil create -size 8m -fs HFS+ -srcfolder rdroot -format UDRW -layout NONE rd.dmg.

## ~22:10: userspace output visible (out/boot72.log)
init.c opens /dev/console itself (like a real launchd). Output: "*** xnulinux: hello from userspace (pid 1) ***", "getpid() == 1", then exit(42).
Next steps (in order): (1) fork/exec/wait + several processes from code written for this project, (2) dyld + libSystem from your own Tahoe installation (the shared cache is gigabytes in size -> a RAM disk is not enough,
needs a disk driver/virtio-blk or a large RAM disk), (3) SMP, (4) replace the AMFI/pthread/AES stubs. Open gaps: no launchd/dyld, HFS sysctl skipped, trust cache skipped.

## virtio-blk verified
`bsd/dev/vioblk.c` boots in QEMU/KVM: 64 MiB device found on PCI 0:3.0, `BSD root: vb0`, HFS+ mounted, the test launchd runs and
exits with status 42. QEMU options: `-drive file=disk.img,format=raw,if=none,id=d0,snapshot=on -device virtio-blk-pci,drive=d0,disable-modern=on`.
Writes to the disk were not tested.

## A dynamic Apple binary runs (out/boot79.log)
`/bin/echo` from the local Tahoe installation runs through `/usr/lib/dyld` and libSystem from the shared cache, exits 0,
and the parent collects it with wait4. Blockers fixed on the way: AMFI NULL in `ubc_subr.c` (execve of a signed binary),
`thread_selfid` returned ENOSYS in the pthread stub, shared cache owner check (`-sr_any_owner`), SIP check (stub sets
csrActiveConfig). Still stubbed: bsdthread_register/create (no threads yet), AMFI, code signature enforcement.
