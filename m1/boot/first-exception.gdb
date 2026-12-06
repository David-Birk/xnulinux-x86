set pagination off
set confirm off
set architecture i386:x86-64
target remote 127.0.0.1:12348
hbreak *0xffffff80004e2d90
continue
set $b = *(unsigned long *)0xffffff800103ce48
printf "dblmap_base=%lx\n", $b
delete
hbreak *($b + 0x2790)
hbreak *($b + 0x15a0)
hbreak *($b + 0x25c0)
hbreak *($b + 0x24b0)
continue
printf "FIRST EXCEPTION rip=%lx rsp=%lx\n", $rip, $rsp
x/10gx $rsp
info registers cr0 cr2 cr3 cr4 efer
x/2gx 0xffffffffffffcf00
x/2gx 0xffffffffffffc000
kill
quit
