#!/bin/bash
# cycle.sh N [boot-args]: wait for the VM build, fetch kernel, boot as out/bootN.log, print log tail + resolved panic backtrace
set -u; cd "${M:-$(dirname "$0")/..}"
VM=${VM_USER:?set VM_USER to the account name in the macOS VM}@localhost
N=$1; ARGS=${2:--v serial=3 cpus=1}
SSH="ssh -i $HOME/.ssh/tahoe_vm -o IdentitiesOnly=yes -o BatchMode=yes -p 2222 $VM"
for i in $(seq 1 55); do $SSH 'grep -q FINISHED ~/build.log' && break; sleep 10; done
$SSH 'grep -E "error:" ~/build.log | grep -v "xcodebuild\|xcrun" | head -5'
B=xnu/BUILD/obj/DEVELOPMENT_X86_64
scp -q -i ~/.ssh/tahoe_vm -o IdentitiesOnly=yes -P 2222 $VM:$B/kernel.development out/kernel.development
scp -q -i ~/.ssh/tahoe_vm -o IdentitiesOnly=yes -P 2222 $VM:$B/kernel.development.unstripped out/kernel.development.unstripped
prefix/bin/x86_64-apple-darwin25-nm -n out/kernel.development.unstripped | grep -E " [Tt] " | sed 's/^\([0-9a-f]*\) [Tt] /\1 T /' > /tmp/claude-1000/syms.txt
boot/run.sh out/boot$N.log ${SECS:-30} "$ARGS" > out/run$N.txt 2>&1
tr -d '\r' < out/boot$N.log | sed -n '/swapfile GC/,$p' | grep -v "^0xff\|^ *can.t\|^Process name\|^Boot args\|^Kernel UUID\|^roots\|^KernelCache\|^Kernel slide\|^Kernel text\|^__HIB\|^System \|^Panic diags\|^Hibernation\|^Last Sleep\|^  \(Uptime\|Sleep\|Wake\)\|^Compressor\|^Zone info\|^  \.\|^  \(Zone\|Metadata\|Bitmaps\|Extra\)\|^loaded kexts\|^\*\* In Memory\|^MACH Reboot\|^$" | cut -c1-200 | head -${LINES_OUT:-25}
tr -d '\r' < out/boot$N.log | sed -n '/^Backtrace/,/^ *can.t perform/p' | grep -oE ": 0xffffff80[0-9a-f]{8}" | cut -c3- | while read a; do awk -v A=${a#0x} '$1<=A{l=$0} END{print A, l}' /tmp/claude-1000/syms.txt; done | sort -u | grep -v "_kernel_trap\|trap_from\|_panic\|Debugger\|handle_deb\|call_cont\|kdp_i386" | head -12
