#!/bin/bash
# cycle-vb.sh N IMAGE: build in the VM, fetch the kernel, boot with root on virtio-blk. Needs VM_USER.
set -e
M=${M:-$(cd "$(dirname "$0")/.." && pwd)}
S="-i $HOME/.ssh/tahoe_vm -o IdentitiesOnly=yes -o BatchMode=yes"
V=${VM_USER:?set VM_USER=<account in the VM>}@localhost
B=xnu/BUILD/obj/DEVELOPMENT_X86_64
ssh $S -p 2222 $V '~/vm-build.sh > ~/full.log 2>&1' || { ssh $S -p 2222 $V 'grep -a "error:\|Undefined\|duplicate sym" ~/full.log | head'; exit 1; }
for f in kernel.development kernel.development.unstripped; do scp -q $S -P 2222 $V:$B/$f $M/out/; done
bash $M/boot/run.sh $M/out/boot$1.log ${SECS:-90} "-v serial=3 cpus=1 rd=vb0 ${EXTRA_ARGS:-}" -drive file=$2,format=raw,if=none,id=d0,snapshot=on -device virtio-blk-pci,drive=d0,disable-modern=on > $M/out/run$1.txt 2>&1
tr -d '\r' < $M/out/boot$1.log | sed -n '/hello from userspace/,$p' | cut -c1-220 | head -${LINES_OUT:-30}
