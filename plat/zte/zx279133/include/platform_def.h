/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 minimal BL31 platform definitions.
 *
 * Memory map facts (cross-verified: vendor U-Boot DTB, SR1010 kernel DTS,
 * board probes — see 001_zx279133_uboot/RE_findings.md):
 *   DDR:        512 MiB @ 0x80000000 - 0xA0000000
 *   GICv3:     GICD @ 0x500000 (64 KiB), GICR @ 0x540000 (512 KiB region)
 *   UART0:     PL011-compatible @ 0x10d0d000, 25 MHz input clock
 *   Timer:     ARMv8 generic timer, CNTFRQ = 25 MHz; vendor counter-block
 *              enable register @ 0x700000 (bit 0, EL3-only write)
 *   Reboot:    control register @ 0x10e10204 (bit 0 = reset, board-verified)
 */

#ifndef PLATFORM_DEF_H
#define PLATFORM_DEF_H

#include <arch.h>
#include <plat/common/common_def.h>

/*
 * BL31 lives in the top 1 MiB of DDR (0x9ff00000 - 0xa0000000).
 * U-Boot hides that window via CONFIG_SYS_MEM_TOP_HIDE=0x100000, so nothing
 * else in the chain touches it. BL31 stays resident forever (PSCI vectors,
 * stacks, and its page tables live inside this window).
 */
#define BL31_BASE				ULL(0x9ff00000)
#define BL31_LIMIT				ULL(0xa0000000)
#define BL31_SIZE				(BL31_LIMIT - BL31_BASE)

#define PLATFORM_STACK_SIZE			UL(0x4000)

/* cpu topology: 1 cluster x 2 Cortex-A53 */
#define PLATFORM_SYSTEM_COUNT			U(1)
#define PLATFORM_CLUSTER_COUNT			U(1)
#define PLATFORM_CORE_PRIMARY			U(0)
#define PLATFORM_CORE_COUNT_PER_CLUSTER		U(2)
#define PLATFORM_CORE_COUNT			(PLATFORM_CLUSTER_COUNT *	\
						 PLATFORM_CORE_COUNT_PER_CLUSTER)

/* power domain (minimal: PSCI CPU_ON stubbed in Phase 1) */
#define PLAT_MAX_PWR_LVL			U(1)
#define PLAT_NUM_PWR_DOMAINS			U(3)
/*
 * Power state slots (TF-A mainstream convention): local state 1 = retention
 * (unused here — no suspend flow in Phase 1), 2 = off. Both must stay
 * distinct for psci.h's is_local_state_retn()/is_local_state_off().
 */
#define PLAT_MAX_RET_STATE			U(1)
#define PLAT_MAX_OFF_STATE			U(2)

/* Cortex-A53 cache writeback granule */
#define CACHE_WRITEBACK_GRANULE			U(64)

/*
 * Translation tables: 48-bit address spaces (base level 0, 512 GiB per L0
 * entry).  TF-A's xlat_tables_v2 only ever uses TTBR0 — with a smaller
 * address space (e.g. 39-bit → base level 1) the base table lands in TTBR0
 * which then only covers the LOW half of the address space, and BL31 (at
 * 0x9ff00000, the high half) faults on its first instruction fetch.  A
 * 48-bit space makes the base table a level-0 table whose single entry
 * covers the whole VA range, so TTBR0 reaches 0x9ff00000 correctly.
 * Worst-case table count for the Phase 1 map (L0 + one L1/L2 per 2 MiB
 * block touched) is 7 — give it 8.
 */
#define PLAT_PHY_ADDR_SPACE_SIZE		(ULL(1) << 48)
#define PLAT_VIRT_ADDR_SPACE_SIZE		(ULL(1) << 48)
#define MAX_XLAT_TABLES			U(8)
#define MAX_MMAP_REGIONS			U(16)

/*
 * ZX279133_BL31_MMU: 1 = call enable_mmu_el3() in bl31_plat_arch_setup;
 * 0 = run the EL3 monitor MMU-off.
 *
 * Phase 1 ships with this = 0 (MMU-off).  That chain is board-verified
 * working: boot0 -> SPL -> BL31(EL3) -> ERET(BL33 entry 0x89000000,
 * SPSR=0x3c9 = EL2h) -> U-Boot proper@EL2 -> ZX279133# prompt
 * (image u_boot_bl31_p6.bin / bl31_diag27.log).  U-Boot proper enables
 * its own MMU, so BL31 itself does not need one for Phase 1.
 *
 * Why MMU-on is still off (board-root-caused 2026-12-11): the code page
 * carries the descriptor XN bit (bit 54 == UPPER_ATTRS(XN) for the EL3
 * regime), so the first instruction fetch after SCTLR_EL3.M=1 takes a
 * permission fault, and the exception vectors live in the same XN window
 * so the fault handler cannot be fetched either -> recursive fault -> the
 * core wedges (silent bus hang: no exception printed, no reset).  WHY the
 * XN bit ends up on a read-only code page is the open mystery characterised
 * below; the first guess ("the BL31 window is mapped MT_RW, so xlat's W^X
 * policy makes code XN") is ruled out - the code region is mapped MT_RO
 * (attr=2), which per xlat_tables_core.c:203 cannot set XN.
 *
 * (Historical note: the bring-up raw-UART trace markers used to clobber x0
 * — which held the mmu_cfg_params pointer — causing the first observed
 * "reset loop".  Those markers and the x0-reload workaround have since
 * been removed from the tree as debug leftovers; kept here only as a
 * record of the investigation.)
 *
 * Verified CORRECT with the MMU on (so the fault is not here):
 *   - TCR = 0x80853510: PS=256TB (bits[18:16]=0x5), T0SZ=16 (48-bit VA),
 *     TG0=4KB — the (1<<48)-1 max_pa fix lands correctly, no off-by-one.
 *   - MAIR = 0x4400ff (Attr0 = 0xff normal WB RWA).
 *   - Full walk chain for the BL31 code page VALID end to end:
 *       L0[0]=..9ff13003 -> L1[2]=..9ff19003 -> L2[255]=..9ff1a003
 *       -> L3[260]=0x004000009ff047c3 (page, out=0x9ff04000, identity).
 *   - dcache OFF (SPL sets SCTLR.C=0) => tables live in DDR; the walker
 *     reads the same bytes the diagnostic dumped — no flush/coherency issue.
 *
 * OPEN MYSTERY (the follow-up) — now definitively characterised (2026-12-11,
 * runtime region-list dump, capture bl31_xn1.log): the code page is NOT
 * overlapped by anything.  The dump shows exactly 7 static regions —
 * 5 peripherals (attr=8, MT_DEVICE|MT_RW) + reg[5] (RO: va=0x9ff00000
 * size=0x7000 attr=2 == MT_MEMORY|MT_RO|MT_SECURE) + reg[6] (RW:
 * va=0x9ff07000 size=0xf9000 attr=0xa).  The walked code VA 0x9ff04530
 * lies SOLELY inside reg[5] (attr=2).  Per xlat_tables_core.c:203 the XN
 * descriptor bit is set only when `(attr & MT_RW) || (attr & MT_EXECUTE_NEVER)`;
 * for attr=2 both are zero, and xlat_arch_regime_get_xn_desc(EL3)
 * (= UPPER_ATTRS(XN) == bit 54) is reachable ONLY from that gated branch
 * (and the device-memory branch).  So TF-A's source CANNOT set bit 54 for
 * this page — yet the built L3 descriptor is 0x004000009ff047c3 (bit 54
 * set).  This rules out the overlap-merge hypothesis (no overlap exists).
 *
 * KEY CLUE: U-Boot proper enables its OWN MMU at EL2 and runs fine — so
 * the hardware page-walker executes code from normal-memory pages at EL2.
 * The XN-on-RO anomaly is therefore specific to the EL3 regime / TF-A's
 * EL3 xlat build path, NOT a hardware walker limitation.  Most likely a
 * TF-A v2.16 EL3 xlat_tables bug or a build/link-layout interaction.
 *
 * Follow-up options: (a) debug init_xlat_tables' descriptor construction
 * with JTAG / a TF-A source build; (b) compare against a known-good TF-A
 * platform's EL3 page descriptors; (c) try a different TF-A version.  The
 * bring-up diagnostic infrastructure (region/walk dumps, raw-UART markers,
 * trace flag) has been REMOVED from the tree as debug leftovers — it is
 * preserved in git history (commit 8b1f093) should a future attempt need
 * it.  The diagnostic exception vectors (zx279133_vectors.S) and the WDT-
 * stop remain in tree.  MMU-off is functionally sufficient — it serves
 * Phase 1 (proper@EL2 prompt) AND Phase 2 (PSCI/SMP: the kernel enables
 * its own MMU), so this mystery does not block the boot chain.
 */
#define ZX279133_BL31_MMU			U(0)

/* GICv3 */
#define GICD_BASE				ULL(0x500000)
#define GICD_SIZE				ULL(0x10000)
#define GICR_BASE				ULL(0x540000)
#define GICR_SIZE				ULL(0x80000)

/* Console: PL011 @ 0x10d0d000, 25 MHz ref clock, 115200 8N1 */
#define ZX279133_UART0_BASE			ULL(0x10d0d000)
#define ZX279133_UART0_CLKIN_HZ		UL(25000000)
#define ZX279133_CONSOLE_BAUDRATE		UL(115200)

/* Vendor counter-block enable register (EL3-only, bit 0) */
#define ZX279133_TIMER_EN_REG			ULL(0x700000)

/* Reboot control register (vendor reset_cpu, board-verified) */
#define ZX279133_REBOOT_REG			ULL(0x10e10204)
/*
 * Page-aligned base of the reboot control block for the BL31 MMU mapping.
 * xlat_tables_v2 rejects a non-page-aligned region base (mmap_add_region_check
 * -> -EINVAL), and the register itself sits at 0x...204.  Map the whole page
 * [0x10e10000, 0x10e11000); PSCI system_reset still accesses
 * ZX279133_REBOOT_REG directly (identity-mapped flat region).
 */
#define ZX279133_REBOOT_REG_BASE		ULL(0x10e10000)

/* System counter frequency (matches osc25m; vendor programs CNTFRQ=25 MHz) */
#define ZX279133_SYS_CNTFRQ			UL(25000000)

/*
 * GIC interrupt properties: SGIs 0-15 as secure Group 1S (qemu pattern,
 * SDEI-less variant). BL31 itself is interrupt-driven by nothing (delay
 * timer is counter-polled), the table just gives the distributor a sane
 * Group0/1S split for the non-secure world that follows.
 */
#define ZX279133_IRQ_SEC_SGI_0			U(0)
#define ZX279133_IRQ_SEC_SGI_1			U(1)
#define ZX279133_IRQ_SEC_SGI_2			U(2)
#define ZX279133_IRQ_SEC_SGI_3			U(3)
#define ZX279133_IRQ_SEC_SGI_4			U(4)
#define ZX279133_IRQ_SEC_SGI_5			U(5)
#define ZX279133_IRQ_SEC_SGI_6			U(6)
#define ZX279133_IRQ_SEC_SGI_7			U(7)
#define ZX279133_IRQ_SEC_SGI_8			U(8)
#define ZX279133_IRQ_SEC_SGI_9			U(9)
#define ZX279133_IRQ_SEC_SGI_10			U(10)
#define ZX279133_IRQ_SEC_SGI_11			U(11)
#define ZX279133_IRQ_SEC_SGI_12			U(12)
#define ZX279133_IRQ_SEC_SGI_13			U(13)
#define ZX279133_IRQ_SEC_SGI_14			U(14)
#define ZX279133_IRQ_SEC_SGI_15			U(15)

#define PLATFORM_G1S_PROPS(grp)						\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_0, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_1, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_2, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_3, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_4, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_5, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_6, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_7, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_8, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_9, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_10, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_11, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_12, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_13, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_14, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE),				\
	INTR_PROP_DESC(ZX279133_IRQ_SEC_SGI_15, GIC_HIGHEST_SEC_PRIORITY,	\
		       (grp), GIC_INTR_CFG_EDGE)

/* No interrupts are routed to secure Group 0 on this minimal monitor. */
#define PLATFORM_G0_PROPS(grp)

#endif /* PLATFORM_DEF_H */