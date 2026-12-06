// SPDX-License-Identifier: GPL-2.0-only
/*
 * M0 stage 1-2: a foreign "world" on this CPU with its own CR3, GDT, IDT and TSS, entered and left with
 * interrupts off. Everything runs in module init; the module frees its memory and stays loaded only as a no-op.
 */
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/gfp.h>
#include <linux/mm.h>
#include <linux/io.h>
#include <linux/vmalloc.h>
#include <linux/sched.h>
#include <linux/cpumask.h>
#include <linux/ktime.h>
#include <linux/irqflags.h>
#include <linux/string.h>
#include <asm/desc.h>
#include <asm/nmi.h>
#include <asm/traps.h>
#include <asm/apic.h>
#include <asm/irq_vectors.h>
#include <asm/tsc.h>
#include <linux/smp.h>
#include <linux/delay.h>
#include <linux/atomic.h>
#include <linux/kthread.h>
#include <asm/processor.h>
#include <asm/tlbflush.h>
#include "m0.h"

static int cpu = -1;
static int iters = 100000;
static bool test_fault;
static bool nmi_test;
static int nmis = 1, spin_ms = 200, spin_us, nmi_loops = 1, nmi_gap_us = 500, nmi_delay_ms = 20;
module_param(cpu, int, 0444);
MODULE_PARM_DESC(cpu, "CPU to run on (default: the highest online one)");
module_param(iters, int, 0444);
MODULE_PARM_DESC(iters, "round trips for the timing loop");
module_param(nmi_test, bool, 0444);
MODULE_PARM_DESC(nmi_test, "stage 4: NMIs sent from another CPU while this one spins in the foreign world");
module_param(nmis, int, 0444);
module_param(spin_ms, int, 0444);
module_param(spin_us, int, 0444);
MODULE_PARM_DESC(nmi_loops, "stage 4: how many short visits to the foreign world while the NMIs arrive (stress)");
module_param(nmi_loops, int, 0444);
module_param(nmi_gap_us, int, 0444);
module_param(nmi_delay_ms, int, 0444);
module_param(test_fault, bool, 0444);
MODULE_PARM_DESC(test_fault, "also run the #PF and #UD aborts (stage 3 preview)");

#define PTE_ADDR	0x000ffffffffff000ULL
#define PTE_P_A		0x21ULL			/* present, accessed: read-only, executable */
#define PTE_DATA	(0x63ULL | (1ULL << 63))	/* P, RW, A, D, NX */
#define PTE_TBL		0x23ULL			/* P, RW, A */

static void *tbl_pages[64];
static int ntbl;

static u64 *new_table(void)
{
	void *p;

	if (ntbl >= ARRAY_SIZE(tbl_pages))
		return NULL;
	p = (void *)get_zeroed_page(GFP_KERNEL);
	if (p)
		tbl_pages[ntbl++] = p;
	return p;
}

static u64 *next_level(u64 *tbl, unsigned int idx)
{
	u64 *n;

	if (tbl[idx] & 1)
		return phys_to_virt(tbl[idx] & PTE_ADDR);
	n = new_table();
	if (n)
		tbl[idx] = virt_to_phys(n) | PTE_TBL;
	return n;
}

static bool l5;	/* CR4.LA57: the root is a PML5 and the 4-level tree hangs below it */

static int map_page(u64 *root, unsigned long va, u64 pa, u64 flags)
{
	u64 *pml4 = l5 ? next_level(root, (va >> 48) & 511) : root;
	u64 *pdpt = pml4 ? next_level(pml4, (va >> 39) & 511) : NULL;
	u64 *pd = pdpt ? next_level(pdpt, (va >> 30) & 511) : NULL;
	u64 *pt = pd ? next_level(pd, (va >> 21) & 511) : NULL;

	if (!pt)
		return -ENOMEM;
	pt[(va >> 12) & 511] = (pa & PTE_ADDR) | flags;
	return 0;
}

static void put_gate(u8 *idt, int vec)
{
	unsigned long a = vec == 2 ? (unsigned long)m0_nmi_entry : (unsigned long)m0_stubs + 16 * vec;
	u8 ist = vec == 2 ? 1 : vec == 8 ? 2 : vec == 18 ? 3 : 0;
	struct { u16 o0, sel; u8 ist, type; u16 o1; u32 o2, zero; } __packed g = {
		.o0 = a & 0xffff, .sel = __KERNEL_CS, .ist = ist, .type = 0x8e,
		.o1 = (a >> 16) & 0xffff, .o2 = a >> 32,
	};

	memcpy(idt + 16 * vec, &g, sizeof(g));
}

static void put_tss_desc(u8 *gdt, unsigned long tss)
{
	struct { u16 l0, b0; u8 b1, type, l1, b2; u32 b3, zero; } __packed d = {
		.l0 = sizeof(struct x86_hw_tss) - 1, .b0 = tss & 0xffff, .b1 = (tss >> 16) & 0xff, .type = 0x89,
		.b2 = (tss >> 24) & 0xff, .b3 = tss >> 32,
	};

	memcpy(gdt + M0_TR, &d, sizeof(d));
}

static unsigned long d_idt_base(struct m0_ctl *c)
{
	struct desc_ptr d;

	memcpy(&d, c->lin_idtr, 10);
	return d.address;
}

static u64 call_world(struct m0_ctl *c, u8 *for_gdt, u64 mode)
{
	unsigned long flags;
	struct desc_ptr d;
	u64 st;

	local_irq_save(flags);
	for_gdt[M0_TR + 5] = 0x89;	/* ltr marks it busy; a second ltr of a busy TSS faults */
	c->mode = mode;
	c->lin_cr3 = __read_cr3();
	native_store_gdt(&d);
	memcpy(c->lin_gdtr, &d, 10);
	store_idt(&d);
	memcpy(c->lin_idtr, &d, 10);
	c->lin_gdt_rw = (u64)get_cpu_gdt_rw(smp_processor_id());
	d.address = c->lin_gdt_rw;
	native_store_gdt(&d);
	d.address = c->lin_gdt_rw;
	memcpy(c->lin_gdtr_rw, &d, 10);
	c->lin_nmi_top = per_cpu(cpu_tss_rw, smp_processor_id()).x86_tss.ist[IST_INDEX_NMI];
	c->lin_nmi_entry = gate_offset((gate_desc *)d_idt_base(c) + X86_TRAP_NMI);
	st = m0_world_enter(c);
	local_irq_restore(flags);
	return st;
}

static void free_all(u64 *pml4, struct page *region)
{
	while (ntbl)
		free_page((unsigned long)tbl_pages[--ntbl]);
	if (pml4)
		free_page((unsigned long)pml4);
	if (region)
		__free_pages(region, M0_REGION_ORDER);
}

/* ---- stage 4: Linux's side of the NMI test ---- */
static struct m0_ctl *test_ctl;
static int test_cpu;
static unsigned long text_lo, text_hi;
static atomic_t from_module = ATOMIC_INIT(0), linux_nmis = ATOMIC_INIT(0), linux_nmis_bad = ATOMIC_INIT(0), sent = ATOMIC_INIT(0), sender_done = ATOMIC_INIT(0);

/* Runs in Linux's NMI handler: the state must be Linux's, whatever the foreign world was doing */
static int m0_nmi_handler(unsigned int type, struct pt_regs *regs)
{
	struct desc_ptr gdt, idt;
	unsigned long tr;
	struct m0_ctl *c = test_ctl;

	if (!c || smp_processor_id() != test_cpu)
		return NMI_DONE;
	native_store_gdt(&gdt);
	store_idt(&idt);
	store_tr(tr);
	/*
	 * Only an NMI that came back from the foreign world has a known state: its frame returns to one of the three labels
	 * the foreign handler builds. One that hits Linux elsewhere (between two visits, or the Linux half of the module) may
	 * find another task's CR3 or a ctl that is not filled yet.
	 */
	if (regs->ip == (unsigned long)m0_nmi_resume || regs->ip == (unsigned long)m0_enter_restart ||
	    regs->ip == (unsigned long)m0_leave) {
		atomic_inc(&from_module);
		if (__read_cr3() != c->lin_cr3 || tr != M0_TR || gdt.address != *(u64 *)(c->lin_gdtr + 2) ||
		    idt.address != *(u64 *)(c->lin_idtr + 2))
			atomic_inc(&linux_nmis_bad);
	}
	atomic_inc(&linux_nmis);
	return NMI_HANDLED;
}

static int nmi_sender(void *unused)
{
	int i;

	msleep(nmi_delay_ms);
	for (i = 0; i < nmis; i++) {
		apic->send_IPI(test_cpu, NMI_VECTOR);
		atomic_inc(&sent);
		udelay(nmi_gap_us);
		if ((i & 63) == 63)
			cond_resched();
	}
	atomic_set(&sender_done, 1);
	return 0;
}

static int __init m0_init(void)
{
	struct module_memory *text = &THIS_MODULE->mem[MOD_TEXT];
	struct desc_ptr d;
	struct page *region;
	struct m0_ctl *c;
	struct x86_hw_tss *tss;
	u8 *base, *gdt, *idt;
	u64 *pml4, st;
	unsigned long off;
	int i, err = 0, tr;

	BUILD_BUG_ON(offsetof(struct m0_ctl, saved_rsp) != 0x00 || offsetof(struct m0_ctl, lin_cr3) != 0x08 ||
		     offsetof(struct m0_ctl, for_cr3) != 0x10 || offsetof(struct m0_ctl, for_stack_top) != 0x18 ||
		     offsetof(struct m0_ctl, lin_gdt_rw) != 0x20 || offsetof(struct m0_ctl, status) != 0x28 ||
		     offsetof(struct m0_ctl, fault_vec) != 0x30 || offsetof(struct m0_ctl, fault_err) != 0x38 ||
		     offsetof(struct m0_ctl, fault_rip) != 0x40 || offsetof(struct m0_ctl, fault_cr2) != 0x48 ||
		     offsetof(struct m0_ctl, nmi_count) != 0x50 || offsetof(struct m0_ctl, mode) != 0x58 ||
		     offsetof(struct m0_ctl, lin_gdtr) != 0x60 || offsetof(struct m0_ctl, lin_idtr) != 0x70 ||
		     offsetof(struct m0_ctl, for_gdtr) != 0x80 || offsetof(struct m0_ctl, for_idtr) != 0x90 ||
		     offsetof(struct m0_ctl, lin_gdtr_rw) != 0xa0 || offsetof(struct m0_ctl, lin_nmi_top) != 0xb0 ||
		     offsetof(struct m0_ctl, lin_nmi_entry) != 0xb8 || offsetof(struct m0_ctl, spin_cycles) != 0xc0 ||
		     offsetof(struct m0_ctl, nmi_bounced) != 0xc8 || offsetof(struct m0_ctl, nmi_partial) != 0xd0 ||
		     offsetof(struct m0_ctl, spin_iters) != 0xd8 || offsetof(struct m0_ctl, nmi_unexpected) != 0xe0);

	if (cpu < 0)
		cpu = cpumask_last(cpu_online_mask);
	if (!cpu_online(cpu))
		return -EINVAL;
	err = set_cpus_allowed_ptr(current, cpumask_of(cpu));
	if (err)
		return err;
	l5 = !!(__read_cr4() & X86_CR4_LA57);
	store_tr(tr);
	if (tr != M0_TR) {
		pr_err("m0: TR is %#x, expected %#x\n", tr, M0_TR);
		return -ENODEV;
	}

	region = alloc_pages(GFP_KERNEL | __GFP_ZERO, M0_REGION_ORDER);
	if (!region)
		return -ENOMEM;
	base = page_address(region);
	if ((unsigned long)base & (M0_REGION_SIZE - 1)) {
		pr_err("m0: region %px not 64K aligned\n", base);
		free_all(NULL, region);
		return -EINVAL;
	}
	c = (struct m0_ctl *)base;
	gdt = base + M0_OFF_GDT;
	idt = base + M0_OFF_IDT;
	tss = (struct x86_hw_tss *)(base + M0_OFF_TSS);
	pml4 = (u64 *)get_zeroed_page(GFP_KERNEL);
	if (!pml4) {
		free_all(NULL, region);
		return -ENOMEM;
	}

	/* foreign GDT: Linux's, so every selector in use stays valid, with our TSS in Linux's TR slot */
	native_store_gdt(&d);
	memcpy(gdt, (void *)d.address, min_t(unsigned int, d.size + 1, 0x100));
	put_tss_desc(gdt, (unsigned long)tss);
	tss->sp0 = (unsigned long)base + M0_OFF_STACK;
	tss->ist[0] = (unsigned long)base + M0_OFF_NMI;
	tss->ist[1] = tss->ist[2] = (unsigned long)base + M0_OFF_DF;
	tss->io_bitmap_base = sizeof(*tss);
	for (i = 0; i < 256; i++)
		put_gate(idt, i);

	/* foreign address space: the region (not its guard page) and the module's text, at the same addresses */
	for (i = 0; i < 15 && !err; i++)
		err = map_page(pml4, (unsigned long)base + i * PAGE_SIZE, virt_to_phys(base + i * PAGE_SIZE), PTE_DATA);
	for (off = 0; off < text->size && !err; off += PAGE_SIZE) {
		unsigned long va = (unsigned long)text->base + off;

		err = map_page(pml4, va, PFN_PHYS(vmalloc_to_pfn((void *)va)), PTE_P_A);
	}
	if (err)
		goto out;

	c->for_cr3 = virt_to_phys(pml4);
	c->for_stack_top = (unsigned long)base + M0_OFF_STACK;
	d.size = 0xff;
	d.address = (unsigned long)gdt;
	memcpy(c->for_gdtr, &d, 10);
	d.size = 4095;
	d.address = (unsigned long)idt;
	memcpy(c->for_idtr, &d, 10);

	pr_info("m0: %d-level paging, cpu %d, region %px, foreign CR3 %#llx, module text %px+%#x\n", l5 ? 5 : 4, cpu,
		base, c->for_cr3,
		text->base, text->size);

	st = call_world(c, gdt, M0_MODE_HELLO);
	pr_info("m0: stage 2: status %llu, mailbox: \"%s\"\n", st, (char *)base + M0_OFF_MBOX);
	if (st != 1) {
		err = -EIO;
		goto out;
	}

	{
		u64 t0 = ktime_get_ns(), t1;

		for (i = 0; i < iters; i++) {
			if (call_world(c, gdt, M0_MODE_NOP) != 0) {
				pr_err("m0: stage 1: round trip %d failed, status %#llx\n", i, c->status);
				err = -EIO;
				goto out;
			}
			cond_resched();
		}
		t1 = ktime_get_ns();
		pr_info("m0: stage 1: %d round trips ok, %llu ns each, NMIs swallowed: %llu\n", iters,
			iters ? (t1 - t0) / iters : 0, c->nmi_count);
	}

	if (test_fault) {
		st = call_world(c, gdt, M0_MODE_PF);
		pr_info("m0: #PF test: status %#llx vec %llu err %#llx rip %#llx cr2 %#llx\n", st, c->fault_vec,
			c->fault_err, c->fault_rip, c->fault_cr2);
		st = call_world(c, gdt, M0_MODE_UD);
		pr_info("m0: #UD test: status %#llx vec %llu rip %#llx\n", st, c->fault_vec, c->fault_rip);
	}
	if (nmi_test) {
		int other = cpumask_first(cpu_online_mask), tries = 0, bad_visits = 0, sent_in_loop;
		struct task_struct *sender;
		u64 loop_t0, loop_ns;

		if (other == cpu)
			other = cpumask_next(other, cpu_online_mask);
		if (other >= nr_cpu_ids) {
			pr_err("m0: stage 4 needs a second CPU\n");
			err = -EINVAL;
			goto out;
		}
		text_lo = (unsigned long)text->base;
		text_hi = text_lo + text->size;
		test_ctl = c;
		test_cpu = cpu;
		c->spin_cycles = (u64)spin_ms * tsc_khz + (u64)spin_us * tsc_khz / 1000;
		err = register_nmi_handler(NMI_LOCAL, m0_nmi_handler, 0, "m0");
		if (err)
			goto out;
		sender = kthread_create(nmi_sender, NULL, "m0_nmi");
		if (IS_ERR(sender)) {
			err = PTR_ERR(sender);
			unregister_nmi_handler(NMI_LOCAL, "m0");
			goto out;
		}
		get_task_struct(sender);
		kthread_bind(sender, other);
		pr_info("m0: Linux's NMI entry %px starts with %*ph\n", (void *)c->lin_nmi_entry, 4, (void *)c->lin_nmi_entry);
		wake_up_process(sender);
		loop_t0 = ktime_get_ns();
		for (i = 0; i < nmi_loops; i++) {
			st = call_world(c, gdt, M0_MODE_SPIN);
			if (st != 4) {
				bad_visits++;
				pr_err("m0: BAD visit %d: status %#llx vec %llu err %#llx rip %#llx cr2 %#llx after bounced %llu partial %llu\n",
				       i, st, c->fault_vec, c->fault_err, c->fault_rip, c->fault_cr2, c->nmi_bounced, c->nmi_partial);
				break;
			}
			if (nmi_loops > 1)
				cond_resched();
		}
		loop_ns = ktime_get_ns() - loop_t0;
		sent_in_loop = atomic_read(&sent);
		while (!atomic_read(&sender_done) && tries++ < 2000000)
			msleep(1);
		kthread_stop(sender);
		put_task_struct(sender);
		msleep(20);
		unregister_nmi_handler(NMI_LOCAL, "m0");
		test_ctl = NULL;
		pr_info("m0: stage 4: %d visits, bad %d, last status %#llx (4 = registers intact), sent %d, Linux's handler ran %d times (inconsistent state: %d),\n",
			nmi_loops, bad_visits, st, atomic_read(&sent), atomic_read(&linux_nmis), atomic_read(&linux_nmis_bad));
		pr_info("m0: stage 4: the visits took %llu us, %d NMIs had been sent by then\n", loop_ns / 1000, sent_in_loop);
		pr_info("m0: stage 4: bounced from the foreign world %llu, restarted windows %llu (sum %llu), delivered into the module %d, unexpected %llu, spin iterations %llu\n",
			c->nmi_bounced, c->nmi_partial, c->nmi_bounced + c->nmi_partial, atomic_read(&from_module), c->nmi_unexpected, c->spin_iters);
	}
	pr_info("m0: back in Linux: CR3 %#lx, TR %#x\n", __read_cr3(), ({ unsigned long t; store_tr(t); (unsigned int)t; }));
out:
	free_all(pml4, region);
	return err;
}

static void __exit m0_exit(void)
{
}

module_init(m0_init);
module_exit(m0_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("M0 stage 1-2: foreign world with its own CR3, GDT, IDT and TSS");
