/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 UART console (TF-A BL31) -- see zx279133_console.S.
 */
#ifndef ZX279133_CONSOLE_H
#define ZX279133_CONSOLE_H

#include <drivers/console.h>

/*
 * int console_zx279133_register(uintptr_t baseaddr, uint32_t clock,
 *				uint32_t baud, console_t *console);
 *
 * Initialize and register the ZTE PL011-variant UART0 as a TF-A console.
 * Drop-in replacement for console_pl011_register() with the correct
 * (non-standard) register offsets.  |console| must be persistent storage.
 * Returns 1 on success, 0 on error.
 */
int console_zx279133_register(uintptr_t baseaddr, uint32_t clock,
			      uint32_t baud, console_t *console);

/* "core" helpers (base in a register, no writable memory) used by the
 * crash-console hooks in zx279133_helpers.S. */
int console_zx279133_core_init(uintptr_t base_addr, unsigned int uart_clk,
			       unsigned int baud_rate);
int console_zx279133_core_putc(int c, uintptr_t base_addr);
void console_zx279133_core_flush(uintptr_t base_addr);

#endif /* ZX279133_CONSOLE_H */