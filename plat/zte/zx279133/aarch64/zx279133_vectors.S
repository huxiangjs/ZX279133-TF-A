/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 BL31 EL3 exception vectors.
 *
 * Routing model
 * -------------
 * The eight "Current EL" entries (offsets 0x000-0x380) are exceptions taken
 * by EL3 itself.  The stock TF-A vector table routes an unhandled EL3 sync
 * exception to inject_undef64() and re-erets silently, so an EL3 fault is
 * invisible on the console.  These entries instead print ESR_EL3/ELR_EL3/
 * FAR_EL3 through the crash console and then hang, making any EL3 fault
 * visible on the UART.  They are kept as a permanent fault alarm.
 *
 * The eight "Lower EL" entries (offsets 0x400-0x780) are exceptions taken
 * from the normal world (SMC/PSCI calls, and IRQ/FIQ/SError routed to EL3).
 * They MUST be dispatched by the TF-A runtime-exception handlers in
 * bl31/aarch64/runtime_exceptions.S, not trapped by the fault alarm: the
 * kernel's very first PSCI SMC (PSCI_VERSION) arrives through offset 0x400,
 * and hanging there wedges the board before SMP init ever runs.  The TF-A
 * handlers are self-contained (they do not rely on their position in a
 * vector table), so a plain branch from this table reaches them.
 *
 * Installed by zx279133_bl31_setup.c just before the MMU enable (it is also
 * the platform's only explicit VBAR_EL3 setup point).
 *
 * History: the fault-alarm entries were added as bring-up diagnostics for an
 * MMU-enable hang that is now root-caused and fixed (an overlapping W^X map
 * left the code pages XN — see platform_def.h).  Routing the Lower EL
 * entries to TF-A was added when the psci node was restored: with every
 * entry trapped by the alarm, the kernel's PSCI SMC hung the board at
 * "psci: probing for conduit method".
 */

#include <asm_macros.S>
#include <arch.h>
#include <platform_def.h>

/* console driver (plat/zte/zx279133/aarch64/zx279133_console.S) */
	.globl	console_zx279133_core_init
	.globl	console_zx279133_core_putc
	.globl	console_zx279133_core_flush

	.globl	zx279133_exc_vectors
	.globl	zx279133_exc_print
	.globl	zx279133_exc_hex

/*
 * void zx279133_exc_print(void)
 * Print the EL3 exception state (ESR_EL3, ELR_EL3, FAR_EL3) via the crash
 * console, then hang.  The crash path stays reachable with the MMU on: the
 * UART, these vectors and the page tables are all mapped, and the vectors
 * live in the read-only executable BL31 window.
 *
 * console_zx279133_core_init clobbers x0-x4 with its arguments and returns
 * a status in x0, so the syndrome registers are re-read after it; the UART
 * re-init does not modify ESR_EL3/ELR_EL3/FAR_EL3.
 */
func zx279133_exc_print
	mov_imm	x0, ZX279133_UART0_BASE
	mov_imm	w1, ZX279133_UART0_CLKIN_HZ
	mov_imm	w2, ZX279133_CONSOLE_BAUDRATE
	bl	console_zx279133_core_init
	mov_imm	x8, ZX279133_UART0_BASE

	/* ESR as 16 hex digits */
	mrs	x0, esr_el3
	mov_imm	x6, 16
	bl	zx279133_exc_hex
	mov_imm	w0, '\n'
	mov	x1, x8
	bl	console_zx279133_core_putc
	/* ELR */
	mrs	x0, elr_el3
	mov_imm	x6, 16
	bl	zx279133_exc_hex
	mov_imm	w0, '\n'
	mov	x1, x8
	bl	console_zx279133_core_putc
	/* FAR */
	mrs	x0, far_el3
	mov_imm	x6, 16
	bl	zx279133_exc_hex
	mov_imm	w0, '\n'
	mov	x1, x8
	bl	console_zx279133_core_putc
	mov	x0, x8
	bl	console_zx279133_core_flush

	/* hang */
6:	wfe
	b	6b
endfunc zx279133_exc_print

/*
 * x6 = number of hex digits to print (x0 = value).  Clobbers x0-x3, x6, x7.
 * The value is stashed in x3 because console_zx279133_core_putc takes its
 * character argument in w0; without the stash the first digit would overwrite
 * the value and every following digit would be derived from the character.
 */
func zx279133_exc_hex
	mov_imm	x7, ZX279133_UART0_BASE
	mov	x3, x0
1:	subs	x6, x6, #1
	b.mi	3f
	mov	x2, x6, lsl #2
	lsr	x2, x3, x2
	and	x2, x2, #0xf
	cmp	x2, #10
	b.ge	2f
	add	x2, x2, #0x30		/* '0'-'9' */
	b	4f
2:	add	x2, x2, #0x57		/* 'a'-'f' */
4:	mov	w0, w2
	mov	x1, x7
	bl	console_zx279133_core_putc
	b	1b
3:	ret
endfunc zx279133_exc_hex

/*
 * Current EL (EL3-internal) fault alarm: branch to the print+hang routine.
 * zx279133_exc_print re-reads ESR_EL3/ELR_EL3/FAR_EL3 itself, so no register
 * setup is needed here.  Each entry is 128-byte aligned per the ARMv8
 * exception-vector layout.
 */
	.macro exc_entry
	.align	7
	b	zx279133_exc_print
	.endm

/*
 * Lower EL entry: branch to the TF-A runtime-exception handler (defined in
 * bl31/aarch64/runtime_exceptions.S, e.g. sync_exception_aarch64 which
 * dispatches SMC/PSCI calls).  128-byte aligned like exc_entry.
 */
	.macro tf_entry	handler
	.align	7
	b	\handler
.endm

	/*
	 * VBAR_EL3 must be 2 KiB aligned: the PE derives the vector fetch
	 * address from VBAR[63:11] only, so a merely 128-byte-aligned table base
	 * makes the hardware dispatch every exception to the wrong slot.
	 * (Board-observed: with the table at 0x...300, the kernel's PSCI SMC —
	 * vector offset 0x400 — was fetched from 0x...000+0x400, landing on a
	 * Current-EL alarm entry instead of sync_exception_aarch64.)  The 2 KiB
	 * alignment pads BL31 to ~32 KiB; keep it within the SPL's BL31 load
	 * window (SPL_BL31_SIZE = 0xa000 in arch/arm/mach-zx279133/spl.c) — the
	 * two must be changed together or the SPL truncates BL31's .data.
	 */
	.align	11, 0
func zx279133_exc_vectors
	/* Current EL with SP0: EL3-internal -> fault alarm */
	exc_entry
	exc_entry
	exc_entry
	exc_entry
	/* Current EL with SPx: EL3-internal -> fault alarm */
	exc_entry
	exc_entry
	exc_entry
	exc_entry
	/* Lower EL using AArch64: SMC/IRQ/FIQ/SError -> TF-A handlers */
	tf_entry	sync_exception_aarch64
	tf_entry	irq_aarch64
	tf_entry	fiq_aarch64
	tf_entry	serror_aarch64
	/* Lower EL using AArch32: -> TF-A handlers */
	tf_entry	sync_exception_aarch32
	tf_entry	irq_aarch32
	tf_entry	fiq_aarch32
	tf_entry	serror_aarch32
endfunc zx279133_exc_vectors

/*
 * ===== PSCI CPU_ON: secondary release trampoline =====
 *
 * The bootrom (mask ROM, memory-mapped at PA 0x0) runs on BOTH cores at
 * cold boot.  Its secondary path (MPIDR Aff0 != 0) skips the CPU0-only
 * init, clears the release slot [0x21fff0] and parks in a WFE loop:
 *
 *     wfe
 *     ldr  x1, =0x21fff0
 *     ldr  x0, [x1]
 *     cbz  x0, <wfe>            (slot empty -> park again)
 *     br   x0                   (slot set -> jump to the target)
 *
 * (Decoded from the bootrom itself + board-verified release — see
 * RE_findings.md §19.8.)  BL31's pwr_domain_on writes this trampoline's
 * address into the slot and executes SEV; the parked core wakes, re-reads
 * the slot and branches here.  Arrival state: EL3, MMU off, caches off,
 * SP undefined, VBAR_EL3 = the bootrom's degenerate vector sled.
 *
 * The trampoline does the minimum needed for the stock TF-A warm boot path
 * (bl31_warm_entrypoint) to take over:
 *
 *  1. Stamp its MPIDR into its own boot-mailbox slot (SRAM, device memory —
 *     coherent across both cores' caches without maintenance).  The primary
 *     polls this to confirm the release.  It MUST happen here, before CPU1
 *     enters any TF-A code: the primary holds the target CPU's PSCI lock
 *     across pwr_domain_on, and the released CPU only takes that lock later
 *     (psci_warmboot_entrypoint) — a stamp written after that point could
 *     never be observed without deadlocking the release.
 *  2. Point SP at a dedicated warm boot stack.  The BL31 window is flat
 *     (VA == PA), so the .bss stack below is reachable with the MMU off;
 *     the warm entry path runs C code on it until
 *     psci_do_pwrup_cache_maintenance() takes over cache/stack handling.
 *  3. Tail-call bl31_warm_entrypoint, which re-initialises SCTLR/SCR/
 *     VBAR/tpidr_el3 and re-enables the MMU through bl31_plat_enable_mmu.
 */
	.globl	zx_cpu1_release_trampoline
func zx_cpu1_release_trampoline
	/*
	 * 0. Mask all interrupts.  Until bl31_warm_entrypoint rewrites
	 *    VBAR_EL3, the core still points at the bootrom's degenerate
	 *    vector sled; a taken exception in that window would execute
	 *    garbage.  (No CPU1 interrupt source is live yet anyway — its
	 *    timers and redistributor are still uninitialised — but the
	 *    mask makes the window structurally safe.  TF-A's standard
	 *    setup_el3_execution_context re-enables SError (DAIF.A) once
	 *    the real vectors and per-cpu state are in place.)
	 */
	msr	daifset, #0xf

	/* 1. arrival stamp: full MPIDR -> mailbox[Aff0] */
	mrs	x3, mpidr_el1
	mov_imm	x2, ZX279133_MAILBOX_BASE
	and	x4, x3, #0xff			/* Aff0 = cpu index */
	add	x2, x2, x4, lsl #3
	str	x3, [x2]
	dsb	sy

	/*
	 * 1b. Per-CPU EL3 timer/coherency bring-up.  CPU0 runs this once on
	 * the cold-boot path (zx279133_timer_init from bl31_early_platform_setup2);
	 * the warm path never revisits it, so the released core would come up
	 * with CPUECTLR_EL1.SMPEN clear (its L1 not participating in cluster
	 * coherency — board-symptom: SMP spinlocks/scheduler pathologically
	 * slow, then wedged) and CNTFRQ_EL0 unprogrammed.  Both are EL3-only
	 * writes, so they must happen here, before the warm path drops to the
	 * kernel.  The 0x700000 timer-block enable is SoC-global and already
	 * set by CPU0; only the per-CPU registers are redone.
	 */
	mov_imm	x0, ZX279133_SYS_CNTFRQ
	msr	cntfrq_el0, x0
	mrs	x1, s3_1_c15_c2_1		/* CPUECTLR_EL1 */
	orr	x1, x1, #0x40			/* SMPEN */
	msr	s3_1_c15_c2_1, x1
	isb

	/* 2. dedicated warm boot stack (BL31 .bss — VA == PA) */
	adr_l	x0, zx_cpu1_warmboot_stack_top
	mov	sp, x0
	isb

	/* 3. stock TF-A warm boot path */
	b	bl31_warm_entrypoint
endfunc zx_cpu1_release_trampoline

/*
 * zx_park_for_re_release — PSCI CPU_OFF parking loop, called from
 * zx_pwr_domain_pwr_down ON THE CORE BEING OFFLINED (CPU_OFF offlines the
 * calling core; the kernel makes the target execute the SMC on itself).
 *
 * This is a soft offline: the core is not power-downed (the vendor PCU
 * sequence is decoded — RE §19.2 — but board testing showed it resets the
 * SoC across a hotplug OFF->ON, so it is deliberately not used).  Instead
 * the core parks here, re-releasable, until PSCI CPU_ON re-arms the
 * bootrom release slot.
 *
 * First drop the MMU and the instruction cache (the data cache was already
 * disabled by psci_do_pwrdown_cache_maintenance before pwr_domain_off).
 * That makes the parked context equivalent to the cold-boot bootrom context
 * (EL3, MMU off, caches off), so when the slot is re-armed the release
 * trampoline -> bl31_warm_entrypoint (which re-enables the MMU itself) sees
 * exactly the state it expects.  The BL31 window is flat (VA == PA), so
 * code and the warm-boot stack stay fetchable with the MMU off.
 *
 * The park loop mirrors the bootrom's own secondary loop: WFE, load the
 * slot, branch if non-zero.  CPU_ON re-arms the SAME slot
 * (ZX279133_CPU1_RELEASE_SLOT) and pulses SEV, so one release mechanism
 * serves both a cold-boot parked core (bootrom loop) and this loop.  It is
 * also why pwr_domain_off clears the slot before parking: a stale
 * trampoline address left in the slot would otherwise re-trigger the branch
 * immediately.
 *
 * Does not return.
 */
	.globl	zx_park_for_re_release
func zx_park_for_re_release
	/* Drop MMU + instruction cache (data cache is already off). */
	mrs	x0, sctlr_el3
	mov_imm	x3, SCTLR_M_BIT | SCTLR_I_BIT | SCTLR_C_BIT
	bic	x0, x0, x3
	msr	sctlr_el3, x0
	isb

	/* Park: WFE until the release slot is armed, then branch to it. */
	mov_imm	x1, ZX279133_CPU1_RELEASE_SLOT
1:	wfe
	ldr	x2, [x1]
	cbz	x2, 1b
	dsb	sy
	isb
	br	x2
endfunc zx_park_for_re_release

/*
 * Warm boot stack for the released secondary (see the trampoline above).
 * Sized like the cold-boot image stack (PLATFORM_STACK_SIZE); .bss so it
 * costs nothing in the image and lands in the BL31 RW window.
 */
	.bss
	.balign	64
zx_cpu1_warmboot_stack:
	.skip	PLATFORM_STACK_SIZE
zx_cpu1_warmboot_stack_top: