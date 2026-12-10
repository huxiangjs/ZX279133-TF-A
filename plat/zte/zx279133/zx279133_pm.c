/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 PSCI platform operations (minimal Phase 1 set).
 *
 * SYSTEM_RESET/SYSTEM_OFF use the vendor reboot control register
 * (0x10e10204 bit 0) — the exact mechanism board-verified in U-Boot's
 * reset_cpu(). CPU_ON is stubbed: the CPU1 release mechanism (CRPM/cluster
 * boot control) is not yet reverse-engineered (Phase 2), so PSCI CPU_ON
 * returns NOT_SUPPORTED and guests stay UP.
 */

#include <arch.h>
#include <common/debug.h>
#include <lib/mmio.h>
#include <lib/psci/psci.h>
#include <plat/common/platform.h>
#include <platform_def.h>

extern void zx279133_gic_cpuif_off(void);

static uintptr_t sec_ep;

static int zx_pwr_domain_on(u_register_t mpidr)
{
	/*
	 * Phase 2 will write sec_ep to the CPU1 release register here (the
	 * mechanism is being RE'd from the 2026-08 OEM firmware blob +
	 * boot0). Until then: refuse cleanly, guest stays UP.
	 */
	return PSCI_E_NOT_SUPPORTED;
}

static void zx_pwr_domain_on_finish(const psci_power_state_t *target_state)
{
	/* Per-CPU GIC state for a powered-up secondary (Phase 2, with CPU_ON) */
}

static void zx_pwr_domain_off(const psci_power_state_t *target_state)
{
	zx279133_gic_cpuif_off();
}

static void zx_system_reset(void)
{
	uint32_t val;

	/*
	 * Vendor reset: RMW bit 0 of the reboot control register. The SoC
	 * reset outpaces the UART FIFO, so trailing console output is
	 * truncated mid-line (known, benign quirk).
	 */
	val = mmio_read_32(ZX279133_REBOOT_REG);
	mmio_write_32(ZX279133_REBOOT_REG, val | 1);
	__asm__ volatile("dsb sy" ::: "memory");

	while (1) {
		__asm__ volatile("wfe");
	}
}

/* No power-down mechanism known for this SoC: fall back to reset. */
static void zx_system_off(void)
{
	zx_system_reset();
}

static const plat_psci_ops_t zx_psci_ops = {
	.pwr_domain_on = zx_pwr_domain_on,
	.pwr_domain_off = zx_pwr_domain_off,
	.pwr_domain_on_finish = zx_pwr_domain_on_finish,
	.system_reset = zx_system_reset,
	.system_off = zx_system_off,
};

int plat_setup_psci_ops(uintptr_t sec_entrypoint,
			const plat_psci_ops_t **psci_ops)
{
	sec_ep = sec_entrypoint;
	(void)sec_ep; /* Phase 2: written to the CPU1 release register */
	*psci_ops = &zx_psci_ops;

	return 0;
}