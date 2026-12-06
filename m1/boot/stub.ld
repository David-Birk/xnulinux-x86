ENTRY(_start)
SECTIONS { . = 0x4000000; .multiboot : { *(.multiboot) } .text : { *(.text*) } .rodata : { *(.rodata*) } .data : { *(.data*) } .bss : { *(.bss*) } }
