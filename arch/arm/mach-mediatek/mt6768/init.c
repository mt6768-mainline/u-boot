// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (C) 2026 Roman Vivchar <rva333@protonmail.com>
 */

#include <dm/uclass.h>
#include <dm/device.h>
#include <fdt_support.h>
#include <init.h>
#include <linux/sizes.h>
#include <stdio.h>
#include <video.h>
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

static int mt6768_setup_simplefb(void *blob)
{
	struct video_uc_plat *plat;
	struct video_priv *uc_priv;
	struct fdt_memory mem;
	struct udevice *dev;
	const char *format;
	u32 stride;
	int chosen, node, ret;

	if (!CONFIG_IS_ENABLED(VIDEO) || !video_is_active())
		return 0;

	ret = uclass_first_device_err(UCLASS_VIDEO, &dev);
	if (ret)
		return log_ret(ret);

	uc_priv = dev_get_uclass_priv(dev);
	plat = dev_get_uclass_plat(dev);

	switch (uc_priv->bpix) {
	case VIDEO_BPP16:
		format = "r5g6b5";
		break;
	case VIDEO_BPP32:
		format = "x8r8g8b8";
		break;
	default:
		return log_ret(-EINVAL);
	}

	stride = uc_priv->xsize * VNBYTES(uc_priv->bpix);

	chosen = fdt_find_or_add_subnode(blob, 0, "chosen");
	if (chosen < 0)
		return log_ret(chosen);

	ret = fdt_setprop_u32(blob, chosen, "#address-cells", 2);
	if (ret)
		return log_ret(ret);

	ret = fdt_setprop_u32(blob, chosen, "#size-cells", 2);
	if (ret)
		return log_ret(ret);

	ret = fdt_setprop_empty(blob, chosen, "ranges");
	if (ret)
		return log_ret(ret);

	node = fdt_node_offset_by_compatible(blob, chosen, "simple-framebuffer");
	if (node >= 0 && fdt_parent_offset(blob, node) != chosen)
		node = -FDT_ERR_NOTFOUND;

	if (node < 0) {
		node = fdt_add_subnode(blob, chosen, "framebuffer");
		if (node < 0)
			return log_ret(node);

		ret = fdt_setprop_string(blob, node, "compatible", "simple-framebuffer");
		if (ret)
			return log_ret(ret);
	}

	ret = fdt_setup_simplefb_node(blob, node, plat->base, uc_priv->xsize,
				      uc_priv->ysize, stride, format);
	if (ret)
		return log_ret(ret);

	mem.start = plat->base;
	mem.end = plat->base + ALIGN((u64)uc_priv->ysize * stride, SZ_4K) - 1;

	return fdtdec_add_reserved_memory(blob, "framebuffer", &mem, NULL, 0,
					  NULL, FDTDEC_RESERVED_MEMORY_NO_MAP);
}

int ft_system_setup(void *blob, struct bd_info *bd)
{
	int ret;

	ret = mtk_ft_system_setup(blob, bd);
	if (ret)
		return log_ret(ret);

	return mt6768_setup_simplefb(blob);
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
