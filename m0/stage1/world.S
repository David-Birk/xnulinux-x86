/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * World switch, stage 1-4. Interrupts are off on this CPU; only NMI can arrive.
 * Registers: r14 = ctl everywhere; r15 = saved-context pointer while an NMI is being bounced.
 * Offsets are struct m0_ctl's.
 *
 * Switch order, because an NMI can arrive at any instruction:
 *   Linux -> foreign: IDT, GDT+TR, rsp, then CR3 (the foreign handlers and stacks are valid under both CR3s).
 *   foreign -> Linux: CR3, GDT+TR, IDT last.
 * An NMI is handled by m0_nmi_entry (foreign IDT gate 2):
 *   - in the fully foreign world: save the context on the interrupted stack, switch completely to Linux, hand the NMI
 *     to Linux's own NMI entry on a frame that returns to m0_nmi_resume, which switches back and pops the context;
 *   - in a switch window (CR3 is Linux's): finish the switch to Linux, hand the NMI to Linux on a frame that restarts
 *     the window's code (every window is restartable).
 * NMIs stay masked from the hardware delivery until Linux's handler returns, as for any NMI. A nested NMI in the
 * resume path saves its context below the interrupted rsp, so it nests like a stack.
 */
#include <linux/linkage.h>

	.text

SYM_FUNC_START(m0_world_enter)
	pushq	%rbx
	pushq	%rbp
	pushq	%r12
	pushq	%r13
	pushq	%r14
	pushq	%r15
	movq	%rsp, 0x00(%rdi)
	movq	%rdi, %r14
	.globl	m0_enter_restart
m0_enter_restart:
	lidt	0x90(%r14)
	leaq	0x1000(%r14), %rax
	andb	$0xfd, 0x45(%rax)	/* foreign TSS available again, or a restarted ltr faults */
	lgdt	0x80(%r14)
	movl	$0x40, %eax
	ltr	%ax
	movq	0x18(%r14), %rsp
	movq	0x10(%r14), %rax
	movq	%rax, %cr3
	.globl	m0_enter_after_cr3
m0_enter_after_cr3:
	movq	%r14, %rdi
	call	m0_foreign_main
	movq	%rax, 0x28(%r14)
	jmp	m0_leave
SYM_FUNC_END(m0_world_enter)

/* r14 = ctl; foreign world or a restart. Does not return to its caller: it returns from m0_world_enter. */
SYM_CODE_START(m0_leave)
	movq	0x08(%r14), %rax
	movq	%rax, %cr3
	lgdt	0xa0(%r14)		/* the read-only alias cannot take ltr's busy-bit write */
	movq	0x20(%r14), %rax
	andb	$0xfd, 0x45(%rax)	/* TSS descriptor busy -> available, or ltr faults */
	movl	$0x40, %eax
	ltr	%ax
	lgdt	0x60(%r14)
	lidt	0x70(%r14)
	.globl	m0_leave_end
m0_leave_end:
	movq	0x00(%r14), %rsp
	movq	0x28(%r14), %rax
	popq	%r15
	popq	%r14
	popq	%r13
	popq	%r12
	popq	%rbp
	popq	%rbx
	ret
SYM_CODE_END(m0_leave)

/* The foreign "kernel": rdi = ctl. Mapped RX in the foreign space. */
SYM_FUNC_START_LOCAL(m0_foreign_main)
	movq	0x58(%rdi), %rax
	cmpq	$1, %rax
	je	1f
	cmpq	$2, %rax
	je	2f
	cmpq	$3, %rax
	je	3f
	cmpq	$4, %rax
	je	4f
	xorl	%eax, %eax
	ret
1:
	movabsq	$0x6f6c6c656820304d, %rax
	movq	%rax, 0x800(%rdi)
	movabsq	$0x6874206d6f726620, %rax
	movq	%rax, 0x808(%rdi)
	movabsq	$0x676965726f662065, %rax
	movq	%rax, 0x810(%rdi)
	movabsq	$0x20646c726f77206e, %rax
	movq	%rax, 0x818(%rdi)
	movabsq	$0x335243206e776f28, %rax
	movq	%rax, 0x820(%rdi)
	movabsq	$0x49202c544447202c, %rax
	movq	%rax, 0x828(%rdi)
	movabsq	$0x29535354202c5444, %rax
	movq	%rax, 0x830(%rdi)
	movabsq	$0x0000000000000000, %rax
	movq	%rax, 0x838(%rdi)
	movl	$1, %eax
	ret
2:	movq	0x1000, %rax		/* user-half address: not mapped here, so #PF */
	xorl	%eax, %eax
	ret
3:	ud2
4:	movq	0xc0(%rdi), %rsi
	rdtsc
	shlq	$32, %rdx
	orq	%rdx, %rax
	addq	%rax, %rsi		/* rsi = deadline */
	movabsq	$0x1111111111111111, %r8
	movabsq	$0x2222222222222222, %r9
	movabsq	$0x3333333333333333, %r10
	movabsq	$0x4444444444444444, %r11
	movabsq	$0x5555555555555555, %r12
	movabsq	$0x6666666666666666, %r13
	movabsq	$0x7777777777777777, %rbx
	movabsq	$0x8888888888888888, %rbp
	xorl	%r15d, %r15d
5:	incq	%r15
	rdtsc
	shlq	$32, %rdx
	orq	%rdx, %rax
	cmpq	%rsi, %rax
	jb	5b
	movq	%r15, 0xd8(%rdi)
	movabsq	$0x1111111111111111, %rax
	cmpq	%rax, %r8
	jne	6f
	movabsq	$0x2222222222222222, %rax
	cmpq	%rax, %r9
	jne	6f
	movabsq	$0x3333333333333333, %rax
	cmpq	%rax, %r10
	jne	6f
	movabsq	$0x4444444444444444, %rax
	cmpq	%rax, %r11
	jne	6f
	movabsq	$0x5555555555555555, %rax
	cmpq	%rax, %r12
	jne	6f
	movabsq	$0x6666666666666666, %rax
	cmpq	%rax, %r13
	jne	6f
	movabsq	$0x7777777777777777, %rax
	cmpq	%rax, %rbx
	jne	6f
	movabsq	$0x8888888888888888, %rax
	cmpq	%rax, %rbp
	jne	6f
	movl	$4, %eax
	ret
6:	movl	$0xbad, %eax
	ret
SYM_FUNC_END(m0_foreign_main)

/* stack on entry: [vec][err][rip][cs][rflags][rsp][ss] */
SYM_CODE_START_LOCAL(m0_exc_common)
	movq	%rsp, %r14
	andq	$-65536, %r14
	movq	0(%rsp), %rax
	movq	%rax, 0x30(%r14)
	movq	8(%rsp), %rax
	movq	%rax, 0x38(%r14)
	movq	16(%rsp), %rax
	movq	%rax, 0x40(%r14)
	movq	%cr2, %rax
	movq	%rax, 0x48(%r14)
	movq	0(%rsp), %rax
	orq	$0x100, %rax
	movq	%rax, 0x28(%r14)	/* status = 0x100 | vector: abort back to Linux */
	jmp	m0_leave
SYM_CODE_END(m0_exc_common)

/*
 * NMI, foreign IDT gate 2, on an IST stack (the foreign TSS's, or Linux's while the TSS is still Linux's).
 * ctl comes from the IDT base (the IDT is at region + 0x2000), valid under both CR3s and on both stacks.
 * IST frame: 0:rcx 8:rax 16:rip 24:cs 32:rflags 40:rsp 48:ss
 */
SYM_CODE_START(m0_nmi_entry)
	endbr64
	pushq	%rax
	subq	$16, %rsp
	sidt	(%rsp)
	movq	2(%rsp), %rax
	addq	$16, %rsp
	subq	$0x2000, %rax		/* rax = ctl */
	pushq	%rcx
	movq	%cr3, %rcx
	cmpq	0x10(%rax), %rcx
	jne	m0_nmi_partial
	incq	0x50(%rax)
	incq	0xc8(%rax)
	movq	%rsp, %rcx
	movq	40(%rcx), %rsp		/* the interrupted (foreign) stack: no red zone in kernel code */
	pushq	48(%rcx)
	pushq	40(%rcx)
	pushq	32(%rcx)
	pushq	24(%rcx)
	pushq	16(%rcx)		/* an iretq frame, then the registers */
	pushq	8(%rcx)			/* rax */
	pushq	0(%rcx)			/* rcx */
	pushq	%rdx
	pushq	%rbx
	pushq	%rbp
	pushq	%rsi
	pushq	%rdi
	pushq	%r8
	pushq	%r9
	pushq	%r10
	pushq	%r11
	pushq	%r12
	pushq	%r13
	pushq	%r14
	pushq	%r15
	movq	%rsp, %r15		/* r15 = context, r14 = ctl: Linux's handler preserves both */
	movq	%rax, %r14
	movq	0x08(%r14), %rax
	movq	%rax, %cr3
	lgdt	0xa0(%r14)
	movq	0x20(%r14), %rax
	andb	$0xfd, 0x45(%rax)
	movl	$0x40, %eax
	ltr	%ax
	lgdt	0x60(%r14)
	lidt	0x70(%r14)
	movq	0x00(%r14), %rax
	subq	$512, %rax		/* scratch Linux stack for m0_nmi_resume */
	movq	0xb0(%r14), %rsp	/* a hardware-style NMI frame on Linux's NMI stack */
	pushq	$0x18
	pushq	%rax
	pushq	$2
	pushq	$0x10
	leaq	m0_nmi_resume(%rip), %rax
	pushq	%rax
	cld
	jmpq	*0xb8(%r14)
SYM_CODE_END(m0_nmi_entry)

/* CR3 is Linux's: a switch window. IST frame: 0:rcx 8:rax 16:rip ... after pushing rdx: 0:rdx 8:rcx 16:rax 24:rip */
SYM_CODE_START_LOCAL(m0_nmi_partial)
	pushq	%rdx
	incq	0x50(%rax)
	incq	0xd0(%rax)
	movq	24(%rsp), %rdx
	leaq	m0_enter_restart(%rip), %rcx
	cmpq	%rcx, %rdx
	jb	1f
	leaq	m0_enter_after_cr3(%rip), %rcx
	cmpq	%rcx, %rdx
	jae	1f
	leaq	m0_enter_restart(%rip), %rdx
	movq	0x00(%rax), %rcx	/* enter's own stack, after its pushes */
	jmp	4f
1:	leaq	m0_leave(%rip), %rcx
	cmpq	%rcx, %rdx
	jb	2f
	leaq	m0_leave_end(%rip), %rcx
	cmpq	%rcx, %rdx
	jae	2f
	leaq	m0_leave(%rip), %rdx
	jmp	3f
2:	leaq	m0_nmi_resume(%rip), %rcx
	cmpq	%rcx, %rdx
	jb	5f
	leaq	m0_resume_after_cr3(%rip), %rcx
	cmpq	%rcx, %rdx
	jae	5f
	leaq	m0_nmi_resume(%rip), %rdx
3:	movq	0x00(%rax), %rcx
	subq	$512, %rcx
4:	lgdt	0xa0(%rax)
	movq	0x20(%rax), %rsi
	andb	$0xfd, 0x45(%rsi)
	movl	$0x40, %esi
	ltr	%si
	lgdt	0x60(%rax)
	lidt	0x70(%rax)
	movq	0xb0(%rax), %rsp
	pushq	$0x18
	pushq	%rcx			/* restart rsp */
	pushq	$2
	pushq	$0x10
	pushq	%rdx			/* restart rip */
	cld
	jmpq	*0xb8(%rax)
5:	incq	0xe0(%rax)		/* an NMI at an address no window covers: stop here, loudly */
	ud2
SYM_CODE_END(m0_nmi_partial)

/*
 * Linux's NMI handler returned here (Linux world, IDT Linux, NMIs unmasked), r14 = ctl, r15 = saved context.
 * Switch back and pop the context. Restartable up to m0_resume_after_cr3: r14 and r15 are all it needs.
 */
SYM_CODE_START(m0_nmi_resume)
	/*
	 * rsp = the context from the first instruction on, not a fixed foreign stack: an NMI in this window saves its own
	 * context below rsp, so it can never overwrite the one still waiting to be popped. Nothing here uses the stack, and
	 * an NMI uses an IST stack, so rsp may point into memory that CR3 does not map yet.
	 */
	movq	%r15, %rsp
	lidt	0x90(%r14)
	leaq	0x1000(%r14), %rax
	andb	$0xfd, 0x45(%rax)
	lgdt	0x80(%r14)
	movl	$0x40, %eax
	ltr	%ax
	movq	0x10(%r14), %rax
	movq	%rax, %cr3
	.globl	m0_resume_after_cr3
m0_resume_after_cr3:
	popq	%r15
	popq	%r14
	popq	%r13
	popq	%r12
	popq	%r11
	popq	%r10
	popq	%r9
	popq	%r8
	popq	%rdi
	popq	%rsi
	popq	%rbp
	popq	%rbx
	popq	%rdx
	popq	%rcx
	popq	%rax
	iretq
SYM_CODE_END(m0_nmi_resume)

	.balign	16
SYM_CODE_START(m0_stubs)
	.set	vec, 0
	.rept	256
	.balign	16
	endbr64
	.if (vec == 8) || ((vec >= 10) && (vec <= 14)) || (vec == 17) || (vec == 21) || (vec == 29) || (vec == 30)
	.else
	pushq	$0
	.endif
	pushq	$vec
	jmp	m0_exc_common
	.set	vec, vec + 1
	.endr
SYM_CODE_END(m0_stubs)
