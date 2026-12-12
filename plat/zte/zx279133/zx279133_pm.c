/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 PSCI platform operations.
 *
 * SYSTEM_RESET/SYSTEM_OFF use the vendor reboot control register
 * (0x10e10204 bit 0) — the exact mechanism board-verified in U-Boot's
 * reset_cpu().
 *
 * CPU_ON — the bootrom release slot (board-verified 2026-12-12,
 * RE_findings.md §19.8):
 *
 * The bootrom (mask ROM, memory-mapped at PA 0x0) runs on BOTH cores at
 * cold boot.  Its secondary path (MPIDR Aff0 != 0) skips the CPU0-only
 * init, clears the release slot [0x21fff0] and parks in a WFE loop:
 *
 *     wfe
 *     ldr  x1, =0x21fff0
 *     ldr  x0, [x1]
 *     cbz  x0, <wfe>            (slot empty -> park again)
 *     br   x0                   (slot set -> jump to the target)
 *
 * So the secondary is not held in reset — it is executing bootrom code,
 * WFE-parked, waiting for a non-zero 64-bit target in the slot.  Releasing
 * it is pure software: write the target address into the slot, DSB, SEV.
 * Nothing in the vendor images (U-Boot / boot.bin / kernel uImage) ever
 * references the slot — the vendor product runs single-core, and its
 * mailbox/orchestrator/CPU_ON SMP code is dead weight on this chip (its
 * CPU_ON returns -4 for our chip id; see §19.8).  The PCU power-cycle and
 * boot-mailbox entry mechanisms tried earlier are negative paths
 * (§19.7): CPU1 never fetched the mailbox and the PCU cycle does not
 * release it — the slot is the only mechanism.
 *
 * The release target is zx_cpu1_release_trampoline (zx279133_vectors.S):
 * it stamps its MPIDR into its boot-mailbox slot (the primary's arrival
 * oracle), points SP at a dedicated warm boot stack and tail-calls the
 * stock TF-A warm boot path (bl31_warm_entrypoint), which re-initialises
 * SCTLR/SCR/VBAR/tpidr, re-enables the MMU via bl31_plat_enable_mmu and
 * routes the core into psci_warmboot_entrypoint -> psci_cpu_on_finish ->
 * ERET to the guest entry point the kernel passed in the CPU_ON call.
 *
 * NOTE on CPU_OFF/CPU_ON cycling: CPU_OFF offlines the CALLING core (the
 * kernel makes the target run the SMC on itself).  It quiesces the core's
 * GIC interfaces and parks it in a re-releasable WFE loop (pwr_domain_pwr_
 * down -> zx_park_for_re_release) that watches the SAME bootrom release
 * slot; CPU_ON re-arms that slot, so one release mechanism serves both the
 * cold-boot park state and a later CPU_OFF park state and repeated off/on
 * cycles work (four consecutive kernel hotplug cycles board-verified).
 * The vendor PCU power-down/up sequence is decoded (RE §19.2) but is
 * deliberately NOT used: board testing showed it resets the SoC across a
 * hotplug OFF->ON (see pwr_domain_pwr_down).  The park is a soft offline —
 * the core stays powered in WFE — which is power-neutral for the rest of
 * the system and reliable.
 */

#include <arch.h>
#include <arch_helpers.h>
#include <common/debug.h>
#include <drivers/arm/gicv3.h>
#include <lib/mmio.h>
#include <lib/psci/psci.h>
#include <plat/common/platform.h>
#include <platform_def.h>

extern void zx279133_gic_cpuif_off(void);
/* PSCI CPU_ON release trampoline (zx279133_vectors.S) */
extern void zx_cpu1_release_trampoline(void);
/* PSCI CPU_OFF parking loop (zx279133_vectors.S) — never returns */
extern void zx_park_for_re_release(void) __attribute__((__noreturn__));

static int zx_pwr_domain_on(u_register_t mpidr)
{
	unsigned int cpu = (unsigned int)plat_core_pos_by_mpidr(mpidr);
	uintptr_t slot = ZX279133_MAILBOX_BASE + cpu * 8U;
	u_register_t val = 0;
	uint32_t timeout;

	if (cpu >= PLATFORM_CORE_COUNT)
		return PSCI_E_INVALID_PARAMS;

	INFO("CPU_ON: releasing cpu %u (mpidr %lx) via bootrom slot\n",
	     cpu, mpidr);

	/*
	 * Clear the arrival slot first: the SRAM survives warm resets, so a
	 * stale stamp from an earlier boot could otherwise be mistaken for
	 * this release's arrival.
	 */
	mmio_write_64(slot, 0);
	dsb();

	/*
	 * Arm the bootrom's release slot and wake the parked WFE loop.  The
	 * parked core branches to the trampoline at EL3 (MMU off, caches off,
	 * SP undefined); the trampoline stamps its MPIDR back into `slot`
	 * before entering any TF-A code.
	 */
	mmio_write_64(ZX279133_CPU1_RELEASE_SLOT,
		      (uintptr_t)zx_cpu1_release_trampoline);
	dsb();
	asm volatile("sev" ::: "memory");

	/*
	 * Wait for the arrival stamp.  This must NOT wait for anything the
	 * released core does inside TF-A: the caller holds the target CPU's
	 * PSCI lock across this hook, and the core only takes that lock later
	 * (psci_warmboot_entrypoint).  The stamp lives in device memory, so
	 * no cache maintenance is needed on either side.  Re-SEV periodically
	 * in case the wake event was consumed before the core (re-entered the
	 * park loop's WFE after a CPU_OFF, or the bootrom loop after a cold
	 * boot).  The release slot stays armed until the next CPU_OFF, so a
	 * single arm is enough; only the wake event needs repeating.
	 */
	for (timeout = 0; timeout < ZX279133_CPU_ON_TIMEOUT; timeout++) {
		if ((timeout & 0xffffU) == 0U)
			asm volatile("sev" ::: "memory");

		val = mmio_read_64(slot);
		if ((((unsigned int)(val >> MPIDR_AFF0_SHIFT)) &
		     MPIDR_AFFLVL_MASK) == cpu)
			return PSCI_E_SUCCESS;
	}

	INFO("CPU_ON: cpu %u did not arrive (slot=%lx)\n", cpu, val);
	return PSCI_E_INTERN_FAIL;
}

static void zx_pwr_domain_on_finish(const psci_power_state_t *target_state)
{
	/*
	 * Runs ON the released secondary at EL3 (bl31_warm_entrypoint ->
	 * bl31_warmboot -> psci_warmboot_entrypoint -> psci_cpu_on_finish).
	 * Bring up its GIC redistributor + CPU interface, mirroring
	 * zx279133_gic_init() for the primary (this platform drives the GIC
	 * through the direct gicv3 API — USE_GIC_DRIVER is off, so the
	 * generic PSCI GIC hooks are compiled out and this is the only
	 * secondary GIC bring-up).
	 */
	unsigned int pos = plat_my_core_pos();
	uintptr_t gicr = GICR_BASE + (uintptr_t)pos * U(0x20000);

	gicv3_rdistif_init(pos);
	gicv3_cpuif_enable(pos);

	/*
	 * SGI/PPI group fix (board-verified root cause of the secondary's
	 * dead IPI/timer path): on this GIC the SGIs and PPIs reset to
	 * Group-0 (secure), which the distributor routes to EL3 — the
	 * non-secure kernel (EL1/EL2) never sees them, so smp_call_function
	 * IPIs and the arch-timer PPI never reach the core.  The kernel
	 * cannot fix this itself: writing GICR_IGROUPR0 from non-secure
	 * state does not stick (board-probed — the SGI half reads back 0).
	 * BL31 runs at EL3 and its writes land, so configure the whole
	 * SGI+PPI frame as non-secure Group-1 and enabled here, before the
	 * core is ERET'd to the kernel.  (SGI/PPI registers live at
	 * rdist_base + 0x10000; rdist_base = GICR_BASE + pos * 0x20000.)
	 */
	mmio_write_32(gicr + 0x10d00, 0x00000000U);	/* IGRPmodr0:  -> G1 */
	mmio_write_32(gicr + 0x10080, 0xffffffffU);	/* IGROUPR0:   SGI+PPI = Group-1 */
	mmio_write_32(gicr + 0x10100, 0xffffffffU);	/* ISENABLER0: enable  SGI+PPI */
	dsb();
	isb();
}

static void zx_pwr_domain_off(const psci_power_state_t *target_state)
{
	unsigned int cpu = plat_my_core_pos();

	(void)target_state;

	/*
	 * Runs ON the core being offlined (PSCI CPU_OFF offlines the calling
	 * core).  Quiesce its GIC interfaces, then clear the bootrom release
	 * slot: the parking loop (pwr_domain_pwr_down below) watches that slot,
	 * and a stale trampoline address left in it from the core's previous
	 * CPU_ON would re-trigger the branch the instant the core parks.
	 */
	zx279133_gic_cpuif_off();
	mmio_write_64(ZX279133_CPU1_RELEASE_SLOT, 0);
	dsb();

	NOTICE("CPU_OFF: cpu %u quiesced, parking\n", cpu);
}

/*
 * PSCI CPU_OFF power-down (runs ON the core being offlined, after
 * pwr_domain_off).  Parks the core in a re-releasable WFE loop (with the
 * MMU/caches down, see zx_park_for_re_release) until PSCI CPU_ON re-arms
 * the release slot.  This hook never returns, which also keeps TF-A from
 * falling into psci_pwrdown_cpu_end_terminal()'s WFI-and-panic.
 *
 * Why a soft park and NOT the vendor PCU power-down: the PCU sequence is
 * fully decoded (RE_findings §19.2, FUN_8808c408/c4ac — PCU[cpu]=0x213,
 * PCU[0x30]=0xccccc, PCU[0xfc] field=3, and the power-up mirror), and it
 * was implemented and board-tested here.  On this chip it is unusable for
 * OFF/ON cycling: the power-down trigger is accepted (busy sets) but the
 * powered bit never lands on a core that is not actively handshaking
 * (DIAG3 §19.7), and a power-down + power-up cycle across a kernel
 * hotplug OFF->ON reset the whole SoC right after the secondary rejoined
 * (board-verified 2026-12-12).  The WFE park is power-neutral for the
 * offline core's neighbours and gives a clean, repeatable OFF->ON (four
 * consecutive kernel hotplug cycles board-verified).  True per-core
 * power-down would need the PCU handshake root-caused on real hardware.
 */
static void zx_pwr_domain_pwr_down(const psci_power_state_t *target_state)
{
	(void)target_state;

	/* Never returns: parks with the MMU/caches down, watching the slot. */
	zx_park_for_re_release();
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
	.pwr_domain_pwr_down = zx_pwr_domain_pwr_down,
	.system_reset = zx_system_reset,
	.system_off = zx_system_off,
};

int plat_setup_psci_ops(uintptr_t sec_entrypoint,
			const plat_psci_ops_t **psci_ops)
{
	/*
	 * The BL33/guest entry point is not needed here: for CPU_ON the guest
	 * entry travels in the target's per-cpu warmboot_ep_info (stored by
	 * the generic PSCI code before pwr_domain_on runs), and the release
	 * trampoline always targets the fixed BL31 warm boot path.
	 */
	(void)sec_entrypoint;
	*psci_ops = &zx_psci_ops;

	return 0;
}