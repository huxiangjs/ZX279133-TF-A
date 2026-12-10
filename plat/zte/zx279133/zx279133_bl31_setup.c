/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 BL31 platform setup: vendor timer bring-up, PL011 console,
 * GICv3 init, and the minimal translation tables.
 */

#include <arch.h>
#include <assert.h>
#include <common/debug.h>
#include <common/desc_image_load.h>
#include <drivers/arm/gicv3.h>
#include <drivers/arm/pl011.h>
#include <drivers/console.h>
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
	 * The vendor counter block is off after boot0; enable it (0x700000
	 * bit 0, EL3-only) and program CNTFRQ_EL0 = 25 MHz before anything
	 * that depends on the generic timer runs.
	 */
	zx279133_timer_init();

	(void)console_pl011_register(ZX279133_UART0_BASE,
				     ZX279133_UART0_CLKIN_HZ,
				     ZX279133_CONSOLE_BAUDRATE, &console);

	console_set_scope(&console, CONSOLE_FLAG_BOOT | CONSOLE_FLAG_RUNTIME |
			  CONSOLE_FLAG_CRASH);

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
	MAP_REGION_FLAT(ZX279133_REBOOT_REG, PAGE_SIZE,
			MT_DEVICE | MT_RW | MT_SECURE),
	{ 0 }
};

void bl31_plat_arch_setup(void)
{
	/*
	 * BL31 image (code + data + stacks + xlat tables) is one normal
	 * memory region; peripherals are device memory. Single RW region,
	 * W^X off — minimal Phase 1 mapping.
	 */
	mmap_add_region(BL31_BASE, BL31_BASE, BL31_SIZE,
			MT_MEMORY | MT_RW | MT_SECURE);

	mmap_add(zx279133_mmap);

	init_xlat_tables();

	enable_mmu_el3(0);
}

unsigned int plat_get_syscnt_freq2(void)
{
	return ZX279133_SYS_CNTFRQ;
}