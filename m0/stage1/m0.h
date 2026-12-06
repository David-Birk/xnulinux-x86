/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef M0_H
#define M0_H
#include <linux/types.h>

/*
 * One 64 KiB, 64 KiB-aligned region (order-4 allocation) holds everything the foreign world touches:
 *   +0x0000 ctl + mailbox (+0x800)   +0x1000 GDT (TSS descriptor at selector 0x40, TSS at +0x1800)
 *   +0x2000 IDT                      +0x3000..0x7000 main stack   +0x7000..0xB000 NMI stack (IST1)
 *   +0xB000..0xF000 #DF/#MC stack (IST2/IST3)   +0xF000 guard page (unmapped)
 * An exception handler finds ctl as (rsp & ~0xffff): every stack it can run on lies inside the region.
 */
#define M0_REGION_ORDER	4
#define M0_REGION_SIZE	(1UL << 16)
#define M0_OFF_GDT	0x1000
#define M0_OFF_TSS	0x1800
#define M0_OFF_IDT	0x2000
#define M0_OFF_STACK	0x7000	/* top of the main stack */
#define M0_OFF_NMI	0xb000	/* top of the NMI stack */
#define M0_OFF_DF	0xf000	/* top of the #DF/#MC stack */
#define M0_OFF_MBOX	0x800
#define M0_TR		0x40	/* Linux's GDT_ENTRY_TSS * 8, checked at load */

/* world.S addresses these fields by offset */
struct m0_ctl {
	u64 saved_rsp;		/* 0x00 */
	u64 lin_cr3;		/* 0x08 */
	u64 for_cr3;		/* 0x10 */
	u64 for_stack_top;	/* 0x18 */
	u64 lin_gdt_rw;		/* 0x20 writable alias of Linux's GDT, to clear the TSS busy bit */
	u64 status;		/* 0x28 */
	u64 fault_vec;		/* 0x30 */
	u64 fault_err;		/* 0x38 */
	u64 fault_rip;		/* 0x40 */
	u64 fault_cr2;		/* 0x48 */
	u64 nmi_count;		/* 0x50 */
	u64 mode;		/* 0x58 */
	u8 lin_gdtr[16];	/* 0x60 */
	u8 lin_idtr[16];	/* 0x70 */
	u8 for_gdtr[16];	/* 0x80 */
	u8 for_idtr[16];	/* 0x90 */
	u8 lin_gdtr_rw[16];	/* 0xa0 Linux's GDT through its writable alias: ltr needs to write the busy bit */
	u64 lin_nmi_top;	/* 0xb0 top of Linux's NMI IST stack on this CPU */
	u64 lin_nmi_entry;	/* 0xb8 Linux's NMI entry point (its IDT gate 2) */
	u64 spin_cycles;	/* 0xc0 */
	u64 nmi_bounced;	/* 0xc8 NMIs that hit the fully foreign world and were handed to Linux */
	u64 nmi_partial;	/* 0xd0 NMIs that hit a switch window and restarted it */
	u64 spin_iters;		/* 0xd8 */
	u64 nmi_unexpected;	/* 0xe0 */
};

#define M0_MODE_NOP	0
#define M0_MODE_HELLO	1
#define M0_MODE_PF	2	/* touch an address the foreign space does not map */
#define M0_MODE_UD	3
#define M0_MODE_SPIN	4	/* spin for spin_cycles TSC cycles with canary registers, return 4 if they survived */

u64 m0_world_enter(struct m0_ctl *c);
extern char m0_stubs[];
extern char m0_nmi_entry[];
extern char m0_nmi_resume[], m0_enter_restart[], m0_leave[];		/* 256 exception stubs, 16 bytes apart */
#endif
