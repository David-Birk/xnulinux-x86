obj-m += m0_world.o
m0_world-y := m0_main.o world.o
# hand-written asm that switches CR3/GDT/IDT/TSS: objtool does not apply to this module
OBJECT_FILES_NON_STANDARD := y
KDIR ?= /usr/lib/modules/$(shell uname -r)/build
all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules
clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
