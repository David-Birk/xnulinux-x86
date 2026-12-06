#!/bin/bash
# Boot the bare XNU kernel in QEMU via the m1 stub. Usage: run.sh LOG SECONDS "boot-args" [extra qemu args]
# Only kills its own QEMU (the Tahoe VM is also qemu-system-x86_64).
M=${M:-$(cd "$(dirname "$0")/.." && pwd)}
LOG=$1; SECS=${2:-20}; ARGS=${3:--v serial=3 cpus=1}; shift 3
rm -f $M/out/mon.sock $LOG
qemu-system-x86_64 -machine q35 -accel ${ACCEL:-kvm} -cpu ${CPU:-Skylake-Client,-hle,-rtm,vendor=GenuineIntel,+invtsc} -m 2048 -smp 1 -display none \
  -serial file:$LOG -monitor unix:$M/out/mon.sock,server,nowait -no-reboot -kernel $M/boot/stub.elf -initrd $M/out/kernel.development${RD:+,$RD} -append "$ARGS" "$@" >/dev/null 2>&1 &
Q=$!; sleep $SECS
# panic text from the kernel debug buffer (the console may not be up yet)
B=$(prefix=$M/prefix/bin; $prefix/x86_64-apple-darwin25-nm $M/out/kernel.development.unstripped | awk '$3=="_debug_buf_base"{print $1}')
P=$(printf "x/gx 0x$B\n" | timeout 5 socat - UNIX-CONNECT:$M/out/mon.sock 2>/dev/null | tr -d '\r' | grep -aoE ": 0x[0-9a-f]+" | head -1 | cut -c3-)
printf "x/2048bx $P\n" | timeout 10 socat - UNIX-CONNECT:$M/out/mon.sock 2>/dev/null | tr -d '\r' | grep -aE "^[0-9a-f]{16}:" > $M/out/dbgbuf.hex
printf "info registers\n" | timeout 5 socat - UNIX-CONNECT:$M/out/mon.sock 2>/dev/null | tr -d "\r" | grep -aE "^RAX|^RBX|^RCX|^RDX|^RSI|^RDI|^RBP|^RSP|^R8 |^R9 |^RIP|^CR" > $M/out/rip.txt
kill $Q; wait $Q 2>/dev/null
python3 -I - <<PY
import re
b=bytearray()
for l in open("$M/out/dbgbuf.hex"): b+=bytes(int(x,16) for x in re.findall(r'0x([0-9a-f]{2})',l))
print("--- kernel debug buffer:", repr(bytes(b).split(b"\0")[0].decode("latin1")[:1200]))
PY
echo "--- $(cat $M/out/rip.txt)"; echo "--- serial log: $LOG ($(wc -c <$LOG) bytes)"
