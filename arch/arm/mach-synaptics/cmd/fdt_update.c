// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (C) 2016~2023 Synaptics Incorporated. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * later as published by the Free Software Foundation.
 *
 * INFORMATION CONTAINED IN THIS DOCUMENT IS PROVIDED "AS-IS," AND
 * SYNAPTICS EXPRESSLY DISCLAIMS ALL EXPRESS AND IMPLIED WARRANTIES,
 * INCLUDING ANY IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE, AND ANY WARRANTIES OF NON-INFRINGEMENT OF ANY
 * INTELLECTUAL PROPERTY RIGHTS. IN NO EVENT SHALL SYNAPTICS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, PUNITIVE, OR
 * CONSEQUENTIAL DAMAGES ARISING OUT OF OR IN CONNECTION WITH THE USE
 * OF THE INFORMATION CONTAINED IN THIS DOCUMENT, HOWEVER CAUSED AND
 * BASED ON ANY THEORY OF LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * NEGLIGENCE OR OTHER TORTIOUS ACTION, AND EVEN IF SYNAPTICS WAS
 * ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. IF A TRIBUNAL OF
 * COMPETENT JURISDICTION DOES NOT PERMIT THE DISCLAIMER OF DIRECT
 * DAMAGES OR ANY OTHER DAMAGES, SYNAPTICS' TOTAL CUMULATIVE LIABILITY
 * TO ANY PARTY SHALL NOT EXCEED ONE HUNDRED U.S. DOLLARS.
 */

#include <command.h>
#include <stdlib.h>
#include <env.h>
#include <net.h>
#include <linux/ctype.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <linux/libfdt.h>
#include <string.h>
#include "linux/kconfig.h"
#include "mem_region_userdata.h"
#include "mem_init.h"
#include "Galois_memmap.h"
#include "global.h"
#include "fastboot_syna.h"
#include "misc_syna.h"
#include "pmic.h"
#include "version_table.h"

#define BERLIN_HEAP_COMPATIBLE_NAME "syna,berlin-heaps"
#define POOL_NUM "pool-num"
#define ATTR_NUM_PER_POOL "attributes-num-per-pool"
#define POOL_ATTRIBUTES "pool-attributes"
#define MAX_SYSTEM_SLOT (MAX_SYSTEM_POOL_NUM + 1) /* max_system_pool_num + 1 */

#define ROOTFS_CONFIG_LINE (IS_ENABLED(CONFIG_SYNA_MMC_SUBOOT) ? \
		"root=/dev/mmcblk" : "rootfstype=ubifs ubi.mtd=%s")
#define ROOTFS_A "rootfs_a"
#define ROOTFS_B "rootfs_b"

#define FDTO_SIZE 0x2000

#define DEV_EMMC_LK_IDX 0
#ifdef CONFIG_TARGET_KLAMATH
#define DEV_SD_LK_IDX 2
#else
#define DEV_SD_LK_IDX 1
#endif

enum {
	FDT_UPDATE_TZ = BIT(0),
	FDT_UPDATE_BOOTARGS = BIT(1),
	FDT_UPDATE_OPP = BIT(2),
	FDT_UPDATE_MAC = BIT(3),
	FDT_UPDATE_OVERLAY = BIT(4),
	FDT_UPDATE_CMA = BIT(5),
	FDT_UPDATE_FSPART = BIT(6),
};

/* Add/Append various video related kernel command line params */
static void setup_video_params(char *bootargs)
{
	char tmp_buf[128];
	int param_added = 0;
	bool force_persistent_res = get_force_persistent_res_status();
	u32 fl_status = get_fastlogo_status();

	/* Indicate resolution mismatch and forced persistent resolution */
	if (force_persistent_res) {
		memset(tmp_buf, 0x0, sizeof(tmp_buf));
		snprintf(tmp_buf, (sizeof(tmp_buf) - 1),
			 "syna_drm.force_persistent_res=%d", force_persistent_res);
		strcat(bootargs, tmp_buf);
		param_added++;
	}

	/* Pass the fastlogo status - displayed in u-boot or not */
	if (fl_status) {
		if (param_added)
			strcat(bootargs, " ");
		memset(tmp_buf, 0x0, sizeof(tmp_buf));
		snprintf(tmp_buf, (sizeof(tmp_buf) - 1), "avio.fastlogo_status=%d", fl_status);
		strcat(bootargs, tmp_buf);
		param_added++;
	}

	/* Pass fastlogo address in CMA to kernel - syna_drm.logo_info=addr@wxh-s[,addr@wxh-s] */
	if (get_fastlogo_addr(tmp_buf)) {
		if (param_added)
			strcat(bootargs, " ");
		strcat(bootargs, tmp_buf);
		param_added++;
	}

	/* Pass kernel logo status enabled/disabled from uboot - avio.kernel_logo_disable=[0|1]*/
	if (get_kernel_logo_param(tmp_buf)) {
		if (param_added)
			strcat(bootargs, " ");
		strcat(bootargs, tmp_buf);
		param_added++;
	}

	/* Enable/Disable framebuffer console feature from uboot */
	if (IS_ENABLED(CONFIG_SYNA_DISABLE_FBCON)) {
		if (param_added)
			strcat(bootargs, " ");
		memset(tmp_buf, 0x0, sizeof(tmp_buf));
		snprintf(tmp_buf, (sizeof(tmp_buf) - 1), "fbcon=map:off");
		strcat(bootargs, tmp_buf);
		param_added++;
	}
}

#ifndef CONFIG_TARGET_KLAMATH
static void setup_cma_param(char *bootargs)
{
	char tmp_buf[128];

	/* Notice: strict check for the cma_pool_addr should be non-zero */
	if (get_cma_size() && get_cma_addr()) {
		memset(tmp_buf, 0x0, sizeof(tmp_buf));
		snprintf(tmp_buf, (sizeof(tmp_buf) - 1), "cma=%u@%u",
			 get_cma_size(), get_cma_addr());
		strcat(bootargs, tmp_buf);
	}
}
#endif

static int setup_reserved_mem(void *fdt, struct mem_region *reserved_mem, int reserved_num)
{
	struct fdt_header *header = (struct fdt_header *)fdt;
	u32 offset = fdt32_to_cpu(header->off_mem_rsvmap);
	struct fdt_reserve_entry *mem_reserve;
	int i;

	if (reserved_num <= 0 || !reserved_mem)
		return -1;

	mem_reserve = (struct fdt_reserve_entry *)(((unsigned char *)fdt) + offset);

	for (i = 0; ; i++) {
		mem_reserve += i;

		if (i < reserved_num) {
			mem_reserve->address = cpu_to_fdt64(reserved_mem[i].base);
			mem_reserve->size = cpu_to_fdt64(reserved_mem[i].size);
		} else {
			if (!fdt64_to_cpu(mem_reserve->size))
				break;
			mem_reserve->address = cpu_to_fdt64(0x0);
			mem_reserve->size = cpu_to_fdt64(0x0);
		}
	}

	return 0;
}

static int setup_ion_mem(void *fdt, struct mem_region *ion_mem, int ion_num)
{
	u32 mem_region_property[4 * MAX_REGION_COUNT];
	int offset;
	int i, ret, len, memcount = 0;
	char reg_names[MAX_REGION_COUNT * 16];

	if (ion_num <= 0 || !ion_mem)
		return -1;

	/* let's give it all the room it could need */
	ret = fdt_open_into(fdt, fdt, DTB_SPACE);
	if (ret < 0)
		return ret;

	offset = fdt_node_offset_by_compatible(fdt, -1, BERLIN_HEAP_COMPATIBLE_NAME);
	if (offset == -FDT_ERR_NOTFOUND) {
		printf("can't find ion node in dtb\n");
		return offset;
	}

	fdt_get_property(fdt, offset, POOL_NUM, &len);
	mem_region_property[0] = cpu_to_fdt32(ion_num);
	fdt_setprop(fdt, offset, POOL_NUM, mem_region_property, 4);

	for (memcount = 0, i = 0; i < ion_num; i++) {
		mem_region_property[memcount++] = cpu_to_fdt32(0x0);
		mem_region_property[memcount++] = cpu_to_fdt32(ion_mem[i].base);
		mem_region_property[memcount++] = cpu_to_fdt32(0x0);
		mem_region_property[memcount++] = cpu_to_fdt32(ion_mem[i].size);
	}

	fdt_setprop(fdt, offset, "reg", mem_region_property, 4 * memcount);

	for (len = 0, i = 0; i < ion_num; i++) {
		strcpy(reg_names + len, ion_mem[i].name);
		len += strlen(ion_mem[i].name) + 1;
	}
	ret = fdt_setprop(fdt, offset, "reg-names", reg_names, len);

	mem_region_property[0] = cpu_to_fdt32(2);
	fdt_setprop(fdt, offset, ATTR_NUM_PER_POOL, mem_region_property, 4);

	for (memcount = 0, i = 0; i < ion_num; i++) {
		mem_region_property[memcount++] = cpu_to_fdt32(TEE_MR_ION_ALG(ion_mem + i));
		mem_region_property[memcount++] = cpu_to_fdt32(TEE_MR_ION_ATTRIB(ion_mem + i));
	}
	return fdt_setprop(fdt, offset, POOL_ATTRIBUTES, mem_region_property, 4 * memcount);
}

static int setup_system_mem(void *fdt, struct mem_region *system_mem, int system_num)
{
	u32 mem_region_property[4 * MAX_SYSTEM_SLOT];
	int memcount = 0;
	int offset = 0;
	int len = 0, i = 0;

	if (system_num > MAX_SYSTEM_SLOT || system_num <= 0)
		return -1;

	offset = fdt_path_offset(fdt, "/memory");
	fdt_get_property(fdt, offset, "reg", &len);

	for (i = 0; i < system_num; i++) {
		/* split system into 2 if overlap with 0xE0000000 */
		if (((u64)system_mem[i].base + (u64)system_mem[i].size) > 0xE0000000) {
			if (system_mem[i].base > 0xE0000000)
				continue;

			if (system_mem[i].base < 0xE0000000) {
				mem_region_property[memcount++] = cpu_to_fdt32(0x0);
				mem_region_property[memcount++] = cpu_to_fdt32(system_mem[i].base);

				mem_region_property[memcount++] = cpu_to_fdt32(0x0);
				mem_region_property[memcount++] = cpu_to_fdt32(0xE0000000 - system_mem[i].base);
			}

			mem_region_property[memcount++] = cpu_to_fdt32(0x1);
			mem_region_property[memcount++] = cpu_to_fdt32(0xE0000000);

			mem_region_property[memcount++] = cpu_to_fdt32(0x0);
			mem_region_property[memcount++] = cpu_to_fdt32((u64)system_mem[i].base + (u64)system_mem[i].size - 0xE0000000);

			continue;
		}

		mem_region_property[memcount++] = cpu_to_fdt32(0x0);
		mem_region_property[memcount++] = cpu_to_fdt32(system_mem[i].base);

		mem_region_property[memcount++] = cpu_to_fdt32(0x0);
		mem_region_property[memcount++] = cpu_to_fdt32(system_mem[i].size);
	}

	return fdt_setprop(fdt, offset, "reg", mem_region_property, 4 * memcount);
}

int setup_tz_mem(void *fdt)
{
	struct mem_region ion_mem[MAX_REGION_COUNT];
	struct mem_region system_mem[MAX_SYSTEM_SLOT];
	struct mem_region bl_mem[1];
	struct mem_region reserved_mem[MAX_REGION_COUNT];

	int ion_num = 0, system_num = 0, bl_num = 0, reserved_num = 0;

	memset(system_mem, 0x0, sizeof(system_mem));
	get_system_mem(system_mem, &system_num);

	memset(bl_mem, 0x0, sizeof(bl_mem));
	get_bl_mem(bl_mem, &bl_num);
	if (bl_num) {
		if (bl_num == 1 && system_num < MAX_SYSTEM_SLOT)
			memcpy(system_mem + system_num++, bl_mem, sizeof(struct mem_region));
		else
			printf("NO system slot for Bootloader\n");
	}

	if (system_num)
		setup_system_mem(fdt, system_mem, system_num);

	memset(ion_mem, 0x0, sizeof(ion_mem));
	get_ion_mem(ion_mem, &ion_num);
	if (ion_num)
		setup_ion_mem(fdt, ion_mem, ion_num);

	/* reserved mem is the overlap between system and ion */
	memset(reserved_mem, 0x0, sizeof(reserved_mem));
	get_reserved_mem(reserved_mem, &reserved_num);
	if (reserved_num)
		setup_reserved_mem(fdt, reserved_mem, reserved_num);

	return 0;
}

#ifdef CONFIG_SYNA_MMC_SUBOOT
static void setup_rootfs(char *bootargs)
{
	int index = -1, mmc_dev = -1, mmc_dev_lk = -1;
	char index_str[12];
	int slot = get_current_slot();
	int hwpart = 0;

	mmc_dev = get_mmc_active_dev();
	if (mmc_dev != 0 && mmc_dev != 1)
		return;

	/*update rootfs partition*/
	if (!IS_ENABLED(CONFIG_CMD_ABOOTIMG))
		strcat(bootargs, ROOTFS_CONFIG_LINE);

	if (get_mmc_partition_type(mmc_dev)) {
		hwpart = f_mmc_get_hwpart_from_table(slot == BOOTSEL_A ? ROOTFS_A : ROOTFS_B);
		index = f_mmc_get_part_from_table(slot == BOOTSEL_A ? ROOTFS_A : ROOTFS_B);
	} else {
		index = f_mmc_get_part_index(mmc_dev, slot == BOOTSEL_A ? ROOTFS_A : ROOTFS_B);
	}

	mmc_dev_lk = mmc_dev == DEV_SD ? DEV_SD_LK_IDX : DEV_EMMC_LK_IDX;

	if (hwpart >= 0  && index >= 0) {
		if (hwpart >= 4)
			snprintf(index_str, sizeof(index_str), "%dgp%dp%d",
				 mmc_dev_lk, hwpart - 4, index);
		else
			snprintf(index_str, sizeof(index_str), "%dp%d", mmc_dev_lk, index);

		strcat(bootargs, index_str);
		strcat(bootargs, " ro");
	}
}
#elif defined(CONFIG_MTD_SPI_NAND) || defined(CONFIG_MTD_RAW_NAND)
static void setup_rootfs(char *bootargs)
{
	const char *pt_ubifs = NULL;
	char rootfs_cmdline[128];

	pt_ubifs = ROOTFS_A;

	snprintf(rootfs_cmdline, sizeof(rootfs_cmdline), ROOTFS_CONFIG_LINE, pt_ubifs);
	strcat(bootargs, rootfs_cmdline);
}
#endif

#ifdef CONFIG_TARGET_PLATYPUS
static void setup_fe_bgs(char *bootargs)
{
	char fe_bgs_str[18];
	int fe_bgs = get_fe_bgs();

	if (fe_bgs < 0 || fe_bgs > 0xff) {
		printf("fe bgs value error\n");
	} else {
		sprintf(fe_bgs_str, "sunplus.bgs=0x%x", fe_bgs);
		strcat(bootargs, fe_bgs_str);
	}
}
#endif

int setup_bootargs(void *fdt)
{
	int len = 0;
	char *newbootargs = NULL;
	char *bootargs = env_get("bootargs");

	if (!bootargs) {
		printf("Don't see bootargs ENV, skip updating\n");
		return 0;
	}

	len = strlen(bootargs);
	newbootargs = malloc(len + 256);
	if (!newbootargs) {
		printf("Error: malloc in %s failed!\n", __func__);
		return -ENOMEM;
	}

	strcpy(newbootargs, bootargs);
	strcat(newbootargs, " ");

#if defined(CONFIG_SYNA_MMC_SUBOOT) || defined(CONFIG_MTD_SPI_NAND) || defined(CONFIG_MTD_RAW_NAND)
	setup_rootfs(newbootargs);
	strcat(newbootargs, " ");
#endif

#ifdef CONFIG_TARGET_PLATYPUS
	setup_fe_bgs(newbootargs);
	strcat(newbootargs, " ");
#endif
	setup_video_params(newbootargs);
	strcat(newbootargs, " ");

#ifndef CONFIG_TARGET_KLAMATH
	setup_cma_param(newbootargs);
#endif

	env_set("bootargs", newbootargs);

	free(newbootargs);

	return 0;
}

static int get_volt(struct leakage_table *lt, int leakage)
{
	struct leakage_table *p = NULL;

	if (!lt) {
		printf("No PV table found!!!!\n");
		return -1;
	}

	if (leakage > 0xffff) {
		printf("Invalid Leakage value %x!!!!\n", leakage);
		return -1;
	}

	p = lt;
	while (p) {
		if (leakage <= p->info)
			return p->volt;
		p++;
	}

	return -1;
}

static int get_vh_vl(struct freq_leakage_table *flt, int leakage, unsigned int *opp)
{
	int volt = 0;
	unsigned int count = 0;

	if (!flt) {
		printf("No PV table found!!!!\n");
		goto error;
	}

	/* vl */
	if (flt->freq <= 0)
		goto error;

	volt = get_volt(flt->lt, leakage);
	if (volt > 0)
		opp[count++] = volt;

	/* vh */
	flt++;
	if (flt->freq <= 0)
		goto error;

	volt = get_volt(flt->lt, leakage);
	if (volt > 0)
		opp[count++] = volt;

	if (count > 1) {
		debug("Got %d value for vl(%d) and vh(%d)\n", count, opp[0], opp[1]);
		return 0;
	}

error:
	printf("###### wrong value for vl and vh!!!!!!!!\n");
	return -1;
}

static int get_vh_freq(struct freq_leakage_table *flt)
{
	if (!flt) {
		printf("No PV table found!!!!\n");
		goto error;
	}

	/* vh */
	flt++;
	if (flt->freq <= 0 || flt->freq > 2500)
		goto error;

	return flt->freq;

error:
	printf("###### wrong value for vh frequency!!!!!!!!\n");
	return 0;
}

static void update_opp_node(void *buf, int offset, unsigned int vh, unsigned int vl,
			    unsigned int vh_freq)
{
	int node;
	const unsigned int *p;
	unsigned int v1, v3, vol_h[3], vol_l[3];
	char vh_freq_name[20];

	/* opp-microvolt = <vh vh vh>; */
	vol_h[2] = cpu_to_fdt32(vh);
	vol_h[1] = cpu_to_fdt32(vh);
	vol_h[0] = cpu_to_fdt32(vh);

	/* opp-microvolt = <vl vl vh>; */
	vol_l[2] = cpu_to_fdt32(vh);
	vol_l[1] = cpu_to_fdt32(vl);
	vol_l[0] = cpu_to_fdt32(vl);

	for (node = fdt_first_subnode(buf, offset); node >= 0;
			node = fdt_next_subnode(buf, node)) {
		p = fdt_getprop(buf, node, "opp-microvolt", NULL);
		if (!p)
			continue;
		v1 = fdt32_to_cpu(*p);
		p += 2;
		v3 = fdt32_to_cpu(*p);
		if (v1 < v3) {
			fdt_setprop(buf, node, "opp-microvolt", vol_l, sizeof(vol_l));
		} else {
			if (vh_freq > 0 && vh_freq < 2500) {
				snprintf(vh_freq_name, 20, "opp@%lu",
					 (long unsigned int)vh_freq * 1000000);
				fdt_set_name(buf, node, vh_freq_name);
			}
			fdt_setprop(buf, node, "opp-microvolt", vol_h, sizeof(vol_h));
		}
	}
}

static void update_opp_vcpu(void *fdt, unsigned int vcpuh, unsigned int vcpul,
			    unsigned int vcpuh_freq)
{
	int offset;

	offset = fdt_path_offset(fdt, "/cpus/opp_table0");
	if (offset < 0) {
		debug("didn't find point of /cpus/opp_table0\n");
		return;
	}

	update_opp_node(fdt, offset, vcpuh, vcpul, vcpuh_freq);
}

static void update_opp_vcore(void *fdt, unsigned int vcoreh, unsigned int vcorel,
			     unsigned int vcoreh_freq)
{
	int offset;

	offset = fdt_path_offset(fdt, "/soc/vcore_opp_table");
	if (offset < 0) {
		debug("didn't find point of /soc/vcore_opp_table\n");
		return;
	}

	update_opp_node(fdt, offset, vcoreh, vcorel, vcoreh_freq);
}

static void update_opp_gpu(void *fdt, unsigned int vcoreh, unsigned int vcorel)
{
	int offset;

	offset = fdt_path_offset(fdt, "/soc/gpu_opp_table");
	if (offset < 0) {
		debug("didn't find point of /soc/gpu_opp_table\n");
		return;
	}

	update_opp_node(fdt, offset, vcoreh, vcorel, 0);
}

static void update_opp_npu(void *fdt, unsigned int vcoreh, unsigned int vcorel)
{
	int offset;

	offset = fdt_path_offset(fdt, "/soc/npu_opp_table");
	if (offset < 0) {
		debug("didn't find point of /soc/npu_opp_table\n");
		return;
	}

	update_opp_node(fdt, offset, vcoreh, vcorel, 0);
}

static int setup_opp(void *fdt)
{
	u32 opp[2];
	int ret = 0;
	int leakage = get_leakage();
	struct freq_leakage_table *flt = NULL;

	if (leakage < 0) {
		printf("leakage value error\n");
		return -1;
	}

	flt = get_vcpu_leakage_table();
	ret = get_vh_vl(flt, leakage, opp);
	if (ret == 0)
		update_opp_vcpu(fdt, opp[1], opp[0], get_vh_freq(flt));

	opp[0] = 0u;
	opp[1] = 0u;
	flt = get_vcore_leakage_table();
	ret = get_vh_vl(flt, leakage, opp);
	if (ret == 0) {
		update_opp_vcore(fdt, opp[1], opp[0], get_vh_freq(flt));
		update_opp_gpu(fdt, opp[1], opp[0]);
		update_opp_npu(fdt, opp[1], opp[0]);
	}
	return 0;
}

static int setup_mac(void *fdt)
{
	int offset, ret, len;
	const unsigned char *p;
	u8 mac[ARP_HLEN];

	ret = fdt_open_into(fdt, fdt, DTB_SPACE);
	if (ret < 0)
		return ret;

	get_mac(mac);

	offset = fdt_path_offset(fdt, "/soc/ethernet");
	if (offset < 0) {
		debug("didn't find point of /soc/ethernet\n");
		return -1;
	}

	p = fdt_getprop(fdt, offset, "mac-address", &len);
	if (p)
		return fdt_setprop(fdt, offset, "mac-address", (const void *)mac, ARP_HLEN);
	else
		return fdt_appendprop(fdt, offset, "mac-address", (const void *)mac, ARP_HLEN);

}

static int setup_cma(void *fdt)
{
	int offset;
	u64 cma_base, cma_size;
	u32 reg_value[4];

	/* only for Klamath now */
	if (!IS_ENABLED(CONFIG_TARGET_KLAMATH))
		return 0;

	offset = fdt_path_offset(fdt, "/reserved-memory/linux,cma");
	if (offset < 0) {
		debug("didn't find point of /reserved-memory/linux,cma\n");
		return -1;
	}

	cma_base = get_cma_addr();
	cma_size = get_cma_size();

	reg_value[0] = cpu_to_fdt32(cma_base >> 32);
	reg_value[1] = cpu_to_fdt32(cma_base & 0xFFFFFFFF);
	reg_value[2] = cpu_to_fdt32(cma_size >> 32);
	reg_value[3] = cpu_to_fdt32(cma_size & 0xFFFFFFFF);

	return fdt_setprop(fdt, offset, "reg", reg_value, sizeof(reg_value));
}

#ifdef CONFIG_OF_LIBFDT_OVERLAY
static int setup_fdt_overlay(void *fdt)
{
	void *fdto_addr = NULL;
	char cmd[512];
	char *s, *tok, *copy = NULL;
	int part_index, ret = 0;

	s = env_get("dtbo");
	if (!s || !*s) {
		debug("no dtbo found, exit fdt overlay!\n");
		return -ENOENT;
	}

	ret = is_valid_dtbo_string(s);
	if (ret) {
		debug("dtbo string contains invalid character(s)\n");
		return ret;
	}

	copy = malloc(strlen(s) + 1);
	if (!copy) {
		printf("failed to malloc memory for copy!\n");
		return -ENOMEM;
	}
	strcpy(copy, s);

	fdto_addr = malloc(FDTO_SIZE);
	if (!fdto_addr) {
		printf("failed to malloc memory for fdto_addr!\n");
		ret = -ENOMEM;
		goto err;
	}

	if (get_current_slot() == 0)
		part_index = f_mmc_get_part_index(get_mmc_active_dev(), "rootfs_a");
	else
		part_index = f_mmc_get_part_index(get_mmc_active_dev(), "rootfs_b");

	tok = strtok(copy, " ,");
	if (!tok) {
		printf("ERROR: no dtbo found!\n");
		ret = -ENOENT;
		goto err;
	}

	while (tok) {
		snprintf(cmd, sizeof(cmd), "ext4load mmc %x:%x %p /boot/%s",
			 get_mmc_active_dev(), part_index, fdto_addr, tok);
		if (run_command(cmd, 0)) {
			printf("failed to load '%s'\n", tok);
			break;
		}

		sprintf(cmd, "fdt apply %p", fdto_addr);
		ret = run_command(cmd, 0);
		if (ret) {
			printf("failed to apply '%s'\n", tok);
			break;
		}
		printf("applied overlay %s\n", tok);

		tok = strtok(NULL, " ,");
	}

err:
	if (fdto_addr)
		free(fdto_addr);
	if (copy)
		free(copy);

	return ret;
}
#endif

#if defined(CONFIG_MTD_SPI_NAND) || defined(CONFIG_MTD_RAW_NAND)
static int fspart_name_equal(const char *a, const char *b)
{
	while (*a && *b) {
		if (*a == '-' || *a == '_') {
			a++;
			continue;
		}
		if (*b == '-' || *b == '_') {
			b++;
			continue;
		}
		if (*a != *b)
			return 0;
		a++;
		b++;
	}
	while (*a == '-' || *a == '_')
		a++;
	while (*b == '-' || *b == '_')
		b++;

	return *a == '\0' && *b == '\0';
}

/*
 * Rewrite the NAND partition nodes in the DTB (flash@0/spi-nand) to match
 * the partition table parsed from the version table on flash, so that the
 * kernel layout always follows nand.pt without editing the DTS.
 */
static int setup_nand_partitions(void *fdt)
{
	u32 erasesize, reg[2];
	int flash_off, node, len, ret = 0;
	int i, num;

	erasesize = syna_mtd_partition_erasesize();
	num = syna_mtd_partition_num();
	if (num <= 0 || !erasesize) {
		printf("nand partition info error, skipping\n");
		return 0;
	}

	flash_off = fdt_node_offset_by_compatible(fdt, -1, "spi-nand");
	if (flash_off < 0) {
		printf("no spi-nand node in dtb, skipping\n");
		return 0;
	}

	for (node = fdt_first_subnode(fdt, flash_off); node >= 0;
	     node = fdt_next_subnode(fdt, node)) {
		const char *label;
		int matched = 0;

		label = fdt_getprop(fdt, node, "label", &len);
		if (!label)
			continue;

		for (i = 0; i < num; i++) {
			char pname[PART_NAME_MAX_LEN + 1];
			u32 start = 0, blks = 0;

			if (syna_mtd_partition_by_index(i, pname, &start, &blks))
				continue;

			if (!fspart_name_equal(label, pname))
				continue;

			matched = 1;
			reg[0] = cpu_to_fdt32(start * erasesize);
			reg[1] = cpu_to_fdt32(blks * erasesize);
			ret = fdt_setprop(fdt, node, "reg", reg, sizeof(reg));
			if (ret) {
				printf("failed to set partition %s\n", label);
				return ret;
			}
			debug("dtb partition %s -> offset 0x%08x size 0x%08x\n",
			      label, fdt32_to_cpu(reg[0]), fdt32_to_cpu(reg[1]));
			break;
		}

		if (!matched)
			printf("dtb partition %s not in version table\n", label);
	}

	return 0;
}
#endif

int fdt_update(struct fdt_header *fdt)
{
	char *s = env_get("skip_fdt_update");
	int skip = s ? (int)simple_strtol(s, NULL, 16) : 0;
	int ret;

	/* let's give it all the room it could need */
	ret = fdt_open_into(fdt, fdt, DTB_SPACE);
	if (ret < 0)
		return ret;

	if (!(skip & FDT_UPDATE_TZ))
		setup_tz_mem(fdt);

	if (!(skip & FDT_UPDATE_BOOTARGS))
		setup_bootargs(fdt);

	if (!(skip & FDT_UPDATE_OPP))
		setup_opp(fdt);

	if (!(skip & FDT_UPDATE_MAC))
		setup_mac(fdt);

#ifdef CONFIG_OF_LIBFDT_OVERLAY
	if (!(skip & FDT_UPDATE_OVERLAY))
		setup_fdt_overlay(fdt);
#endif

	if (!(skip & FDT_UPDATE_CMA))
		setup_cma(fdt);

#if defined(CONFIG_MTD_SPI_NAND) || defined(CONFIG_MTD_RAW_NAND)
	if (!(skip & FDT_UPDATE_FSPART))
		setup_nand_partitions(fdt);
#endif

	fdt_pack(fdt);

	return 0;
}

