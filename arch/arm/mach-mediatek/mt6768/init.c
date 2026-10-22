// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (C) 2026 Roman Vivchar <rva333@protonmail.com>
 */

#include <init.h>
#include <stdio.h>
#include <asm/system.h>
#include <asm/io.h>

#include "../memory.h"

int dram_init(void)
{
	return mtk_dram_init();
}

int dram_init_banksize(void)
{
	return mtk_dram_init_banksize();
}

phys_addr_t board_get_usable_ram_top(phys_size_t total_size)
{
	return mtk_board_get_usable_ram_top(total_size);
}

int ft_system_setup(void *blob, struct bd_info *bd)
{
	return mtk_ft_system_setup(blob, bd);
}

void reset_cpu(void)
{
	psci_system_reset();
}

#define APMIXEDSYS_BASE		0x1000c000
#define AP_PLL_CON3		0x0c
#define PLLON_CON0		0x44
#define PLLON_CON1		0x48

#define INFRACFG_AO_BASE	0x10001000
#define PERI_BUS_DCM_CTRL	0x074
#define INFRA_CG1		BIT(2)
#define INFRA_TOPAXI_SI0_CTL	0x200
#define INFRA_CG0		BIT(31)

int mach_cpu_init(void)
{
	void __iomem *apmixed = (void __iomem *)APMIXEDSYS_BASE;
	void __iomem *infracfg = (void __iomem *)INFRACFG_AO_BASE;

	/* MPLL, ARM/CCIPLLs, MAINPLL set to HW mode, TDCLKSQ, CLKSQ1 */
	clrsetbits_le32(apmixed + AP_PLL_CON3, 0x1e, 0);
	clrsetbits_le32(apmixed + PLLON_CON0, ~0x01041041, 0);
	clrsetbits_le32(apmixed + PLLON_CON1, ~0x01041041, 0);

	/* Disable TOPAXI protection */
	setbits_le32(infracfg + INFRA_TOPAXI_SI0_CTL, INFRA_CG0);
	/* Disable DCM */
	clrbits_le32(infracfg + PERI_BUS_DCM_CTRL, INFRA_CG1);

	return 0;
}

int print_cpuinfo(void)
{
	printf("CPU:   MediaTek MT6768\n");
	return 0;
}
