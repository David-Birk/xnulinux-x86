#!/bin/bash
# blocktrace.sh [boot-args]: boot under QEMU gdbstub, log call chains at thread_block_reason; print those containing kernel_bootstrap_thread
M=${M:-$(cd "$(dirname "$0")/.." && pwd)}; ARGS=${1:--v serial=3 cpus=1 rd=md0}; PORT=${PORT:-12370}
NM="$M/prefix/bin/x86_64-apple-darwin25-nm $M/out/kernel.development.unstripped"
TB=$($NM | awk '$3=="_thread_block_reason"{print $1}')
cat > /tmp/claude-1000/bt.gdb <<G
set pagination off
set architecture i386:x86-64
target remote 127.0.0.1:$PORT
hbreak *0x$TB
set \$n = 0
while \$n < ${NBLOCK:-80}
  continue
  set \$f = \$rbp
  printf "BLOCK#%d ret0=%lx", \$n, *(unsigned long*)\$rsp
  set \$i = 0
  while \$i < 10 && \$f > 0xffffff0000000000
    printf " %lx", *(unsigned long*)(\$f + 8)
    set \$f = *(unsigned long*)\$f
    set \$i = \$i + 1
  end
  printf "\n"
  set \$n = \$n + 1
end
kill
quit
G
qemu-system-x86_64 -machine q35 -accel kvm -cpu Skylake-Client,-hle,-rtm,vendor=GenuineIntel,+invtsc -m 2048 -smp 1 -display none -serial file:$M/out/bt.log -no-reboot -kernel $M/boot/stub.elf -initrd $M/out/kernel.development${RD:+,$RD} -append "$ARGS" -gdb tcp::$PORT -S > /dev/null 2>&1 &
Q=$!; sleep 2; timeout ${SECS:-60} gdb -q -batch -x /tmp/claude-1000/bt.gdb 2>&1 | grep -a "^BLOCK" > $M/out/bt.txt; kill $Q 2>/dev/null; wait $Q 2>/dev/null
$NM | grep -E " [Tt] " | sed 's/^\([0-9a-f]*\) [Tt] /\1 T /' > /tmp/claude-1000/syms.txt
BS=$(awk '$3=="_kernel_bootstrap_thread"{print $1}' <($NM | sed 's/^\([0-9a-f]*\) . /\1 T /;s/^/ /' | awk '{print $1" "$2" "$3}'))
python3 - <<PY
import bisect
syms=[]
for l in open("/tmp/claude-1000/syms.txt"):
    a,_,n=l.split(None,2); syms.append((int(a,16),n.strip()))
syms.sort(); keys=[a for a,_ in syms]
def nm(a):
    i=bisect.bisect_right(keys,a)-1
    return syms[i][1] if i>=0 else "?"
shown=0
for l in open("$M/out/bt.txt"):
    parts=l.split(); addrs=[int(x.replace("ret0=",""),16) for x in parts[1:]]
    names=[nm(a) for a in addrs]
    if any("kernel_bootstrap_thread" in n for n in names):
        print(parts[0], " <- ".join(n for n in names[:9])); shown+=1
print("total blocks logged:", sum(1 for _ in open("$M/out/bt.txt")), "bootstrap-thread blocks:", shown)
PY
