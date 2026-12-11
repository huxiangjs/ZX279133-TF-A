/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 UART console (TF-A BL31).
 *
 * The on-chip UART0 is a PL011 *variant* with a non-standard register map
 * (DR at 0x04, FR at 0x14, LCRH at 0x30, CR at 0x34 -- the standard PL011
 * has them at 0x00/0x18/0x2C/0x30).  The flag/control/line-control bit
 * definitions and the baud-rate divisor formula are identical to ARM PL011,
 * but the generic console_pl011 driver addresses the wrong registers, so a
 * dedicated console is required here -- exactly as U-Boot carries a dedicated
 * drivers/serial/serial_zx279133.c for the same reason.
 *
 * Structure mirrors drivers/arm/pl011/aarch64/pl011_console.S: "core"
 * functions take the base address in a register and use no writable memory,
 * so they are safe in crash context (used by plat_crash_console_* in
 * zx279133_helpers.S); the register/console_t wrappers are generated through
 * finish_console_register.
 */
#include <arch.h>
#include <asm_macros.S>
#include <console_macros.S>

/* ZTE PL011-variant register offsets (non-standard). */
#define ZX_UART_DR		0x004
#define ZX_UART_FR		0x014
#define ZX_UART_IBRD		0x024
#define ZX_UART_FBRD		0x028
#define ZX_UART_LCRH		0x030
#define ZX_UART_CR		0x034

/* Flag register bits (same positions as standard PL011). */
#define ZX_UARTFR_TXFF_BIT	5	/* Transmit FIFO full */
#define ZX_UARTFR_BUSY_BIT	3	/* UART busy */

/* Control register bits. */
#define ZX_UARTCR_UARTEN	(1 << 0)
#define ZX_UARTCR_TXE		(1 << 8)
#define ZX_UARTCR_RXE		(1 << 9)

/* Line control: FIFOs enabled, 8 data bits, no parity, one stop bit. */
#define ZX_UART_LCRH_FEN	(1 << 4)
#define ZX_UART_LCRH_WLEN_8	(3 << 5)
#define ZX_UART_LINE_CONTROL	(ZX_UART_LCRH_FEN | ZX_UART_LCRH_WLEN_8)

	.globl	console_zx279133_core_init
	.globl	console_zx279133_core_putc
	.globl	console_zx279133_core_flush
	.globl	console_zx279133_register
	.globl	console_zx279133_putc
	.globl	console_zx279133_flush

/*
 * int console_zx279133_core_init(uintptr_t base_addr,
 *				 unsigned int uart_clk,
 *				 unsigned int baud_rate)
 * In:  x0 - base, w1 - uart clock (Hz), w2 - baud rate
 * Out: 1 on success, 0 on error.  Clobbers x1, x2, x3, x4.
 */
func console_zx279133_core_init
	cbz	x0, zx_init_fail
	cbz	w1, zx_init_fail
	cbz	w2, zx_init_fail
	/* Disable the UART before reprogramming it (clear UARTEN only). */
	ldr	w3, [x0, #ZX_UART_CR]
	mov	w4, #ZX_UARTCR_UARTEN
	bic	w3, w3, w4
	str	w3, [x0, #ZX_UART_CR]
	/* Divisor = (uart_clk * 4) / baud_rate */
	lsl	w1, w1, #2
	udiv	w2, w1, w2
	/* IBRD = divisor >> 6 */
	lsr	w1, w2, #6
	str	w1, [x0, #ZX_UART_IBRD]
	/* FBRD = divisor & 0x3f */
	and	w1, w2, #0x3f
	str	w1, [x0, #ZX_UART_FBRD]
	mov	w1, #ZX_UART_LINE_CONTROL
	str	w1, [x0, #ZX_UART_LCRH]
	/* Enable TX, RX and the UART overall. */
	mov	w1, #(ZX_UARTCR_RXE | ZX_UARTCR_TXE | ZX_UARTCR_UARTEN)
	str	w1, [x0, #ZX_UART_CR]
	mov	w0, #1
	ret
zx_init_fail:
	mov	w0, wzr
	ret
endfunc console_zx279133_core_init

/*
 * int console_zx279133_core_putc(int c, uintptr_t base_addr)
 * In:  w0 - character, x1 - base.  Out: the character (or -1 on error).
 * Clobbers x2.  Prepends '\r' to '\n'.
 */
func console_zx279133_core_putc
	cmp	w0, #0xA
	b.ne	2f
1:	ldr	w2, [x1, #ZX_UART_FR]
	tbnz	w2, #ZX_UARTFR_TXFF_BIT, 1b
	mov	w2, #0xD
	str	w2, [x1, #ZX_UART_DR]
2:	ldr	w2, [x1, #ZX_UART_FR]
	tbnz	w2, #ZX_UARTFR_TXFF_BIT, 2b
	str	w0, [x1, #ZX_UART_DR]
	ret
endfunc console_zx279133_core_putc

/*
 * void console_zx279133_core_flush(uintptr_t base_addr)
 * In:  x0 - base.  Blocks until the transmit FIFO has drained.
 * Clobbers x1.
 */
func console_zx279133_core_flush
1:	ldr	w1, [x0, #ZX_UART_FR]
	tbnz	w1, #ZX_UARTFR_BUSY_BIT, 1b
	ret
endfunc console_zx279133_core_flush

/*
 * int console_zx279133_register(uintptr_t baseaddr, uint32_t clock,
 *				uint32_t baud, console_t *console)
 * In:  x0 - base, w1 - clock, w2 - baud, x3 - persistent console_t storage.
 * Out: 1 on success, 0 on error.  Clobbers x0, x1, x2, x6, x7, x30.
 */
func console_zx279133_register
	mov	x7, x30
	mov	x6, x3
	cbz	x6, zx_reg_fail
	str	x0, [x6, #CONSOLE_T_BASE]

	bl	console_zx279133_core_init
	cbz	x0, zx_reg_fail

	mov	x0, x6
	mov	x30, x7
	finish_console_register zx279133 putc=1, getc=0, flush=1
zx_reg_fail:
	ret	x7
endfunc console_zx279133_register

/* int console_zx279133_putc(int c, console_t *console); clobbers x1, x2. */
func console_zx279133_putc
	ldr	x1, [x1, #CONSOLE_T_BASE]
	b	console_zx279133_core_putc
endfunc console_zx279133_putc

/* void console_zx279133_flush(console_t *console); clobbers x0, x1. */
func console_zx279133_flush
	ldr	x0, [x0, #CONSOLE_T_BASE]
	b	console_zx279133_core_flush
endfunc console_zx279133_flush