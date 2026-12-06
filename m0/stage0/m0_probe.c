// SPDX-License-Identifier: GPL-2.0-only
/* M0 stage 0: read-only probe of the CPU state a foreign kernel would have to take over. Changes nothing. */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/smp.h>
#include <linux/preempt.h>
#include <linux/utsname.h>
#include <asm/msr.h>
#include <asm/desc.h>
#include <asm/processor.h>
#include <asm/tlbflush.h>

#define MSR_S_CET 0x6a2
#define MSR_U_CET 0x6a0

static void show_msr(const char *name, u32 msr)
{
	u64 v;

	if (rdmsrq_safe(msr, &v))
		pr_info("m0: %-14s (%#x) not readable\n", name, msr);
	else
		pr_info("m0: %-14s (%#x) = %#llx\n", name, msr, v);
}

static int __init m0_init(void)
{
	struct desc_ptr idt, gdt;
	unsigned long tr;
	int cpu = get_cpu();

	store_idt(&idt);
	native_store_gdt(&gdt);
	store_tr(tr);
	pr_info("m0: cpu %d, kernel %s\n", cpu, utsname()->release);
	pr_info("m0: CR0=%#lx CR3=%#lx CR4=%#lx\n", read_cr0(), __read_cr3(), __read_cr4());
	pr_info("m0: CR4: PCIDE=%d SMEP=%d SMAP=%d PGE=%d FSGSBASE=%d CET=%d PKE=%d\n",
		!!(__read_cr4() & X86_CR4_PCIDE), !!(__read_cr4() & X86_CR4_SMEP), !!(__read_cr4() & X86_CR4_SMAP),
		!!(__read_cr4() & X86_CR4_PGE), !!(__read_cr4() & X86_CR4_FSGSBASE),
		!!(__read_cr4() & X86_CR4_CET), !!(__read_cr4() & X86_CR4_PKE));
	pr_info("m0: IDT base=%#lx limit=%u, GDT base=%#lx limit=%u, TR=%#lx\n", idt.address, idt.size, gdt.address,
		gdt.size, tr);
	show_msr("EFER", MSR_EFER);
	show_msr("STAR", MSR_STAR);
	show_msr("LSTAR", MSR_LSTAR);
	show_msr("CSTAR", MSR_CSTAR);
	show_msr("SYSCALL_MASK", MSR_SYSCALL_MASK);
	show_msr("GS_BASE", MSR_GS_BASE);
	show_msr("KERNEL_GS_BASE", MSR_KERNEL_GS_BASE);
	show_msr("FS_BASE", MSR_FS_BASE);
	show_msr("S_CET", MSR_S_CET);
	show_msr("U_CET", MSR_U_CET);
	show_msr("APIC_BASE", MSR_IA32_APICBASE);
	show_msr("TSC_DEADLINE", MSR_IA32_TSC_DEADLINE);
	pr_info("m0: LSTAR is entry_SYSCALL_64: %s\n", ({ u64 v = 0; rdmsrq_safe(MSR_LSTAR, &v); v; }) ? "set" : "unset");
	pr_info("m0: PTI active: %d, PCID feature: %d, nmi_watchdog hardlockup: see /proc/sys/kernel/nmi_watchdog\n",
		boot_cpu_has(X86_FEATURE_PTI), boot_cpu_has(X86_FEATURE_PCID));
	pr_info("m0: IBT feature: %d, SHSTK feature: %d, hypervisor: %d\n", boot_cpu_has(X86_FEATURE_IBT),
		boot_cpu_has(X86_FEATURE_SHSTK), boot_cpu_has(X86_FEATURE_HYPERVISOR));
	put_cpu();
	return 0;
}

static void __exit m0_exit(void)
{
	pr_info("m0: unloaded\n");
}

module_init(m0_init);
module_exit(m0_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("M0 stage 0: read-only CPU state probe");
