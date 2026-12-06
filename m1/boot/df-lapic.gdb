set pagination off
set confirm off
set architecture i386:x86-64
target remote 127.0.0.1:12357
hbreak *0xffffff80004d5a30 if $rdi != 0
continue
set $b = *(unsigned long *)0xffffff800103ce48
delete
hbreak *($b + 0x2790)
hbreak *($b + 0x2280)
hbreak *($b + 0x24b0)
hbreak *($b + 0x25c0)
continue
shell /tmp/claude-1000/q.sh "info lapic" | grep -aE "ISR|IRR|Timer|LVTT" > ${M1_DIR:-m1}/out/g10.lapic
shell /tmp/claude-1000/q.sh "info registers" | grep -aE "^(RIP|RSP|RFL|CR2)" > ${M1_DIR:-m1}/out/g10.regs
kill
quit
