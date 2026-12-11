/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 BL31 platform setup: vendor timer bring-up, PL011 console,
 * GICv3 init, and the minimal translation tables.
 */

#include <arch.h>
#include <assert.h>
#include <common/bl_common.h>
#include <common/debug.h>
#include <common/desc_image_load.h>
#include <drivers/arm/gicv3.h>
#include <drivers/console.h>
#include <zx279133_console.h>
#include <lib/mmio.h>
#include <lib/xlat_tables/xlat_tables_v2.h>
#include <plat/common/platform.h>
#include <platform_def.h>

/* asm (zx279133_helpers.S): vendor EL3 timer sequence + CNTFRQ programming */
extern void zx279133_timer_init(void);
/* zx279133_gicv3.c */
extern void zx279133_gic_init(void);

static console_t console;

/*
 * Entry point information copied out of the bl_params chain that U-Boot
 * SPL (acting as BL2) passes in arg0. No BL32/BL31-adjacent images exist
 * on this chain: SPL hands us BL33 = U-Boot proper (EL2h, see spl_atf.c).
 */
static entry_point_info_t bl32_image_ep_info;
static entry_point_info_t bl33_image_ep_info;

void bl31_early_platform_setup2(u_register_t arg0, u_register_t arg1,
				u_register_t arg2, u_register_t arg3)
{
	bl_params_t *params_from_spl;
	bl_params_node_t *bl_params;

	/*
	 * Bring-up diagnostic ordering: register the console and print a
	 * marker BEFORE anything else, so that "BL31: early setup reached"
	 * on the serial line proves BL31 was entered at all.  (Originally
	 * zx279133_timer_init() ran first; if it or the entry path were the
	 * problem the banner would never appear and we could not tell.)
	 */
	(void)console_zx279133_register(ZX279133_UART0_BASE,
					ZX279133_UART0_CLKIN_HZ,
					ZX279133_CONSOLE_BAUDRATE, &console);

	console_set_scope(&console, CONSOLE_FLAG_BOOT | CONSOLE_FLAG_RUNTIME |
			  CONSOLE_FLAG_CRASH);

	NOTICE("BL31: early setup reached (console up)\n");

	/*
	 * DIAGNOSTIC: stop the four LSP1 watchdogs (same sequence as the U-Boot
	 * boot0 hook — write KEY to LOCK at base+0x1c).  If the board resets
	 * during BL31 bring-up (observed: reset right after the MAIR write in
	 * enable_mmu_direct_el3), the watchdogs are the only reset source left
	 * once exceptions are ruled out — this both fixes it and proves it.
	 */
	{
		uint32_t key = 0x12340000;
		uintptr_t lock = 0x14f0901c;
		uintptr_t end = 0x14f0d01c;

		do {
			mmio_write_32(lock, key);
			lock += 0x1000;
		} while (lock != end);
	}

	/*
	 * The vendor counter block is off after boot0; enable it (0x700000
	 * bit 0, EL3-only) and program CNTFRQ_EL0 = 25 MHz before anything
	 * that depends on the generic timer runs.
	 */
	zx279133_timer_init();

	NOTICE("BL31: ZTE ZX279133 minimal EL3 monitor (Phase 1)\n");
	NOTICE("BL31: BL31 window %lx - %lx, %u core(s)\n",
	       (unsigned long)BL31_BASE, (unsigned long)BL31_LIMIT,
	       (unsigned int)PLATFORM_CORE_COUNT);

	/* Check params passed from U-Boot SPL (BL2 role) */
	params_from_spl = (bl_params_t *)arg0;

	assert(params_from_spl);
	assert(params_from_spl->h.type == PARAM_BL_PARAMS);
	assert(params_from_spl->h.version >= VERSION_2);

	bl_params = params_from_spl->head;

	while (bl_params) {
		if (bl_params->image_id == BL32_IMAGE_ID)
			bl32_image_ep_info = *bl_params->ep_info;

		if (bl_params->image_id == BL33_IMAGE_ID)
			bl33_image_ep_info = *bl_params->ep_info;

		bl_params = bl_params->next_params_info;
	}

	if (!bl33_image_ep_info.pc)
		panic();

	NOTICE("BL31: BL33 (U-Boot proper) entry %lx\n",
	       (unsigned long)bl33_image_ep_info.pc);
}

entry_point_info_t *bl31_plat_get_next_image_ep_info(uint32_t type)
{
	entry_point_info_t *next_image_info;

	assert(sec_state_is_valid(type));

	if (type == NON_SECURE) {
		next_image_info = &bl33_image_ep_info;
	} else {
		next_image_info = &bl32_image_ep_info;
	}

	/* No image at pc 0: NULL means "does not exist" to bl31_main */
	if (!next_image_info->pc) {
		next_image_info = NULL;
	}

	return next_image_info;
}

void bl31_platform_setup(void)
{
	zx279133_gic_init();
}

void bl31_plat_runtime_setup(void)
{
	/*
	 * DIAGNOSTIC: last BL31 hook before bl31_main falls through to
	 * console_flush / el3_exit (ERET into BL33).  If this marker prints,
	 * BL31 completed cold boot and the death (if any) is at/after the ERET.
	 */
	NOTICE("BL31: plat_runtime_setup — last stop before ERET to BL33\n");
}

static const mmap_region_t zx279133_mmap[] = {
	MAP_REGION_FLAT(GICD_BASE, GICD_SIZE,
			MT_DEVICE | MT_RW | MT_SECURE),
	MAP_REGION_FLAT(GICR_BASE, GICR_SIZE,
			MT_DEVICE | MT_RW | MT_SECURE),
	MAP_REGION_FLAT(ZX279133_UART0_BASE, PAGE_SIZE,
			MT_DEVICE | MT_RW | MT_SECURE),
	MAP_REGION_FLAT(ZX279133_TIMER_EN_REG, PAGE_SIZE,
			MT_DEVICE | MT_RW | MT_SECURE),
	MAP_REGION_FLAT(ZX279133_REBOOT_REG_BASE, PAGE_SIZE,
			MT_DEVICE | MT_RW | MT_SECURE),
	{ 0 }
};

void bl31_plat_arch_setup(void)
{
	/*
	 * W^X split of the BL31 window — NON-OVERLAPPING.
	 *
	 * Root cause of the MMU-on hang (board-root-caused 2026-12-11): TF-A's
	 * xlat_tables_v2 marks every MT_RW region execute-never (its W^X policy,
	 * reinforced by SCTLR.WXN at enable time), so the code pages carried the
	 * descriptor XN bit (bit 54 == UPPER_ATTRS(XN) for the EL3 regime).  The
	 * first instruction fetch after SCTLR_EL3.M=1 then takes a permission
	 * fault; the exception vectors live in the same window, so the fault
	 * handler cannot be fetched either -> recursive fault -> the core wedges
	 * (silent bus hang: no exception printed, no reset — exactly what the
	 * serial capture shows, death between the 'd' and 's' trace markers).
	 *
	 * Layering an RO code map ON TOP of an RW window map (the usual imx9
	 * idiom) does NOT fix this here: TF-A MERGES overlapping regions and
	 * keeps the first mapping's XN bit (board-verified: the code-page L3
	 * descriptor kept bit 54 after the RO layer was added; only the low AP
	 * bits changed, 0x...743 -> 0x...7c3).  So the two mappings must NOT
	 * overlap — each page gets exactly one mapping:
	 *
	 *   [BL31_BASE,  BL_CODE_END)  .ro = code + rodata + vectors, READ-ONLY.
	 *       MT_RO is executable (MT_EXECUTE == 0, so MT_RO == MT_CODE): no
	 *       MT_RW and no MT_EXECUTE_NEVER -> no descriptor XN bit, and
	 *       SCTLR.WXN does not apply to read-only pages.  BL_CODE_BASE ==
	 *       BL31_BASE (the .ro / __RO_START__ section starts at the image
	 *       base) and it contains the exception vectors, so those are
	 *       executable too.
	 *   [BL_CODE_END, BL31_LIMIT)  .data/.stacks/.bss/.per_cpu/.xlat_table/
	 *       .coherent_ram, READ-WRITE.  Execute-never is fine — none of it
	 *       is ever fetched.  (readelf confirms .data starts exactly at
	 *       BL_CODE_END == __RO_END__ == 0x9ff07000, so nothing writable is
	 *       in the RO region.)
	 */
	mmap_add_region(BL31_BASE, BL31_BASE, BL_CODE_END - BL31_BASE,
			MT_MEMORY | MT_RO | MT_SECURE);
	mmap_add_region(BL_CODE_END, BL_CODE_END, BL31_LIMIT - BL_CODE_END,
			MT_MEMORY | MT_RW | MT_SECURE);

	mmap_add(zx279133_mmap);

	init_xlat_tables();

#if ZX279133_BL31_MMU
	/*
	 * DIAGNOSTIC (Phase 1): the boot chain died inside enable_mmu_el3(0)
	 * — the "enabling MMU" marker printed but "MMU enabled" never did.
	 * Re-enabled here with fine-grained markers around each step to find
	 * the exact fault point (console writes are physical-access-safe
	 * because the MMU is still off at that point; the FIRST console write
	 * after the MMU enable goes through the new page tables).
	 */
	NOTICE("BL31: MMU: about to enable\n");
	/*
	 * DIAGNOSTIC: install diagnostic exception vectors so a fault inside
	 * enable_mmu_el3(0) prints ESR/ELR/FAR on the crash console instead
	 * of being silently re-ereted by the stock inject_undef64 path.
	 */
	{
		extern uint8_t zx279133_exc_vectors[];

		write_vbar_el3((u_register_t)zx279133_exc_vectors);
		isb();
	}
	enable_mmu_el3(0);
	NOTICE("BL31: MMU: enabled OK (sctlr=%08llx)\n",
	       (unsigned long long)read_sctlr_el3());
#else
	/*
	 * Phase 1 ships MMU-off: enable_mmu_el3(0) hangs this SoC's bus at the
	 * SCTLR_EL3.M write even though the page tables, TCR and MAIR are all
	 * verified correct (walk chain valid end to end — see the root-cause
	 * note on ZX279133_BL31_MMU in platform_def.h).  U-Boot proper enables
	 * its own MMU, so the full chain is board-verified working MMU-off.
	 * Set ZX279133_BL31_MMU=1 to re-attempt the MMU-on path (follow-up).
	 */
	NOTICE("BL31: MMU disabled (Phase 1) — EL3 monitor runs MMU-off\n");
#endif
}

unsigned int plat_get_syscnt_freq2(void)
{
	return ZX279133_SYS_CNTFRQ;
}