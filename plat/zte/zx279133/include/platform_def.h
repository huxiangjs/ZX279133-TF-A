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
 *   SRAM:      boot mailbox @ 0x204000 (secondary arrival stamps); bootrom
 *              CPU release slot @ 0x21fff0 (PSCI CPU_ON mechanism, §19.8)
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
 * The production map adds the boot-mailbox SRAM (0x204000) and the bootrom
 * release-slot page (0x21f000) — two more 2 MiB blocks, two more L2 tables.
 * Headroom 12 is comfortable for that set plus growth.
 */
#define PLAT_PHY_ADDR_SPACE_SIZE		(ULL(1) << 48)
#define PLAT_VIRT_ADDR_SPACE_SIZE		(ULL(1) << 48)
#define MAX_XLAT_TABLES			U(12)
#define MAX_MMAP_REGIONS			U(16)

/*
 * ZX279133_BL31_MMU: 1 = call enable_mmu_el3() in bl31_plat_arch_setup;
 * 0 = run the EL3 monitor MMU-off.
 *
 * Ships = 1 (MMU-on), board-verified 2026-12-11: the EL3 monitor runs with
 * the MMU on (SCTLR_EL3 = 0x30cd183f: M=1, C=1, I=1, WXN=1) and the full
 * chain boots — boot0 -> SPL -> BL31(EL3) -> ERET(BL33 entry 0x89000000,
 * SPSR=0x3c9 = EL2h) -> U-Boot proper@EL2 -> ZX279133# prompt.
 *
 * The earlier MMU-on hang ("XN on a read-only code page") is RESOLVED.
 * Root cause: the first bring-up used an OVERLAPPING W^X layout — the whole
 * BL31 window mapped MT_RW first, then an MT_RO code map layered on top.
 * TF-A's xlat_tables_v2 merges overlapping regions and keeps the FIRST
 * mapping's XN bit; MT_RW is XN (W^X policy), so the code pages kept the RW
 * layer's descriptor XN (bit 54).  The first instruction fetch after
 * SCTLR_EL3.M=1 took a permission fault; the vectors shared the window, so
 * the fault handler could not be fetched either -> recursive fault -> wedge.
 * It looked like a TF-A bug because a region-list dump showed no overlap and
 * the code region as MT_RO attr=2 (which per xlat_tables_core.c cannot set
 * XN) — but the bit-54 reading came from the overlapping layout, the dump
 * from the non-overlapping one; they were never the same build.
 *
 * (Historical note: the bring-up raw-UART trace markers used to clobber x0
 * — which held the mmu_cfg_params pointer — causing the first observed
 * "reset loop".  Those markers and the x0-reload workaround have since
 * been removed from the tree as debug leftovers; kept here only as a
 * record of the investigation.)
 *
 * Fix: the NON-OVERLAPPING W^X split in bl31_plat_arch_setup — each page is
 * mapped exactly once.  [BL31_BASE, BL_CODE_END) is MT_RO (code + rodata +
 * vectors; MT_RO is executable, no XN), [BL_CODE_END, BL31_LIMIT) is MT_RW
 * (data; XN is fine).  A construction-time descriptor dump then showed every
 * code page clean (bit 54 = 0), and MMU-on has worked since.
 *
 * I-cache caveat: enable_mmu_direct_el3 ORs in WXN|C|M only — the SCTLR I
 * bit is preserved from the pre-existing SCTLR_EL3 value, not set by the
 * enable mask.  The measured SCTLR has I=1 (I-cache on), but that is
 * inherited state, not an explicit enable by the MMU-on path.  User
 * decision (2026-12-11): KEEP the inherited state — the board is verified
 * working with I=1, this matches upstream TF-A, and I-cache=0 would be a
 * performance-only concern (no correctness risk), so no explicit SCTLR.I
 * set is added.
 */
#define ZX279133_BL31_MMU			U(1)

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
 * Bootrom CPU release slot (on-chip SRAM, top 16 bytes of the 0x200000
 * block).  The bootrom runs on both cores at cold boot; each core clears
 * the slot, and the secondary (MPIDR Aff0 != 0) then parks in a WFE loop
 * waiting for a non-zero 64-bit target there (decoded bootrom + board-
 * verified release: RE_findings.md §19.8).  PSCI CPU_ON arms the slot with
 * the release trampoline's address + SEV to release the core.  Nothing in
 * the vendor images ever references this slot — the vendor product runs
 * single-core; this is a latent bootrom feature.
 */
#define ZX279133_CPU1_RELEASE_SLOT		ULL(0x21fff0)

/*
 * CPU boot mailbox (on-chip SRAM) @ 0x204000.  Per-cpu 64-bit slot at
 * MAILBOX + cpu*8 — in production the secondary's release trampoline
 * stamps its MPIDR here as the arrival proof pwr_domain_on polls (the
 * vendor EL3 monitor used the same slots to hand secondaries their entry
 * point; that mechanism does not exist on this chip — see §19.8).  NOTE:
 * this SRAM window is NOT reachable from EL2 U-Boot (md.l 0x204000 data-
 * aborts — the region is absent from U-Boot's MMU map), so only EL3 (BL31,
 * mapped below) may touch it.
 */
#define ZX279133_MAILBOX_BASE			ULL(0x204000)
#define ZX279133_MAILBOX_SIZE			ULL(0x1000)

/*
 * Bounded iteration count for the CPU_ON arrival poll.  The released core
 * answers in well under a millisecond (the release is a WFE wake); this
 * only bounds a stuck release so pwr_domain_on reports an error instead of
 * spinning forever with the target's PSCI lock held.
 */
#define ZX279133_CPU_ON_TIMEOUT		U(0x100000)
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