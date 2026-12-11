/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 BL31 EL3 exception vectors.
 *
 * The stock TF-A vector table routes an unhandled EL3 sync exception to
 * inject_undef64() and re-erets silently, so an EL3 fault is invisible on
 * the console.  These vectors instead print ESR_EL3/ELR_EL3/FAR_EL3 through
 * the crash console and then hang, making any EL3 fault visible on the UART.
 * Installed by zx279133_bl31_setup.c just before the MMU enable (it is also
 * the platform's only explicit VBAR_EL3 setup point).
 *
 * History: added as bring-up diagnostics for an MMU-enable hang that is now
 * root-caused and fixed (an overlapping W^X map left the code pages XN — see
 * platform_def.h).  They are kept as a permanent fault alarm, not as
 * diagnostics to remove.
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
 * Print the EL3 exception state (x0=ESR, x1=ELR, x2=FAR) via the crash
 * console, then hang.  The crash path stays reachable with the MMU on: the
 * UART, these vectors and the page tables are all mapped, and the vectors
 * live in the read-only executable BL31 window.
 */
func zx279133_exc_print
	mov_imm	x0, ZX279133_UART0_BASE
	mov_imm	w1, ZX279133_UART0_CLKIN_HZ
	mov_imm	w2, ZX279133_CONSOLE_BAUDRATE
	bl	console_zx279133_core_init
	mov_imm	x8, ZX279133_UART0_BASE

	/* print x0 (ESR) as 16 hex digits */
	mov_imm	x6, 16
	bl	zx279133_exc_hex
	/* newline */
	mov_imm	w0, '\n'
	mov	x1, x8
	bl	console_zx279133_core_putc
	/* print x1 (ELR) */
	mov	x0, x1
	mov_imm	x6, 16
	bl	zx279133_exc_hex
	mov_imm	w0, '\n'
	mov	x1, x8
	bl	console_zx279133_core_putc
	/* print x2 (FAR) */
	mov	x0, x2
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
 * x6 = number of hex digits to print (x0 = value).  Clobbers x0-x7.
 */
func zx279133_exc_hex
	mov_imm	x7, ZX279133_UART0_BASE
1:	subs	x6, x6, #1
	b.mi	3f
	mov	x2, x6, lsl #2
	lsr	x2, x0, x2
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
 * Exception vectors: every sync/IRQ/FIQ/SError entry from AArch64 and
 * AArch32 lands in zx279133_exc_print with the syndrome registers.
 * Each entry reads ESR_EL3/ELR_EL3/FAR_EL3 into x0/x1/x2, then calls
 * the print routine.
 */
	.macro exc_entry
	.align	7
	mrs	x0, esr_el3
	mrs	x1, elr_el3
	mrs	x2, far_el3
	b	zx279133_exc_print
	.endm

func zx279133_exc_vectors
	/* Current EL with SP0 */
	exc_entry
	exc_entry
	exc_entry
	exc_entry
	/* Current EL with SPx */
	exc_entry
	exc_entry
	exc_entry
	exc_entry
	/* Lower/Upper EL AArch64 */
	exc_entry
	exc_entry
	exc_entry
	exc_entry
	/* Lower EL AArch32 (unused, keep sane) */
	exc_entry
	exc_entry
	exc_entry
	exc_entry
endfunc zx279133_exc_vectors