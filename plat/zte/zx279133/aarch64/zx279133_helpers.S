/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 platform helpers: topology probes, the vendor EL3 timer
 * bring-up sequence, secondary-CPU parking, and the PL011 crash console
 * (hikey pattern).
 */

#include <asm_macros.S>
#include <arch.h>
#include <platform_def.h>

	.globl	platform_mem_init
	.globl	plat_is_my_cpu_primary
	.globl	plat_my_core_pos
	.globl	plat_secondary_cold_boot_setup
	.globl	zx279133_timer_init
	.globl	plat_crash_console_init
	.globl	plat_crash_console_putc
	.globl	plat_crash_console_flush

/*
 * void platform_mem_init(void)
 * DDR is already initialised and running by the ZTE boot0 first stage
 * before it jumps here — nothing to do.
 */
func platform_mem_init
	ret
endfunc platform_mem_init

/*
 * unsigned int plat_is_my_cpu_primary(void)
 * Primary = Aff0 == 0 (DTS cpu@0 reg = 0x0).
 */
func plat_is_my_cpu_primary
	mrs	x0, mpidr_el1
	and	x0, x0, #MPIDR_CPU_MASK
	cmp	x0, #PLATFORM_CORE_PRIMARY
	cset	w0, eq
	ret
endfunc plat_is_my_cpu_primary

/*
 * unsigned int plat_my_core_pos(void)
 * Single cluster: position = Aff0.
 */
func plat_my_core_pos
	mrs	x0, mpidr_el1
	and	x0, x0, #MPIDR_CPU_MASK
	ret
endfunc plat_my_core_pos

/*
 * void zx279133_timer_init(void)
 *
 * Vendor timer bring-up, board-verified sequence (vendor first stage +
 * U-Boot lowlevel_init): enable the counter block via 0x700000 bit 0
 * (EL3-only register; dmb sy on each side), then program CNTFRQ_EL0 =
 * 25 MHz (EL3-writable; the counter frequency the whole chain assumes).
 * CPUECTLR_EL1.SMPEN (s3_1_c15_c2_1 bit 6) is set as well — the vendor
 * entry and U-Boot's lowlevel_init both do it at EL3; with the BL31
 * chain U-Boot proper enters at EL2 (where the write would UNDEF), so
 * the EL3 stage must do it.
 */
func zx279133_timer_init
	dsb	sy
	ldr	x1, =ZX279133_TIMER_EN_REG
	ldr	w0, [x1]
	orr	w0, w0, #1
	str	w0, [x1]
	dsb	sy
	ldr	x0, =ZX279133_SYS_CNTFRQ
	msr	cntfrq_el0, x0
	mrs	x1, s3_1_c15_c2_1
	orr	x1, x1, #0x40
	msr	s3_1_c15_c2_1, x1
	isb
	ret
endfunc zx279133_timer_init

/*
 * void plat_secondary_cold_boot_setup(void)
 *
 * Phase 1: CPU1 is never released (PSCI CPU_ON stubbed). Should a
 * secondary somehow land here, park it safely instead of running wild.
 */
func plat_secondary_cold_boot_setup
1:	wfe
	b	1b
endfunc plat_secondary_cold_boot_setup

/*
 * Crash console: the same PL011 as the runtime console (hikey pattern).
 */

/* int plat_crash_console_init(void); clobbers x0, x1, x2 */
func plat_crash_console_init
	mov_imm	x0, ZX279133_UART0_BASE
	mov_imm	x1, ZX279133_UART0_CLKIN_HZ
	mov_imm	x2, ZX279133_CONSOLE_BAUDRATE
	b	console_zx279133_core_init
endfunc plat_crash_console_init

/* int plat_crash_console_putc(int c); clobbers x1, x2 */
func plat_crash_console_putc
	mov_imm	x1, ZX279133_UART0_BASE
	b	console_zx279133_core_putc
endfunc plat_crash_console_putc

/* void plat_crash_console_flush(void); clobbers x0, x1 */
func plat_crash_console_flush
	mov_imm	x0, ZX279133_UART0_BASE
	b	console_zx279133_core_flush
endfunc plat_crash_console_flush