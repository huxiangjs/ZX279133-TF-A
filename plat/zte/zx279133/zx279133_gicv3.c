/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 GICv3 driver data + init (qemu/aspeed static-data pattern).
 * Redistributor base addresses are probed by the TF-A GICv3 driver itself
 * (gicv3_rdistif_base_addrs_probe); the platform only supplies the frames.
 */

#include <drivers/arm/gicv3.h>
#include <drivers/arm/gic_common.h>
#include <plat/common/platform.h>
#include <platform_def.h>

static const interrupt_prop_t zx_interrupt_props[] = {
	PLATFORM_G1S_PROPS(INTR_GROUP1S),
	PLATFORM_G0_PROPS(INTR_GROUP0)
};

static uintptr_t zx_rdistif_base_addrs[PLATFORM_CORE_COUNT];

static unsigned int zx_mpidr_to_core_pos(unsigned long mpidr)
{
	/* to workaround the return type mismatch */
	return (unsigned int)plat_core_pos_by_mpidr(mpidr);
}

static const gicv3_driver_data_t zx_gicv3_driver_data = {
	.gicd_base = GICD_BASE,
	.gicr_base = GICR_BASE,
	.interrupt_props = zx_interrupt_props,
	.interrupt_props_num = ARRAY_SIZE(zx_interrupt_props),
	.rdistif_num = PLATFORM_CORE_COUNT,
	.rdistif_base_addrs = zx_rdistif_base_addrs,
	.mpidr_to_core_pos = zx_mpidr_to_core_pos
};

void zx279133_gic_init(void)
{
	gicv3_driver_init(&zx_gicv3_driver_data);
	gicv3_distif_init();
	gicv3_rdistif_init(plat_my_core_pos());
	gicv3_cpuif_enable(plat_my_core_pos());
}

void zx279133_gic_cpuif_off(void)
{
	gicv3_cpuif_disable(plat_my_core_pos());
	gicv3_rdistif_off(plat_my_core_pos());
}