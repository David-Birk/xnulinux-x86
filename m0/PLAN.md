# M0: world-switch smoke test (x86_64, no XNU, no Apple binaries)

Goal: find out whether a "foreign" kernel on x86_64 can take over the CPU beside an unmodified Linux and hand it back
cleanly (its own CR3/GDT/IDT/TSS/GS), also under NMI. Test environment: an Arch Linux VM (Proxmox, snapshot `vor-m0`).

## Stages (each on its own, each with a return to Linux as success criterion)

| Stage | Content | Success |
|---|---|---|
| 0 | Read-only module: prints CR0/3/4, EFER, GS bases, LSTAR/STAR/SFMASK, IDT/GDT/TR, S_CET, PTI/PCID state | Module builds, loads, unloads; values match the assumptions |
| 1 | Separate address space: foreign PML4 with only the trampoline + foreign code/stack/IDT/GDT/TSS; CR3 switch there and back, IF=0, no exceptions yet | 1 000 000 switches without an oops |
| 2 | Foreign code writes into a mailbox buffer ("hello"), Linux reads it | Text in dmesg |
| 3 | Exceptions in foreign code: #PF (deliberate) and #UD, the foreign IDT catches them, return to Linux | Fault counter is correct, no oops |
| 4 | **NMI**: foreign code runs for 200 ms with IF=0; the NMI comes from Proxmox (`qm monitor <vmid>`, `nmi`) and via `perf`/watchdog. The foreign NMI handler switches back to Linux and hands over to Linux's NMI entry | Linux sees the NMI, the foreign code then continues or aborts cleanly |
| 5 | Soak run under load (stress-ng, network, disk) with the NMI watchdog on | 30 min without errors |

Only after stage 4 does M0 say anything about the main risk (sharing the CPU without a hypervisor).

## Constraints
- VM only. A Proxmox snapshot without RAM (passthrough GPU) before every stage from 1 on.
- IF=0 in foreign code. Linux IRQs stay pending; only NMI/MCE are non-maskable.
- The trampoline code sits at the same virtual address in both address spaces.
- TR: the foreign world has its own TSS with IST stacks (Linux's live in the cpu_entry_area, which is not mapped in the foreign space).
  On the way back, clear the busy bit of Linux's TSS descriptor, then `ltr`.
- S_CET (Intel IBT only): not present on AMD/Zen 3. Measured in stage 0, only relevant on the Intel test machine.
- MCE (#MC): not handled, to be documented.
- No Apple code, no Apple binaries.

## Status (2026-12-06)
- Stage 0: done (Zen 3 under KVM, 4-level paging, no PTI/PCID/IBT).
- Stages 1+2: done in QEMU (TCG EPYC/max = 4-/5-level paging, and nested KVM `-cpu host`): 100 000 round trips,
  288 ns per switch, "hello" read from the foreign world. Fault return (#PF vec 14, #UD vec 6) already works (preview of stage 3).
- Lessons: (1) `ltr` writes the busy bit, Linux's GDT in the cpu_entry_area is read-only, so load the writable alias GDT for ltr.
  (2) LA57 must be supported (QEMU `-cpu max`). (3) Data in .text confuses objtool; use constants as immediates.
  (4) printk is threaded: on a hang the last messages are lost, hence QEMU with `-d int` instead of a hard reset of the real VM.
- Test environment: `qemu/run.sh KO "params"` on the Arch VM (ACCEL=tcg|kvm, CPU=…). Never again load untested on the VM itself.
- Next stage: 3 (exceptions, essentially already there), then 4 (NMI forwarding to Linux). NMI test in QEMU: monitor command `nmi` or `inject-nmi`.

## Stage 4 (NMI forwarding), done in QEMU
Design: foreign IDT gate 2 -> `m0_nmi_entry`. In the fully foreign state (CR3 = foreign): save the context on the interrupted stack,
switch completely to Linux, hand the NMI to Linux's own NMI entry through a reconstructed hardware frame (returning to `m0_nmi_resume`),
then go back to the foreign world, pop the context and iretq. In switch windows (CR3 = Linux): finish setting up the Linux state and hand the
NMI to Linux with a frame that restarts the window (all windows are idempotent). Nested NMIs in the resume path save their context
below the interrupted rsp (like a stack). ctl is located from the IDT base (sidt), because GS/stack are not reliable in every window.
Results (all: 0 broken visits, 0 inconsistent Linux state at NMI time, 0 unexpected addresses, register canaries intact):
- KVM (nested, -cpu host): 1 NMI in a 200 ms spin; 3000 NMIs -> 2995 foreign-world hits + 1 window restart; 2 000 000 short visits, 20 000 NMIs -> 16 713 hits + 2 563 window restarts.
- TCG EPYC (4-level) and TCG max (5-level/LA57): passed.
Not yet tested at this point (some of it was covered by step 1 below): Intel (IBT: `jmp *` needs ENDBR, S_CET), MCE/#DF paths, NMI from perf/watchdog and QEMU monitor `nmi`,
interrupts (IF=1) in foreign code, GS base switching, FPU/AVX state, 30 min soak run (stage 5), real VM without nesting.

## Step 1: hardening (2026-12-06)
- **Bug found (visible only in the soak run, ~1 in 10^4 NMIs):** `m0_nmi_resume` set rsp to the top of the foreign stack; an NMI in this window
  saved its context below it and overwrote the context not yet restored -> #GP at the final `iretq`. Fix: in the resume path rsp points at the
  context itself from the first instruction on (nothing in the window uses the stack, NMIs use IST stacks). Rule of thumb: **a window with a fixed
  rsp is not nesting-safe if saved contexts live there.** For XNU later: the context lives on XNU's kernel stack, which is not mapped under
  Linux's CR3; this is explicitly allowed here as long as the window has no stack accesses and only IST exceptions occur.
- Check in the test handler: strict state comparison only for NMIs arriving at one of the three return addresses built by the foreign handler.
- **Soak runs after the fix:** Intel test machine (ThinkPad, i5-1245U, QEMU/KVM, not nested, IBT+PCID+x2APIC active): 250 million visits, 6 million NMIs (4.86 million foreign-world hits,
  0.83 million window restarts), 0 failed visits, 0 inconsistent state. Arch VM (nested KVM): 150 million visits, 3 million NMIs (1.19 million + 60 000), 0 errors.
- NMI from the QEMU monitor (real LINT1 path, CPU 0 only, Linux masks LINT1 on the others): AMD nested and Intel passed (150 of 150 handed to Linux).
- Intel: Linux's NMI entry starts with ENDBR64; the gate entry points of this module have ENDBR64; IBT/PCID active in the guest, no #CP.
- Still open: real Arch VM without nesting, MCE/#DF/#DB in foreign code, swapping the GS base, FPU/AVX state, IF=1 in foreign code, disabling S_CET if the foreign code has no ENDBR.
