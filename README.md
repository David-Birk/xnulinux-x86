# xnulinux x86_64 / macOS Tahoe 26: feasibility study and bring-up

Goal: run macOS userspace (Tahoe 26) on x86_64 Linux, with a real XNU kernel instead of emulation, and in the long run
with GPU acceleration through Vulkan. The basic idea comes from [AFK-surf/xnulinux](https://github.com/AFK-surf/xnulinux) (arm64).
This repository investigates whether and how that works on x86_64. It is **research in progress, not a finished product**.

## Status

| Milestone | Content | Status |
|---|---|---|
| Phase 0 | Feasibility report | done: [REPORT-phase0.md](REPORT-phase0.md) |
| M0 | A separate world (CR3/GDT/IDT/TSS) beside Linux, NMI hand-over to Linux | done in QEMU/KVM, visit/NMI storm runs without errors: [m0/PLAN.md](m0/PLAN.md) |
| M1 | A real XNU x86_64 kernel (`xnu-12377.121.6`) boots in QEMU/KVM into userspace | done: [m1/PLAN-M1.md](m1/PLAN-M1.md) |
| M1+ | virtio-blk driver, boots with root on a 64 MiB HFS+ disk (`rd=vb0`) | done in QEMU/KVM |
| M2 | Loader inside the M0 world switch instead of the QEMU stub, real hardware | open |
| M3 | dyld + libSystem from your own licensed macOS installation, real launchd | partial: `/bin/echo` runs through dyld and the shared cache; real launchd open |
| M4 | WindowServer with CPU rendering | open |
| M5 | Metal layer that maps to Vulkan | open |

What runs at M1: the kernel boots through a custom Multiboot stub, mounts an HFS+ RAM disk as root and starts a small
static Mach-O program from this repository as `/sbin/launchd`. The program writes to `/dev/console` and exits with status 42.
This relies on **placeholders** in the kernel (see below): no real AMFI, no security features, one CPU only.

## Layout

```
.
├── REPORT-phase0.md       Feasibility report (verdict: "maybe, as a research project")
├── m0/                    M0: world switch beside Linux (kernel modules, QEMU harness)
│   ├── PLAN.md            Plan and test status
│   ├── stage0/            Probe module
│   ├── stage1/            The actual world-switch module (m0_world.ko)
│   ├── qemu/              Test harness in QEMU
│   └── intel/             Intel variant (init.c, run.sh; build output ignored)
└── m1/                    M1: build and boot the XNU kernel
    ├── PLAN-M1.md         Work log with all blockers and solutions
    ├── overlay/           Changes to XNU, using the real XNU paths (see below)
    ├── overlay-modified.diff  The same changes as a diff against the clean tag (for reading only)
    ├── boot/              Multiboot stub (stub.c), QEMU launch (run.sh, cycle.sh), gdb scripts
    ├── userland/          init.c: the test "launchd"
    ├── vm/                Scripts that run inside the macOS Tahoe VM (build, disk image)
    ├── build-xnu.sh, xnu-linux.mk   Earlier Linux host build (cross toolchain), no longer the main path
    └── (ignored: xnu/, tools/, sdk/, prefix/, out/, dvm/)
```

## External sources (not in this repository)

| Path | Source | Version |
|---|---|---|
| `m1/xnu/` | https://github.com/apple-oss-distributions/xnu | tag `xnu-12377.121.6` |
| `m1/tools/hfs/` | https://github.com/apple-oss-distributions/hfs | `hfs-715.100.10` |
| `m1/tools/*` | apple-oss-distributions (AvailabilityVersions, bootstrap_cmds, dtrace, libdispatch, libplatform), tpoechtrager/cctools-port | see `git describe` in each directory |
| `xnulinux/` | https://github.com/AFK-surf/xnulinux | `448198f` (for reading only) |
| `m1/dvm/` | https://github.com/Droid-VM/macOS-DroidVM | `524d27b` (for reading only) |
| `m1/sdk/` | **Copy from your own licensed macOS Tahoe installation** (MacOSX26.5.sdk) | never publish |

Project rules: no Apple binaries from third-party sources, only from your own licensed macOS installation. Experiments run
only in QEMU/KVM virtual machines. Nothing changes GRUB, the ESP, OpenCore or the running host kernel.

## Building and booting the kernel (M1)

The kernel is built **natively inside a macOS Tahoe VM** (using the Xcode, Clang and SDK there), not on the Linux host.
The VM is not part of this repository. The scripts expect SSH access on `localhost` port 2222 with the key `~/.ssh/tahoe_vm`.

1. Fetch the XNU tag to `~/xnu` in the VM, then apply the changes:
   `rsync -a m1/overlay/ <user>@<vm>:xnu/`
2. Build in the VM: copy `vm-run.sh` and `vm-build.sh` from `m1/vm/` to the home directory and run `~/vm-run.sh`.
   It writes `~/build.log` and ends it with `FINISHED`. An incremental build takes about 4 minutes, a build after a
   change to a `conf/files` about 10.
3. Fetch the kernel to the host and boot it: `VM_USER=<user> RD=<ramdisk> m1/boot/cycle.sh N "-v serial=3 cpus=1 rd=md0"`
   (copies `kernel.development`, starts QEMU/KVM through `boot/run.sh`, shows the filtered log and backtrace).
4. Test image: in the VM run `vm/mkdisk.sh 8` (RAM disk) or `64` (virtio-blk), with `userland/init.c` in the home directory.
   The RAM disk is passed to the stub as a second Multiboot module (`RD=...`).
5. Output appears on the serial console (`-serial file:...`).

Never kill QEMU by name (`pkill qemu`): the macOS build VM runs under the same process name. Kill only your own PIDs.

## Running a dynamic macOS binary (M3, partial)

The test init forks and runs `/bin/echo`, which loads libSystem from the x86_64 dyld shared cache.

- Disk image (about 7 GB, built inside the VM, never publish it): `/sbin/launchd` (the test init), `/bin/echo`,
  `/usr/lib/dyld`, `/System/Library/dyld/dyld_shared_cache_x86_64h*`, and empty `/dev` and `/private/tmp`.
- `VM_USER=<user> EXTRA_ARGS=-sr_any_owner m1/boot/cycle-vb.sh N <image>`
- `-sr_any_owner` skips the root-ownership check on the shared cache, because the image is built without root.
  The boot stub also turns SIP off. Both are bring-up shortcuts.
- `exec` is done in a child process: for pid 1, dyld first runs libignition, which needs a boot cryptex.

## What is in `overlay/`

Every file sits at the path it has in the XNU tree. New files and replaced files are mixed;
`overlay-modified.diff` shows only what changes in existing files.

- **Placeholders for closed-source kexts:** `libkern/crypto/bringup_*` (mini corecrypto: SHA-1/2, MD5, AES; PRNG),
  `bsd/pthread/bringup_pthread.c`, AMFI queries guarded against `NULL` in `IOKitBSDInit.cpp` and `IOUserClient.cpp`,
  trust cache skipped (`kern_trustcache.c`). **None of this is secure or complete.**
- **Platform:** `iokit/Kernel/BringupPlatform.cpp` (IOPlatformExpert replacement, one CPU), `KernelConfigTables.cpp`.
- **File system:** `bsd/hfs_kext/`, `bsd/hfs_encodings/` (public HFS sources, built into the kernel) and
  `bsd/vfs/vfs_subr.c` (registration at root mount).
- **Block device:** `bsd/dev/vioblk.c` (virtio-blk, legacy interface, polling), root via `rd=vb0`. Boot verified in QEMU
  (`-device virtio-blk-pci,disable-modern=on`); only reading and mounting the root was exercised, writes were not tested.

## Known gaps

- No AMFI, no code signature checks, no real trust cache; the HFS sysctl is skipped.
- One CPU (`ml_set_max_cpus(1)`), no SMP.
- Using the real Apple kexts from an installation is **not an option**: the installed kernel (`xnu-12377.161`) is newer than
  the public tag (`121.6`), and the kexts are linked against it.
- `overlay/` partly contains whole files instead of patches. Moving to another XNU version means carrying them over by diff.

## License

The code and documentation written for this project are under the [MIT License](LICENSE), including the new files in
`m1/overlay/` (`bsd/dev/vioblk.c`, the `bringup_*` files, `BringupPlatform.cpp`, the SHA/MD5 constant tables and the
AppleKeyStore stub header).

Exceptions:

- Files in `m0/` with a `GPL-2.0-only` SPDX header (Linux kernel modules and their test init) stay GPL-2.0-only.
- All other files in `m1/overlay/`, and `m1/overlay-modified.diff`, derive from Apple's open source code (XNU and HFS,
  Apple Public Source License 2.0) and keep that license; a copy is in [m1/overlay/APPLE_LICENSE](m1/overlay/APPLE_LICENSE).
