/* SPDX-License-Identifier: GPL-2.0+ */
/* Copyright (C) 2026 Roman Vivchar <rva333@protonmail.com> */

#ifndef __MTK_PRELOADER_H
#define __MTK_PRELOADER_H

#include <linux/types.h>

#define MTK_MAX_MBLOCKS		128
#define MTK_RMEM_NAME_LEN	128
#define MTK_MAX_RMEM		64

struct mtk_memory_bank {
	u64 addr;
	u64 size;
};

struct mtk_reservation {
	u64 addr;
	u64 size;
	bool no_map;
	char name[MTK_RMEM_NAME_LEN];
};

struct mtk_dram_info {
	struct mtk_memory_bank banks[CONFIG_NR_DRAM_BANKS];
	struct mtk_reservation reserved[MTK_MAX_RMEM];
	unsigned int n_banks;
	unsigned int n_reserved;
};

int mtk_parse_preloader(const void *args, u64 size,
			struct mtk_dram_info *info);

#endif
