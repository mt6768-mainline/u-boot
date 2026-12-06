// SPDX-License-Identifier: GPL-2.0+
/* Copyright (C) 2026 Roman Vivchar <rva333@protonmail.com> */

#include <log.h>
#include <asm/unaligned.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/sizes.h>
#include <linux/string.h>

#include "preloader.h"

#define BOOT_TAG_MEM		0x88610005
#define MBLOCK_MAGIC		0x99999999
#define MBLOCK_VERSION		2
#define MTK_DRAM_BASE		((u64)CONFIG_MTK_MEM_MAP_DDR_BASE_PHY)
#define MTK_DRAM_MAX_SIZE	(16ULL * SZ_1G)
#define MTK_DRAM_LIMIT		(MTK_DRAM_BASE + MTK_DRAM_MAX_SIZE)
#define MTK_MAX_BOOTARGS_SIZE	SZ_64K

struct pl_range {
	u64 start;
	u64 size;
} __packed;

struct pl_mblock {
	struct pl_range range;
	u32 rank;
	u32 padding;
} __packed;

struct pl_reserved {
	struct pl_range range;
	u32 mapping;
	char name[MTK_RMEM_NAME_LEN];
	u32 padding;
} __packed;

struct pl_mblock_info {
	u32 count;
	u32 padding;
	struct pl_mblock blocks[MTK_MAX_MBLOCKS];
	u32 magic;
	u32 version;
	u32 reserved_count;
	u32 reserved_padding;
	struct pl_reserved reserved[MTK_MAX_MBLOCKS];
} __packed;

struct pl_dram_info {
	u32 count;
	u32 padding;
	struct pl_range ranks[4];
} __packed;

struct pl_memory_tag {
	u32 rank_count;
	u32 padding;
	u64 rank_size[4];
	struct pl_mblock_info mblocks;
	struct pl_dram_info dram;
	struct pl_range lca;
	struct pl_range tee;
} __packed;

static bool valid_range(u64 addr, u64 size)
{
	return size && addr >= MTK_DRAM_BASE &&
	       addr < MTK_DRAM_LIMIT && size <= MTK_DRAM_LIMIT - addr;
}

static bool in_dram(const struct mtk_dram_info *info, u64 addr, u64 size)
{
	unsigned int i;

	if (!valid_range(addr, size))
		return false;

	for (i = 0; i < info->n_banks; i++) {
		const struct mtk_memory_bank *bank = &info->banks[i];

		if (addr >= bank->addr && addr + size <= bank->addr + bank->size)
			return true;
	}

	return false;
}

static int add_reserved(struct mtk_dram_info *info, u64 addr, u64 size,
			const char *name, bool no_map)
{
	struct mtk_reservation *r;
	unsigned int i;
	size_t len;

	if (!size)
		return 0;
	if (!in_dram(info, addr, size)) {
		log_debug("reserved %.*s @ 0x%llx (0x%llx) outside DRAM\n",
			  MTK_RMEM_NAME_LEN, name, addr, size);
		return log_ret(-EINVAL);
	}

	for (i = 0; i < info->n_reserved; i++) {
		r = &info->reserved[i];
		if (r->addr == addr && r->size == size) {
			r->no_map |= no_map;
			return 0;
		}
	}

	if (info->n_reserved == MTK_MAX_RMEM)
		return log_ret(-ENOSPC);

	r = &info->reserved[info->n_reserved++];
	r->addr = addr;
	r->size = size;
	r->no_map = no_map;

	len = strnlen(name, sizeof(r->name) - 1);
	memcpy(r->name, name, len);
	r->name[len] = '\0';

	log_debug("add %s @ 0x%llx for 0x%llx\n", r->name, r->addr, r->size);

	return 0;
}

static int parse_memory(const struct pl_memory_tag *mem,
			struct mtk_dram_info *info)
{
	const struct pl_mblock_info *blocks = &mem->mblocks;
	u32 ranks = get_unaligned_le32(&mem->dram.count);
	u32 reserved = get_unaligned_le32(&blocks->reserved_count);
	u64 previous_end = 0;
	unsigned int i;
	int ret;

	if (!ranks || ranks > ARRAY_SIZE(mem->dram.ranks) ||
	    reserved > MTK_MAX_MBLOCKS) {
		log_debug("invalid ranks=%u reserved=%u\n", ranks, reserved);
		return log_ret(-EINVAL);
	}
	if (get_unaligned_le32(&blocks->magic) != MBLOCK_MAGIC ||
	    get_unaligned_le32(&blocks->version) != MBLOCK_VERSION) {
		log_debug("unsupported mblock magic=0x%x version=%u\n",
			  get_unaligned_le32(&blocks->magic),
			  get_unaligned_le32(&blocks->version));
		return log_ret(-ENOTSUPP);
	}

	for (i = 0; i < ranks; i++) {
		u64 addr = get_unaligned_le64(&mem->dram.ranks[i].start);
		u64 size = get_unaligned_le64(&mem->dram.ranks[i].size);
		struct mtk_memory_bank *bank;

		if (!valid_range(addr, size) || addr < previous_end)
			return log_ret(-EINVAL);

		if (info->n_banks && addr == previous_end) {
			bank = &info->banks[info->n_banks - 1];
			bank->size += size;
		} else {
			if (info->n_banks == CONFIG_NR_DRAM_BANKS)
				return log_ret(-ENOSPC);
			bank = &info->banks[info->n_banks++];
			bank->addr = addr;
			bank->size = size;
		}
		previous_end = addr + size;
	}

	for (i = 0; i < reserved; i++) {
		const struct pl_reserved *r = &blocks->reserved[i];

		ret = add_reserved(info, get_unaligned_le64(&r->range.start),
				   get_unaligned_le64(&r->range.size), r->name,
				   !get_unaligned_le32(&r->mapping));
		if (ret)
			return log_ret(ret);
	}

	ret = add_reserved(info, get_unaligned_le64(&mem->lca.start),
			   get_unaligned_le64(&mem->lca.size), "preloader-lca", true);
	if (ret)
		return log_ret(ret);

	ret = add_reserved(info, get_unaligned_le64(&mem->tee.start),
			   get_unaligned_le64(&mem->tee.size), "preloader-tee", true);
	if (ret)
		return log_ret(ret);

	return 0;
}

int mtk_parse_preloader(const void *args, u64 size,
			struct mtk_dram_info *info)
{
	const u8 *tag = args;

	memset(info, 0, sizeof(*info));
	if (!args || size < 8 || size > MTK_MAX_BOOTARGS_SIZE)
		return log_ret(-EINVAL);

	while (size >= 8) {
		u32 words = get_unaligned_le32(tag);
		u32 type = get_unaligned_le32(tag + 4);
		u64 bytes = (u64)words * sizeof(u32);

		if (!words)
			return log_ret(-ENOENT);
		if (words < 2 || bytes > size) {
			log_err("invalid tag 0x%x words=%u bytes=0x%llx rem=0x%llx\n",
				  type, words, bytes, size);
			return log_ret(-EINVAL);
		}
		if (type == BOOT_TAG_MEM) {
			if (bytes < 8 + sizeof(struct pl_memory_tag)) {
				log_err("BOOT_TAG_MEM too small: 0x%llx < 0x%zx\n",
					  bytes, 8 + sizeof(struct pl_memory_tag));
				return log_ret(-EINVAL);
			}
			return parse_memory((const void *)(tag + 8), info);
		}
		tag += bytes;
		size -= bytes;
	}

	return log_ret(-ENOENT);
}
