/*
 * Copyright (c) 2026, huxiang <huxiangjs>
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * ZTE ZX279133 GICv3 platform helpers shared between the BL31 cold-boot
 * GIC init (zx279133_gic_init, primary) and the PSCI secondary bring-up
 * (zx_pwr_domain_on_finish).
 */

#ifndef ZX279133_GIC_H
#define ZX279133_GIC_H

/*
 * Pin the SGI/PPI frame of redistributor `pos` as non-secure Group-1 and
 * enable every SGI/PPI.  Must run at EL3: on this GIC a redistributor
 * whose GICR_IGRPMODR0 bits are set blocks non-secure writes to the
 * corresponding SGI group/enable state, so the non-secure kernel can
 * never (re)configure those interrupts itself.  Board-verified root
 * cause of the intermittent dual-core hangs — see the implementation in
 * zx279133_gicv3.c.
 */
void zx279133_gic_sgi_ppi_fixup(unsigned int pos);

#endif /* ZX279133_GIC_H */