/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 GICv3 driver data + init (qemu/aspeed static-data pattern).
 * Redistributor base addresses are probed by the TF-A GICv3 driver itself
 * (gicv3_rdistif_base_addrs_probe); the platform only supplies the frames.
 */

#include <arch_helpers.h>
#include <drivers/arm/gicv3.h>
#include <drivers/arm/gic_common.h>
#include <lib/mmio.h>
#include <plat/common/platform.h>
#include <platform_def.h>
#include <zx279133_gic.h>

/*
 * No secure-world interrupt consumers on this minimal monitor: the
 * SGIs/PPIs are left at the driver's G1NS default (gicv3_ppi_sgi_config_
 * defaults pins IGRPmodr=0 + IGROUPR=1 for the whole frame).
 *
 * The qemu/aspeed-style PLATFORM_G1S_PROPS that used to live here are
 * REMOVED on purpose — they are board-proven harmful on this SoC: the
 * G1S property path re-pins SGI 0-15 to G1S (IGRPMODR=1, IGROUPR=0) on
 * the primary, and this GIC then blocks every non-secure write to the
 * SGI group/enable state of those INTIDs.  The kernel (non-secure EL1)
 * could neither unpin them nor enable them, so IPIs aimed at the primary
 * were silently dropped — /proc/interrupts showed CPU0 IPI counts pinned
 * at 0 while CPU1's climbed, and any smp_call_function/remote-wakeup that
 * first targeted CPU0 spun forever (the intermittent silent dual-core
 * boot hangs).  devmem probes confirmed the asymmetry: an EL1 write to
 * CPU0's GICR_ISENABLER0 SGI bits is ignored while PPI bits stick; the
 * same write sticks on CPU1, whose IGRPmodr BL31 cleared from EL3.
 */

static uintptr_t zx_rdistif_base_addrs[PLATFORM_CORE_COUNT];

static unsigned int zx_mpidr_to_core_pos(unsigned long mpidr)
{
	/* to workaround the return type mismatch */
	return (unsigned int)plat_core_pos_by_mpidr(mpidr);
}

static const gicv3_driver_data_t zx_gicv3_driver_data = {
	.gicd_base = GICD_BASE,
	.gicr_base = GICR_BASE,
	.interrupt_props = NULL,
	.interrupt_props_num = 0,
	.rdistif_num = PLATFORM_CORE_COUNT,
	.rdistif_base_addrs = zx_rdistif_base_addrs,
	.mpidr_to_core_pos = zx_mpidr_to_core_pos
};

/*
 * SGI/PPI group + enable fixup — board-verified root cause of BOTH the
 * secondary's dead IPI/timer path (fixed here for the secondary first in
 * eb247a8) and the primary's permanently dead IPI reception (fixed for
 * the primary now).
 *
 * On this GIC the SGIs and PPIs reset to Group-0 (secure), which the
 * distributor routes to EL3 — the non-secure kernel (EL1/EL2) never sees
 * them, so smp_call_function IPIs and the arch-timer PPI never reach the
 * core.  The kernel cannot fix this itself: GICR_IGRPMODR0 gates
 * non-secure access to the SGI/PPI group and enable state, and once the
 * G1S property path (removed above) set IGRPmodr for SGI 0-15, the
 * kernel's writes to those bits read back unchanged (board-probed via
 * devmem: CPU0 ISENABLER0 SGI-bit writes ignored, PPI-bit writes stick;
 * CPU1 — IGRPmodr cleared from EL3 — takes both).
 *
 * BL31 runs at EL3 and its writes land, so configure the whole SGI+PPI
 * frame as non-secure Group-1 and enabled here, before the core is
 * ERET'd to the kernel.  The kernel's later gic_cpu_config() ICENABLER
 * sweep does NOT undo the SGI enables on this GIC (board-verified on
 * CPU1: BL31's ISENABLER0=0xffffffff survived the kernel's clear), so
 * the EL3 configuration persists into kernel runtime.
 *
 * (SGI/PPI registers live at rdist_base + 0x10000; rdist_base =
 * GICR_BASE + pos * 0x20000.)
 */
void zx279133_gic_sgi_ppi_fixup(unsigned int pos)
{
	uintptr_t gicr = GICR_BASE + (uintptr_t)pos * U(0x20000);

	mmio_write_32(gicr + 0x10d00, 0x00000000U);	/* IGRPmodr0:  -> G1 */
	mmio_write_32(gicr + 0x10080, 0xffffffffU);	/* IGROUPR0:   SGI+PPI = Group-1 */
	mmio_write_32(gicr + 0x10100, 0xffffffffU);	/* ISENABLER0: enable  SGI+PPI */
	dsb();
	isb();
}

void zx279133_gic_init(void)
{
	gicv3_driver_init(&zx_gicv3_driver_data);
	gicv3_distif_init();
	gicv3_rdistif_init(plat_my_core_pos());
	gicv3_cpuif_enable(plat_my_core_pos());

	/*
	 * The primary needs the same SGI/PPI treatment the secondary gets
	 * in zx_pwr_domain_on_finish(): without it the primary's SGIs stay
	 * G1S+disabled and every IPI aimed at it is dropped (intermittent
	 * silent SMP hangs — see the property-array comment above).
	 */
	zx279133_gic_sgi_ppi_fixup(plat_my_core_pos());
}

void zx279133_gic_cpuif_off(void)
{
	gicv3_cpuif_disable(plat_my_core_pos());
	gicv3_rdistif_off(plat_my_core_pos());
}