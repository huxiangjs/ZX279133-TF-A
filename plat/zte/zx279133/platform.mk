#
# Copyright (c) 2026, huxiang <huxiangjs>
# SPDX-License-Identifier: BSD-3-Clause
#
# ZTE ZX279133 (2x Cortex-A53) minimal BL31 platform.
#
# Standalone BL31 only (no BL1/BL2/BL32/FIP): the ZTE boot0 preloader is a
# fixed loader (NAND window -> DDR 0x88000000 -> br), and U-Boot SPL acts as
# BL2, passing bl31_params (LOAD_IMAGE_V2) with BL33 = U-Boot proper.
#
include drivers/arm/gic/v3/gicv3.mk
include lib/xlat_tables_v2/xlat_tables.mk

PLAT_ZX279133 := plat/zte/zx279133

PLAT_INCLUDES := \
	-I${PLAT_ZX279133}/include

BL31_SOURCES += \
	lib/cpus/aarch64/cortex_a53.S \
	plat/common/plat_gicv3.c \
	plat/common/plat_psci_common.c \
	${PLAT_ZX279133}/aarch64/zx279133_console.S \
	${PLAT_ZX279133}/aarch64/zx279133_helpers.S \
	${PLAT_ZX279133}/aarch64/zx279133_vectors.S \
	${PLAT_ZX279133}/zx279133_topology.c \
	${PLAT_ZX279133}/zx279133_bl31_setup.c \
	${PLAT_ZX279133}/zx279133_gicv3.c \
	${PLAT_ZX279133}/zx279133_pm.c \
	${GICV3_SOURCES} \
	${XLAT_TABLES_LIB_SRCS}

RESET_TO_BL31 := 1

PROGRAMMABLE_RESET_ADDRESS := 1

# Bring-up verbosity: keep INFO-level TF-A messages (image-load, EL3 exit,
# errata report) visible on the PL011 console. Lower once the chain is stable.
LOG_LEVEL := 40

# Phase 2: CPU_ON is implemented (zx279133_pm.c: the bootrom CPU-release slot
# @0x21fff0 + SEV, with the secondary's arrival stamped into the boot mailbox;
# RE_findings.md §19.8).  COLD_BOOT_SINGLE_CPU stays 1: the flag ONLY drives
# the cold-boot entrypoint assembly (_secondary_cold_boot ->
# plat_is_my_cpu_primary/plat_secondary_cold_boot_setup, neither of which this
# port implements).  The PSCI power-domain framework is topology-driven (2
# cores) and initialises CPU1's affinity state to OFF independently, so PSCI
# CPU_ON works with the single-CPU cold-boot optimisation — and flipping to 0
# would add a cold-boot-hook failure mode (a wrong plat_is_my_cpu_primary
# parks CPU0 -> dead board) for no CPU_ON benefit.
COLD_BOOT_SINGLE_CPU := 1

ENABLE_SVE_FOR_NS := 0