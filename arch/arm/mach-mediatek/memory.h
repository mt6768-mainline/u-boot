/* SPDX-License-Identifier: GPL-2.0+ */
/* Copyright (C) 2026 Roman Vivchar <rva333@protonmail.com> */

#ifndef __MTK_MEMORY_H
#define __MTK_MEMORY_H

#include <linux/types.h>

struct bd_info;

int mtk_dram_init(void);
int mtk_dram_init_banksize(void);
phys_addr_t mtk_board_get_usable_ram_top(phys_size_t total_size);
int mtk_ft_system_setup(void *blob, struct bd_info *bd);

#endif
