// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (C) 2026 Umer Uddin <umer.uddin@mentallysanemainliners.org>
 * Copyright (C) 2026 Roman Vivchar <rva333@protonmail.com>
 */

#include <fdtdec.h>
#include <fdt_support.h>
#include <init.h>
#include <lmb.h>
#include <log.h>
#include <asm/armv8/mmu.h>
#include <asm/global_data.h>
#include <asm/system.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/sizes.h>
#include <linux/string.h>

#include "memory.h"
#include "preloader.h"

DECLARE_GLOBAL_DATA_PTR;

static struct mtk_dram_info mtk_memory __section(".data");

static int mtk_load_bootargs(const void *args)
{
	ulong addr = (ulong)args;
	u64 limit;
	int ret;

	if (addr < CONFIG_MTK_MEM_MAP_DDR_BASE_PHY || addr > U32_MAX ||
	    !IS_ALIGNED(addr, sizeof(u32)))
		return log_ret(-EINVAL);

	limit = min((u64)SZ_64K, (u64)SZ_4G - addr);
	ret = mtk_parse_preloader(args, limit, &mtk_memory);
	if (ret)
		return log_ret(ret);

	log_info("DRAM: preloader tags at %lx, %u reserved memory entries\n",
		 addr, mtk_memory.n_reserved);

	return 0;
}

static int mtk_parse_lk_memory(const void *prev)
{
	int root = fdt_path_offset(prev, "/");
	int memory;

	if (root < 0)
		return log_ret(root);

	memory = fdt_path_offset(prev, "/memory");
	if (memory < 0)
		return log_ret(memory);

	while (mtk_memory.n_banks < CONFIG_NR_DRAM_BANKS) {
		fdt_size_t size;
		fdt_addr_t addr = fdtdec_get_addr_size_auto_parent(prev, root, memory, "reg",
								   mtk_memory.n_banks, &size,
								   false);

		if (addr == FDT_ADDR_T_NONE)
			break;

		log_debug("add %u bank @ 0x%llx (0x%llx)\n", mtk_memory.n_banks, addr, size);

		mtk_memory.banks[mtk_memory.n_banks].addr = addr;
		mtk_memory.banks[mtk_memory.n_banks].size = size;
		mtk_memory.n_banks++;
	}

	return 0;
}

static int mtk_parse_lk_reserved(const void *prev)
{
	int node;
	int reserved_memory = fdt_path_offset(prev, "/reserved-memory");

	if (reserved_memory == -FDT_ERR_NOTFOUND)
		return 0;
	if (reserved_memory < 0)
		return log_ret(reserved_memory);

	fdt_for_each_subnode(node, prev, reserved_memory) {
		const char *name = fdt_get_name(prev, node, NULL);
		struct mtk_reservation *r;
		fdt_size_t size;
		fdt_addr_t addr;

		if (mtk_memory.n_reserved == MTK_MAX_RMEM)
			return log_ret(-ENOSPC);

		addr = fdtdec_get_addr_size_auto_parent(prev, reserved_memory, node,
							"reg", 0, &size, false);
		if (addr == FDT_ADDR_T_NONE || !size) {
			log_debug("skip %s\n", name);
			continue;
		}

		if (addr + size < addr)
			return log_ret(-EINVAL);

		r = &mtk_memory.reserved[mtk_memory.n_reserved++];
		r->addr = addr;
		r->size = size;
		r->no_map = true;
		strlcpy(r->name, name, sizeof(r->name));

		log_debug("add reserved memory node %s @ 0x%llx (0x%llx)\n",
			  name, addr, size);
	}

	return 0;
}

static bool mtk_rsv_overlaps(const void *fdt, int reserved_memory,
			     phys_addr_t addr, phys_size_t size)
{
	phys_addr_t end = addr + size;
	int node;

	fdt_for_each_subnode(node, fdt, reserved_memory) {
		fdt_size_t rsize;
		fdt_addr_t raddr = fdtdec_get_addr_size_fixed(fdt, node, "reg",
							      0, 2, 2, &rsize,
							      false);

		if (raddr == FDT_ADDR_T_NONE || !rsize)
			continue;

		if (addr < raddr + rsize && raddr < end)
			return true;
	}

	return false;
}

static int mtk_reserve_memory(void *fdt)
{
	int reserved_memory = fdt_path_offset(fdt, "/reserved-memory");
	int root = fdt_path_offset(fdt, "/");
	unsigned int i;
	int ret;

	if (root < 0)
		return log_ret(root);

	if (reserved_memory < 0) {
		reserved_memory = fdt_add_subnode(fdt, root, "reserved-memory");
		if (reserved_memory < 0)
			return log_ret(reserved_memory);

		ret = fdt_setprop_u32(fdt, reserved_memory, "#address-cells", 2);
		if (ret)
			return log_ret(ret);

		ret = fdt_setprop_u32(fdt, reserved_memory, "#size-cells", 2);
		if (ret)
			return log_ret(ret);

		ret = fdt_setprop_empty(fdt, reserved_memory, "ranges");
		if (ret)
			return log_ret(ret);
	}
	if (fdt_address_cells(fdt, reserved_memory) != 2 ||
	    fdt_size_cells(fdt, reserved_memory) != 2)
		return log_ret(-EINVAL);

	for (i = 0; i < mtk_memory.n_reserved; i++) {
		const struct mtk_reservation *r = &mtk_memory.reserved[i];
		fdt32_t cells[4];
		int node;

		if (mtk_rsv_overlaps(fdt, reserved_memory, r->addr, r->size)) {
			log_debug("skip overlapping reserved memory %s @ 0x%llx (0x%llx)\n",
				  r->name, r->addr, r->size);
			continue;
		}

		node = fdt_add_subnode(fdt, reserved_memory, r->name);
		if (node == -FDT_ERR_EXISTS)
			continue;
		if (node < 0)
			return log_ret(node);

		cells[0] = cpu_to_fdt32(upper_32_bits(r->addr));
		cells[1] = cpu_to_fdt32(lower_32_bits(r->addr));
		cells[2] = cpu_to_fdt32(upper_32_bits(r->size));
		cells[3] = cpu_to_fdt32(lower_32_bits(r->size));

		ret = fdt_setprop(fdt, node, "reg", &cells, sizeof(cells));
		if (ret)
			return log_ret(ret);

		if (r->no_map) {
			ret = fdt_setprop_empty(fdt, node, "no-map");
			if (ret)
				return log_ret(ret);
		}

		log_debug("added %s reserved memory node @ 0x%llx (0x%llx)\n",
			  r->name, r->addr, r->size);
	}

	return 0;
}

static void mtk_fix_mem_map(void)
{
	phys_addr_t top = 0;
	unsigned int i;

	for (i = 0; i < mtk_memory.n_banks; i++) {
		phys_addr_t end = mtk_memory.banks[i].addr + mtk_memory.banks[i].size;

		if (end > top)
			top = end;
	}
	if (!top)
		return;

	top = ALIGN(top, SZ_2M);

	if (!mem_map || top <= mem_map[0].phys)
		return;

	if (top > mem_map[0].phys + (16ULL * SZ_1G))
		return;

	if (top - mem_map[0].phys == mem_map[0].size)
		return;

	mem_map[0].size = top - mem_map[0].phys;
}

int mtk_dram_init(void)
{
	const void *prev = (const void *)get_prev_bl_fdt_addr();
	phys_size_t total = 0;
	unsigned int i;
	int ret;

	memset(&mtk_memory, 0, sizeof(mtk_memory));

	if ((ulong)prev >= CONFIG_MTK_MEM_MAP_DDR_BASE_PHY &&
	    (ulong)prev < CONFIG_MTK_MEM_MAP_DDR_BASE_PHY + CONFIG_MTK_MEM_MAP_DDR_SIZE &&
	    !fdt_check_header(prev)) {
		ret = mtk_parse_lk_memory(prev);
		if (ret)
			return log_ret(ret);

		ret = mtk_parse_lk_reserved(prev);
		if (ret)
			return log_ret(ret);
	} else {
		ret = mtk_load_bootargs(prev);
		if (ret)
			return log_ret(ret);
	}

	if (!mtk_memory.n_banks)
		return log_ret(-EINVAL);

	for (i = 0; i < mtk_memory.n_banks; i++)
		total += mtk_memory.banks[i].size;

	gd->ram_base = (unsigned long)mtk_memory.banks[0].addr;
	gd->ram_size = total;

	return 0;
}

int mtk_dram_init_banksize(void)
{
	u64 start[CONFIG_NR_DRAM_BANKS];
	u64 size[CONFIG_NR_DRAM_BANKS];
	unsigned int i;
	int ret;

	if (!mtk_memory.n_banks)
		return log_ret(-EINVAL);

	for (i = 0; i < CONFIG_NR_DRAM_BANKS; i++) {
		if (i < mtk_memory.n_banks) {
			gd->dram[i].start = mtk_memory.banks[i].addr;
			gd->dram[i].size = mtk_memory.banks[i].size;
			start[i] = mtk_memory.banks[i].addr;
			size[i] = mtk_memory.banks[i].size;
		} else {
			gd->dram[i].start = 0;
			gd->dram[i].size = 0;
			start[i] = 0;
			size[i] = 0;
		}
	}

	mtk_fix_mem_map();
	ret = fdt_fixup_memory_banks((void *)gd->fdt_blob, start, size,
				     mtk_memory.n_banks);
	if (ret)
		return log_ret(ret);

	return 0;
}

phys_addr_t mtk_board_get_usable_ram_top(phys_size_t total_size)
{
	phys_addr_t top = min_t(phys_addr_t, gd->ram_top, SZ_4G);
	phys_size_t headroom = ALIGN(total_size + CONFIG_SYS_MALLOC_LEN +
				     CONFIG_STACK_SIZE + SZ_4M, SZ_1M);
	bool adjusted;

	do {
		phys_addr_t low = top > headroom ? top - headroom : 0;
		unsigned int i;

		adjusted = false;
		for (i = 0; i < mtk_memory.n_reserved; i++) {
			phys_addr_t rstart = mtk_memory.reserved[i].addr;
			phys_addr_t rend = rstart + mtk_memory.reserved[i].size;

			if (rstart < top && rend > low) {
				phys_addr_t next = ALIGN_DOWN(rstart, SZ_64K);

				if (next < CFG_SYS_SDRAM_BASE + headroom)
					continue;
				top = next;
				adjusted = true;
				break;
			}
		}
	} while (adjusted);

	return top;
}

int mtk_ft_system_setup(void *blob, struct bd_info *bd)
{
	u64 start[CONFIG_NR_DRAM_BANKS];
	u64 size[CONFIG_NR_DRAM_BANKS];
	int banks = 0;
	int ret, i;

	for (i = 0; i < CONFIG_NR_DRAM_BANKS; i++) {
		if (!gd->dram[i].size)
			break;
		start[i] = gd->dram[i].start;
		size[i] = gd->dram[i].size;
		banks++;
	}

	if (!banks)
		return log_ret(-ENOENT);

	ret = fdt_fixup_memory_banks(blob, start, size, banks);
	if (ret)
		return log_ret(ret);

	ret = mtk_reserve_memory(blob);
	if (ret)
		return log_ret(ret);

	return 0;
}

void lmb_arch_add_memory(void)
{
	u64 ram_top = gd->ram_top ? gd->ram_top : 0x100000000ULL;
	unsigned int i;

	/* Add physical DRAM banks to LMB */
	for (i = 0; i < mtk_memory.n_banks; i++) {
		const struct mtk_memory_bank *bank = &mtk_memory.banks[i];

		if (bank->size && lmb_add(bank->addr, bank->size))
			panic("Failed to add DRAM bank to LMB\n");
	}

	/* Reserve preloader/LK firmware reservations below ram_top */
	for (i = 0; i < mtk_memory.n_reserved; i++) {
		const struct mtk_reservation *r = &mtk_memory.reserved[i];
		phys_addr_t addr = r->addr;
		phys_size_t size = r->size;
		u32 flags = r->no_map ? LMB_NOMAP : LMB_NOOVERWRITE;

		if (addr >= ram_top)
			continue;
		if (addr + size > ram_top)
			size = ram_top - addr;

		if (lmb_alloc_mem(LMB_MEM_ALLOC_ADDR, 0, &addr, size, flags))
			log_warning("Failed to reserve %s @ 0x%llx (0x%llx)\n",
				    r->name, (u64)addr, (u64)size);
	}

	/* Limit DMA below ram_top */
	for (i = 0; i < mtk_memory.n_banks; i++) {
		phys_addr_t start = mtk_memory.banks[i].addr;
		phys_addr_t end = start + mtk_memory.banks[i].size;
		phys_addr_t addr;
		phys_size_t rsize;

		if (end <= ram_top)
			continue;

		addr = max_t(phys_addr_t, start, ram_top);
		rsize = end - addr;
		if (lmb_alloc_mem(LMB_MEM_ALLOC_ADDR, 0, &addr, rsize,
				  LMB_NOOVERWRITE))
			log_warning("Failed to reserve high memory @ 0x%llx (0x%llx)\n",
				    (u64)addr, (u64)rsize);
	}
}
