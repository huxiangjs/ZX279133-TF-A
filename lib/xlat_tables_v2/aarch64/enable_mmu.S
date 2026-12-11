/*
 * Copyright (c) 2018, Arm Limited and Contributors. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <asm_macros.S>
#include <assert_macros.S>
#include <lib/xlat_tables/xlat_tables_v2.h>

	.global	enable_mmu_direct_el1
	.global	enable_mmu_direct_el2
	.global	enable_mmu_direct_el3

	/* DIAGNOSTIC (Phase 1): trace markers inside enable_mmu_direct_el3 */
	.globl	zx_uart_marker

	/* Macros to read and write to system register for a given EL. */
	.macro _msr reg_name, el, gp_reg
	msr	\reg_name\()_el\()\el, \gp_reg
	.endm

	.macro _mrs gp_reg, reg_name, el
	mrs	\gp_reg, \reg_name\()_el\()\el
	.endm

	.macro tlbi_invalidate_all el
	.if \el == 1
		TLB_INVALIDATE(vmalle1)
	.elseif \el == 2
		TLB_INVALIDATE(alle2)
	.elseif \el == 3
		TLB_INVALIDATE(alle3)
	.else
		.error "EL must be 1, 2 or 3"
	.endif
	.endm

	/*
	 * DIAGNOSTIC (Phase 1): the raw-UART trace markers below call the C
	 * helper zx_uart_marker(), which per AAPCS clobbers every caller-saved
	 * register (x0-x18).  The mmu_cfg_params pointer lives in x0, so it MUST
	 * be re-materialised after every marker call, otherwise the next
	 * "ldr xN, [x0, #...]" reads from the marker's char value (0x62..0x74)
	 * as an address -> external abort / bus hang.  This reload is 2
	 * position-independent instructions, has no stack and no callee-saved
	 * register dependency, so it is safe in all three EL variants.
	 */
	.macro zx_mmu_cfg_reload
	adrp	x0, mmu_cfg_params
	add	x0, x0, :lo12:mmu_cfg_params
	.endm

	/* void enable_mmu_direct_el<x>(unsigned int flags) */
	.macro define_mmu_enable_func el
	func enable_mmu_direct_\()el\el
#if ENABLE_ASSERTIONS
		_mrs	x1, sctlr, \el
		tst	x1, #SCTLR_M_BIT
		ASM_ASSERT(eq)
#endif
		/* Invalidate all TLB entries */
		tlbi_invalidate_all \el

		mov	x7, x0
		adrp	x0, mmu_cfg_params
		add	x0, x0, :lo12:mmu_cfg_params

		/* MAIR */
		ldr	x1, [x0, #(MMU_CFG_MAIR << 3)]
		_msr	mair, \el, x1
		dsb	sy
#if ZX279133_MMU_TRACE
		mov_imm	x0, 0x6d			/* 'm' */
		bl	zx_uart_marker
		zx_mmu_cfg_reload
#endif

		/* TCR */
		ldr	x2, [x0, #(MMU_CFG_TCR << 3)]
#if ZX279133_MMU_TRACE
		mov_imm	x0, 0x74			/* 't' (before the write) */
		bl	zx_uart_marker
		zx_mmu_cfg_reload
#endif
		_msr	tcr, \el, x2
		dsb	sy
#if ZX279133_MMU_TRACE
		mov_imm	x0, 0x74			/* 't' (after the write) */
		bl	zx_uart_marker
		zx_mmu_cfg_reload
#endif

		/* TTBR */
		ldr	x3, [x0, #(MMU_CFG_TTBR0 << 3)]
		_msr	ttbr0, \el, x3
		dsb	sy
#if ZX279133_MMU_TRACE
		mov_imm	x0, 0x62			/* 'b' */
		bl	zx_uart_marker
		zx_mmu_cfg_reload
#endif

		/*
		 * Ensure all translation table writes have drained into memory, the TLB
		 * invalidation is complete, and translation register writes are
		 * committed before enabling the MMU
		 */
		dsb	ish
		isb
#if ZX279133_MMU_TRACE
		mov_imm	x0, 0x64			/* 'd' */
		bl	zx_uart_marker
		zx_mmu_cfg_reload
#endif

		/* Set and clear required fields of SCTLR */
		_mrs	x4, sctlr, \el
		mov_imm	x5, SCTLR_WXN_BIT | SCTLR_C_BIT | SCTLR_M_BIT
		orr	x4, x4, x5

		/* Additionally, amend SCTLR fields based on flags */
		bic	x5, x4, #SCTLR_C_BIT
		tst	x7, #DISABLE_DCACHE
		csel	x4, x5, x4, ne

		_msr	sctlr, \el, x4
		isb
#if ZX279133_MMU_TRACE
		mov_imm	x0, 0x73			/* 's' */
		bl	zx_uart_marker
		zx_mmu_cfg_reload
#endif

		ret
	endfunc enable_mmu_direct_\()el\el
	.endm

	/*
	 * Define MMU-enabling functions for EL1, EL2 and EL3:
	 *
	 *  enable_mmu_direct_el1
	 *  enable_mmu_direct_el2
	 *  enable_mmu_direct_el3
	 */
	define_mmu_enable_func 1
	define_mmu_enable_func 2
	define_mmu_enable_func 3
