/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 topology: 1 cluster x 2 Cortex-A53.
 *
 * MPIDR note: the SR1010 kernel DTS describes cpu@0/cpu@1 with reg = 0x0/
 * 0x1 (affinity above Aff0 tied to zero on this SoC). The mapping below is
 * deliberately permissive (Aff0 < 2 accepted, upper bits ignored) so an
 * unexpected U/MT/Aff2-Aff3 wiring cannot wedge a UP boot. (Confirming the
 * runtime MPIDR is a Phase 2 checklist item — SPL itself is silent, it has
 * no console registered.)
 */

#include <arch.h>
#include <lib/psci/psci.h>
#include <plat/common/platform.h>
#include <platform_def.h>

static const unsigned char zx_power_domain_tree_desc[] = {
	PLATFORM_CLUSTER_COUNT,
	PLATFORM_CORE_COUNT_PER_CLUSTER,
};

const unsigned char *plat_get_power_domain_tree_desc(void)
{
	return zx_power_domain_tree_desc;
}

int plat_core_pos_by_mpidr(u_register_t mpidr)
{
	unsigned int cpu_id;

	cpu_id = (unsigned int)((mpidr >> MPIDR_AFF0_SHIFT) & MPIDR_AFFLVL_MASK);

	if (cpu_id >= PLATFORM_CORE_COUNT) {
		return -1;
	}

	return (int)cpu_id;
}