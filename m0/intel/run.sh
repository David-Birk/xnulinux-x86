#!/bin/bash
# Usage: run.sh <path/to/m0_world.ko> "<module params>" [extra qemu args]. Runs on the Arch VM; output in ./out/$RUN/.
# env: ACCEL (tcg|kvm) CPU RUN QEMU_TIMEOUT MAXINT MON_NMIS (count) MON_GAP_MS (default 50)
set -e
KO=$(readlink -f "$1"); PARAMS="$2"; shift 2
cd "$(dirname "$0")"
W=${RUN:-default}; O=out/$W; B=build/$W
mkdir -p "$O" "$B" build
[ build/init -nt init.c ] || gcc -O2 -static -o build/init init.c
rm -f "$O"/ints.log "$O"/mon.sock; rm -rf "$B"/root && mkdir -p "$B"/root
cp build/init "$B"/root/init; cp "$KO" "$B"/root/m0_world.ko; echo "$PARAMS" > "$B"/root/params
(cd "$B"/root && find . | cpio -o -H newc --quiet | gzip -1 > ../m0.cpio.gz)
if [ -n "$MON_NMIS" ]; then
  ( python3 - "$O" "$MON_NMIS" "${MON_GAP_MS:-50}" <<'PY' ) &
import socket, sys, time, os
o, n, gap = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]) / 1000.0
for _ in range(600):
    if os.path.exists(o + "/mon.sock") and "INIT: loading" in open(o + "/console.log", errors="ignore").read():
        break
    time.sleep(0.05)
s = socket.socket(socket.AF_UNIX); s.connect(o + "/mon.sock"); s.settimeout(1)
try: s.recv(4096)
except Exception: pass
time.sleep(0.3)
s.sendall(("cpu %s\n" % os.environ.get("MON_CPU", "1")).encode()); time.sleep(0.1)
for _ in range(n):
    s.sendall(b"nmi\n"); time.sleep(gap)
    try: s.recv(4096)
    except Exception: pass
PY
fi
timeout "${QEMU_TIMEOUT:-300}" qemu-system-x86_64 -accel "${ACCEL:-tcg}" -cpu "${CPU:-max}" -m 1G -smp 2 \
  -kernel "${KERNEL:-/boot/vmlinuz-linux}" -initrd "$B"/m0.cpio.gz \
  -append "console=ttyS0 loglevel=8 panic=-1 rdinit=/init nokaslr" \
  -nographic -no-reboot -monitor unix:"$O"/mon.sock,server=on,wait=off -d int,cpu_reset,guest_errors -D /dev/fd/3 "$@" \
  3> >(grep --line-buffered -A26 -E "^ *[0-9]+: v=.*IP=0010:ffffffffc04|Triple" | head -n "${MAXINT:-300}" > "$O"/ints.log) > "$O"/console.log 2>&1 || echo "qemu exit $?" >> "$O"/console.log
wait
