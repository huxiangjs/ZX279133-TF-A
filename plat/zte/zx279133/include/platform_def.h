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
 * Translation tables: 32-bit address spaces suffice (all peripherals <
 * 0x20000000, DDR < 0xA0000000). Worst-case table count for the Phase 1
 * map (L0 + L1 + one L2 per 2 MiB block touched) is 7 — give it 8.
 */
#define PLAT_PHY_ADDR_SPACE_SIZE		(ULL(1) << 32)
#define PLAT_VIRT_ADDR_SPACE_SIZE		(ULL(1) << 32)
#define MAX_XLAT_TABLES			U(8)
#define MAX_MMAP_REGIONS			U(16)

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