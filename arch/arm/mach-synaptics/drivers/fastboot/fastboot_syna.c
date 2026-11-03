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

#include <config.h>
#include <div64.h>
#include <malloc.h>
#include <command.h>
#include <dm/device.h>
#include <dm/device-internal.h>
#include <mmc.h>
#include <linux/mtd/mtd.h>
#include <linux/string.h>
#ifdef CONFIG_MTD_RAW_NAND
#include <linux/mtd/rawnand.h>
#endif
#include <spi.h>
#include <spi_flash.h>
#include <mtd.h>
#include <bcb.h>
#include <version.h>
#include "genimg.h"
#include "misc_syna.h"
#include "fastboot_syna.h"
#ifdef CONFIG_NAND_RANDOMIZER
#include "nand_randomizer.h"
#endif

#define BOOTCTRL_MAGIC			0x42424100
#define BOOT_CONTROL_VERSION		1
#define ANDROID_AB_COMMAND_KEY		"bootctrl.metadata"
#define BOOTCTRL_HAL_FTS_LENGH		0x20
#define MISC_BOOT_CONTROL_VERSION	2
#define MAX_GPT_ENTRY			64
#define BCB_FIELD_COMMAND_SZ		32
#define BCB_PART_NAME			"misc"

#define KERNEL_A_NAME		"boot_a"
#define KERNEL_B_NAME		"boot_b"
#define ROOTFS_A		"rootfs_a"
#define ROOTFS_B		"rootfs_b"
#define KERNEL_UBIFS_NAME	"boot/linux_bootimgs.subimg"

typedef struct syna_slot_metadata {
	uint8_t priority : 4;
	uint8_t tries_remaining : 3;
	uint8_t successful_boot : 1;
} syna_slot_metadata_t;

typedef struct boot_ctrl {
	u32 magic;		// Magic for identification - '\0ABB' (Boot Contrl Magic)
	u8 version;		// boot ctrl version, 1
	 syna_slot_metadata_t slot_info[2];	// Information about each slot
	u8 reserved;		// reserved
} boot_ctrl_t;

typedef struct misc_slot_metadata {
	u8 priority;
	u8 tries_remaining;
	// 1 if this slot has booted successfully, 0 otherwise.
	u8 successful_boot;
	// 1 if this slot is corrupted from a dm-verity corruption, 0 otherwise.
	u8 verity_corrupted;
	u8 reserved;
} misc_slot_metadata_t;

typedef struct misc_boot_ctrl {
	u32 magic;
	u8 version;
	u8 recovery_tries_remaining;
	misc_slot_metadata_t slot_info[2];
	u8 reserved[16];
} misc_boot_ctrl_t;

struct emmc_part {
	unsigned char	hwpart; /* UDA or GPPn */
	unsigned char	part;	/* part index inside GPT */
	struct disk_partition info;
};

static struct emmc_part *emmc_part_table;
static u32 _boot_mode = -1;

static bool is_valid_bootctrl(void *p_bootctrl)
{
	misc_boot_ctrl_t *pbctrl = (misc_boot_ctrl_t *)p_bootctrl;

	return ((pbctrl->magic == BOOTCTRL_MAGIC) &&
		(pbctrl->version == MISC_BOOT_CONTROL_VERSION));
}

static bool slot_is_bootable(misc_slot_metadata_t *p_slot)
{
	return p_slot->priority > 0 && (p_slot->successful_boot || (p_slot->tries_remaining > 0));
}

static loff_t get_bootslot_offset(void)
{
	if (IS_ENABLED(CONFIG_MTD_SPI_NAND) || IS_ENABLED(CONFIG_MTD_RAW_NAND)) {
		struct mtd_info *mtd;
		char *partition_name = NULL;
		struct disk_partition info;
		u32 read_len;
		struct img_info img_info;
		loff_t misc_offset;
		loff_t bootslot_offset;
		u32 img_size = 0;
		u32 blks = 0;
		u32 offset = 0;
		int i;
		int retry = 0;

		mtd = syna_nand_init();
		if (!mtd) {
			printf("%s xspi nand init failed\n", __func__);
			return -1;
		}

retry_ab:
		if (retry > 1)
			return -1;

		partition_name = retry == 0 ? "cmboot_a" : "cmboot_b";
		retry++;

		if (syna_mtdparts_get_info_by_name(mtd, partition_name, (void *)&info) == -1) {
			printf("cannot find partition: '%s'\n", partition_name);
			goto retry_ab;
		}
		mtd_read(mtd, info.start * info.blksz, sizeof(struct img_info),
			 (size_t *)&read_len, (u8 *)&img_info);

		/* Find out image size */
		img_size = img_info.image_size;

		if ((img_size + img_info.image_offset) < img_size) {
			printf("ERROR: Image offset is invalid\n");
			goto retry_ab;
		}
		img_size += img_info.image_offset;
		blks = img_size / info.blksz;
		if (img_size % info.blksz)
			blks += 1;

		/* Find 1 good blk after cmboot data */
		blks += 1;
		for (i = 0; i < blks; offset++) {
			if (mtd_block_isbad(mtd, (info.start + offset) * info.blksz) == 0)
				i++;
		}
		offset--;

		if (offset < info.blksz) {
			misc_offset = info.start + offset;
			bootslot_offset = (misc_offset * mtd->erasesize) + 4096;
			return bootslot_offset;
		}

		goto retry_ab;
	} else if (IS_ENABLED(CONFIG_SPI_FLASH_MTD)) {
		int ret = -1;
		struct disk_partition info;
		loff_t start;

		struct mtd_info *mtd = get_mtd_device(NULL, 0);

		if (IS_ERR_OR_NULL(mtd)) {
			puts("\nno devices available\n");
			goto out;
		}

		char *partition_name = "misc";

		if (syna_mtdparts_get_info_by_name(mtd, partition_name, &info) == -1) {
			printf("cannot find partition: '%s'\n", partition_name);
			goto out;
		}
		start = (info.start * info.blksz) + 4096;
		return start;
out:
		if (!IS_ERR_OR_NULL(mtd))
			put_mtd_device(mtd);

		return ret;
	}

	return -1;
}

static int write_bootctrl_metadata(void *p_bootctrl)
{
	if (!p_bootctrl) {
		printf("ERROR: invalid bootctrl metadata for write !\n");
		return -1;
	}

	if (IS_ENABLED(CONFIG_SYNA_MISC_IN_MMC)) {
		struct blk_desc *dev_desc;
		struct disk_partition info;
		lbaint_t strat_blk, size_blk;
		int mmc_dev = get_mmc_boot_dev();
		struct mmc *mmc = find_mmc_device(mmc_dev);
		char *partition_name = "misc";

		if (!mmc) {
			printf("invalid mmc device\n");
			return -1;
		}

		dev_desc = blk_get_dev("mmc", mmc_dev);
		if (!dev_desc || dev_desc->type == DEV_TYPE_UNKNOWN) {
			printf("invalid mmc device\n");
			return -1;
		}

		blk_dselect_hwpart(dev_desc, get_mmc_part_by_name(mmc_dev, partition_name));

		if (part_get_info_by_name(dev_desc, partition_name, &info) == -1) {
			printf("cannot find partition: '%s'\n", partition_name);
			return -1;
		}
		strat_blk = info.start + 4096 / dev_desc->blksz;
		size_blk = (sizeof(misc_boot_ctrl_t) + dev_desc->blksz) / dev_desc->blksz;
		blk_dwrite(dev_desc, strat_blk, size_blk, p_bootctrl);

		return 0;
	} else if (IS_ENABLED(CONFIG_SYNA_MISC_IN_MTD)) {
		loff_t start;
		size_t write_len;
		size_t write;
		int ret = -1;
		struct erase_info erase_op = {};
		struct mtd_info *mtd = get_mtd_device(NULL, 0);

		if (IS_ERR_OR_NULL(mtd)) {
			puts("\nno devices available\n");
			goto out;
		}

		start = get_bootslot_offset();
		if (start < 0) {
			printf("Invalid boot slot offset\n");
			goto out;
		}
		write_len = sizeof(misc_boot_ctrl_t);

		erase_op.mtd = mtd;
		erase_op.addr = start & (~(mtd->erasesize - 1));
		erase_op.len = mtd->erasesize;

		ret = mtd_erase(mtd, &erase_op);
		if (ret) {
			printf("%s: erase() failed for block at 0x%llx: %d\n",
			       mtd->name, erase_op.addr, ret);
			goto out;
		}

		ret = mtd_write(mtd, start, write_len, &write, p_bootctrl);
		if (ret || write != write_len) {
			printf("%s: write() failed for block at 0x%llx: %d\n",
			       mtd->name, start, ret);
			goto out;
		}
		ret = 0;

out:
		if (!IS_ERR_OR_NULL(mtd))
			put_mtd_device(mtd);

		return ret;
	}

	return -1;
}

static int get_bootctrl_metadata(void *p_bootctrl)
{
	if (!p_bootctrl) {
		printf("Error: invalid parameter p_bootctrl !\n");
		return -1;
	}

	if (IS_ENABLED(CONFIG_SYNA_MISC_IN_MMC)) {
		struct blk_desc *dev_desc;
		struct disk_partition info;
		lbaint_t strat_blk;
		int mmc_dev = get_mmc_boot_dev();
		struct mmc *mmc = find_mmc_device(mmc_dev);
		char *misc_bootctrl;
		char *partition_name = "misc";

		if (!mmc) {
			printf("invalid mmc device\n");
			return -1;
		}

		dev_desc = blk_get_dev("mmc", mmc_dev);
		if (!dev_desc || dev_desc->type == DEV_TYPE_UNKNOWN) {
			printf("invalid mmc device\n");
			return -1;
		}

		blk_dselect_hwpart(dev_desc, get_mmc_part_by_name(mmc_dev, partition_name));

		if (part_get_info_by_name(dev_desc, partition_name, &info) == -1) {
			printf("cannot find partition: '%s'\n", partition_name);
			return -1;
		}

		misc_bootctrl = (void *)malloc(dev_desc->blksz);
		if (!misc_bootctrl)
			return -ENOMEM;

		strat_blk = info.start + 4096 / dev_desc->blksz;
		blk_dread(dev_desc, strat_blk, 1, misc_bootctrl);
		memcpy(p_bootctrl, (void *)misc_bootctrl, sizeof(misc_boot_ctrl_t));

		free(misc_bootctrl);

		return 0;
	} else if (IS_ENABLED(CONFIG_SYNA_MISC_IN_MTD)) {
		loff_t start;
		int ret = -1;
		struct mtd_info *mtd = get_mtd_device(NULL, 0);
		size_t read;

		if (IS_ERR_OR_NULL(mtd)) {
			puts("\nno devices available\n");
			return 1;
		}

		start = get_bootslot_offset();
		if (start < 0) {
			printf("Invalid boot slot offset\n");
			goto out;
		}

		ret = mtd_read(mtd, start, sizeof(misc_boot_ctrl_t), &read, p_bootctrl);

		if ((ret && ret != -EUCLEAN) || read != sizeof(misc_boot_ctrl_t)) {
			printf("%s: read() failed for block at 0x%llx: %d\n",
			       mtd->name, start, ret);
			goto out;
		}

		ret = 0;

out:
		if (!IS_ERR_OR_NULL(mtd))
			put_mtd_device(mtd);

		return ret;
	}

	return -1;
}

static int init_bootctrl(misc_boot_ctrl_t *p_bootctrl, int default_slot)
{
	if (default_slot > 1) {
		printf("invalid default slot number for bootctrl !\n");
		return -1;
	}

	memset((void *)p_bootctrl, 0, sizeof(misc_boot_ctrl_t));

	p_bootctrl->slot_info[default_slot].priority		    = 8;
	p_bootctrl->slot_info[default_slot].tries_remaining	= 2;
	p_bootctrl->slot_info[default_slot].successful_boot	= 0;

	p_bootctrl->slot_info[1 - default_slot].priority		    = 3;
	p_bootctrl->slot_info[1 - default_slot].tries_remaining	= 2;
	p_bootctrl->slot_info[1 - default_slot].successful_boot	= 0;

	p_bootctrl->version	= MISC_BOOT_CONTROL_VERSION;
	p_bootctrl->magic	= BOOTCTRL_MAGIC;

	if (write_bootctrl_metadata(p_bootctrl)) {
		printf("Error: fail to write misc bootctrl metadata !\n");
		return -1;
	}

	return 0;
}

int get_current_slot(void)
{
	int bootab_sel = BOOTSEL_INVALID;
	misc_boot_ctrl_t bctrl;

	if (get_bootctrl_metadata((void *)&bctrl)) {
		printf("Error: fail to get bootctrl.metadata !\n");
		return get_boot_slot();
	}

	if (is_valid_bootctrl((void *)&bctrl)) {
		if (slot_is_bootable((void *)&bctrl.slot_info[0]) &&
		    slot_is_bootable((void *)&bctrl.slot_info[1])) {
			if (bctrl.slot_info[0].priority != bctrl.slot_info[1].priority)
				bootab_sel =
					(bctrl.slot_info[0].priority -
					 bctrl.slot_info[1].priority) > 0 ?
					BOOTSEL_A : BOOTSEL_B;
			else if (bctrl.slot_info[0].successful_boot !=
				 bctrl.slot_info[1].successful_boot)
				bootab_sel =
					(bctrl.slot_info[0].successful_boot -
					 bctrl.slot_info[1].successful_boot) > 0 ?
					BOOTSEL_A : BOOTSEL_B;
			else if (bctrl.slot_info[0].tries_remaining !=
				 bctrl.slot_info[1].tries_remaining)
				bootab_sel =
					(bctrl.slot_info[0].tries_remaining -
					 bctrl.slot_info[1].tries_remaining) > 0 ?
					BOOTSEL_A : BOOTSEL_B;
			else
				bootab_sel = BOOTSEL_DEFAULT;
		} else if (slot_is_bootable((void *)&bctrl.slot_info[0])) {
			bootab_sel = BOOTSEL_A;
		} else if (slot_is_bootable((void *)&bctrl.slot_info[1])) {
			bootab_sel = BOOTSEL_B;
		} else {
			/* No bootable slots! */
			printf("No bootable slots found !!!\n");
			bootab_sel = BOOTSEL_INVALID;
			goto out;
		}
	} else {
		printf("invalid bootctrl, Magic:0x%x,Ver:0x%x.\n", bctrl.magic, bctrl.version);
		if (!init_bootctrl((void *)&bctrl, BOOTSEL_DEFAULT)) {
			printf("No valid metadata for bootctrl,initialize to default slot %d !\n",
			       BOOTSEL_DEFAULT);
			bootab_sel = BOOTSEL_DEFAULT;
		}
	}

	debug("Slot index=%d got !\n", bootab_sel);

out:
	return bootab_sel;
}

bool set_active_slot(int slot_index)
{
	misc_boot_ctrl_t bctrl;
	misc_slot_metadata_t *slotp = NULL;

	if ((unsigned int)slot_index > 0x1) {
		printf("invalid slot number for bootctrl !\n");
		goto error;
	}

	if (get_bootctrl_metadata((void *)&bctrl)) {
		printf("Error: fail to get bootctrl.metadata !\n");
		goto error;
	}

	if (is_valid_bootctrl((void *)&bctrl)) {
		slotp = &bctrl.slot_info[slot_index];
		slotp->successful_boot = 0;
		slotp->priority = 15;
		slotp->tries_remaining = 2;

		slotp = &bctrl.slot_info[1 - slot_index];
		if (slotp->priority >= 15)
			slotp->priority = 14;
		if (write_bootctrl_metadata((void *)&bctrl)) {
			printf("Fail to write bootctrl metadata !\n");
			goto error;
		}
	} else {
		printf("invalid bootctrl, Magic:0x%x,Ver:0x%x.\n", bctrl.magic, bctrl.version);
		printf("No valid metadata for bootctrl, initialize to default slot %d !\n",
		       slot_index);
		if (init_bootctrl((void *)&bctrl, slot_index))
			goto error;
	}

	return (bool)1;

error:
	printf("Fail to set slot %d active !\n", slot_index);
	return (bool)0;
}

int try_abmode(int abmode_sel)
{
	/* ... and decrement tries remaining, if applicable. */
	misc_boot_ctrl_t bctrl;

	memset((void *)&bctrl, 0, sizeof(misc_boot_ctrl_t));
	if (get_bootctrl_metadata((void *)&bctrl)) {
		printf("Error: fail to get bootctrl.metadata !\n");
		return 1;
	}

	if (is_valid_bootctrl((void *)&bctrl) && bctrl.slot_info[abmode_sel].tries_remaining > 0) {
		bctrl.slot_info[abmode_sel].tries_remaining -= 1;
		write_bootctrl_metadata((void *)&bctrl);
		return 0;
	} else if (is_valid_bootctrl((void *)&bctrl)) {
		bctrl.slot_info[abmode_sel].priority -= 2;
		write_bootctrl_metadata((void *)&bctrl);
		return -1;
	}

	return 1;
}

int append_bootargs(const char *args)
{
	int len = 0;
	char *bootargs = env_get("bootargs");

	if (bootargs)
		len += strlen(bootargs);

	len += strlen(args) + (len ? 1 : 0); /* +1 for extra space */

	char *newbootargs = malloc(len + 1); /* +1 for the '\0' */

	if (!newbootargs) {
		printf("Error: malloc failed!\n");
		return -ENOMEM;
	}
	*newbootargs = '\0'; /* set to Null in case no components below are present */

	if (bootargs)
		strcpy(newbootargs, bootargs);

	if (*newbootargs) /* If there is something in newbootargs, a space is needed */
		strcat(newbootargs, " ");
	strcat(newbootargs, args);

	env_set("bootargs", newbootargs);
	free(newbootargs);

	return 0;
}

enum android_boot_mode android_read_bootmode(void)
{
	return _boot_mode;
}

void android_write_bootmode(enum android_boot_mode bootmode)
{
	_boot_mode = bootmode;
}

int android_check_bootflow(void)
{
	if (IS_ENABLED(CONFIG_CMD_ABOOTIMG)) {
		char cmd[128], command[BCB_FIELD_COMMAND_SZ];
		int ret = -1;
		char newbootargs[128] = {0};
		struct blk_desc *desc;
		struct disk_partition misc;
		int mmc_dev = get_mmc_active_dev();
		struct mmc *mmc = find_mmc_device(mmc_dev);

		if (!mmc) {
			printf("invalid mmc device\n");
			return ret;
		}

		desc = blk_get_dev("mmc", mmc_dev);
		if (!desc || desc->type == DEV_TYPE_UNKNOWN) {
			printf("invalid mmc device\n");
			return ret;
		}

		/*
		 * bcb_find_partition_and_load() will print errors to stdout
		 * if BCB_PART_NAME is not found. To avoid that, check if the
		 * partition exists first.
		 */
		ret = part_get_info_by_name(desc, BCB_PART_NAME, &misc);
		if (ret < 0)
			return ret;

		ret = bcb_find_partition_and_load("mmc", desc->devnum, BCB_PART_NAME);
		if (ret < 0)
			return ret;

		ret = bcb_get(BCB_FIELD_COMMAND, command, sizeof(command));
		if (ret < 0)
			return ret;

		if (!strcmp("bootonce-bootloader", command)) {
			env_set("android_boot_mode", "bootloader");
			android_write_bootmode(ANDROID_BOOT_MODE_BOOTLOADER);
			printf("boot mode:%s\n", "fastboot");
		} else if (!strcmp("boot-fastboot", command)) {
			env_set("android_boot_mode", "recovery");
			android_write_bootmode(ANDROID_BOOT_MODE_RECOVERY);
			printf("boot mode:%s\n", "fastbootd");
		} else if (!strcmp("boot-recovery", command)) {
			env_set("android_boot_mode", "recovery");
			android_write_bootmode(ANDROID_BOOT_MODE_RECOVERY);
			printf("boot mode:%s\n", "recovery");
		} else if (!strcmp("boot-quiescent", command)) {
			env_set("android_boot_mode", "quiescent");
			android_write_bootmode(ANDROID_BOOT_MODE_QUIESCENT);
			printf("boot mode:%s\n", "quiescent");
			sprintf(newbootargs, "androidboot.quiescent=1");
			ret = append_bootargs(newbootargs);
			if (ret)
				return ret;
		} else {
			env_set_hex("android_boot_mode", ANDROID_BOOT_MODE_NORMAL);
			android_write_bootmode(ANDROID_BOOT_MODE_NORMAL);
			printf("boot mode:%s\n", "normal");
		}

		sprintf(newbootargs, "androidboot.bootloader=%s", PLAIN_VERSION);
		ret = append_bootargs(newbootargs);
		if (ret)
			return ret;

		if (android_read_bootmode() == ANDROID_BOOT_MODE_NORMAL ||
		    android_read_bootmode() == ANDROID_BOOT_MODE_QUIESCENT) {
			sprintf(newbootargs, "androidboot.force_normal_boot=1");
			ret = append_bootargs(newbootargs);
			if (ret)
				return ret;
		}

		if (android_read_bootmode() == ANDROID_BOOT_MODE_BOOTLOADER ||
		    android_read_bootmode() == ANDROID_BOOT_MODE_QUIESCENT ||
		    android_read_bootmode() == ANDROID_BOOT_MODE_RECOVERY) {
			/* Clear BCB */
			memset(command, 0, sizeof(command));
			ret = bcb_set(BCB_FIELD_COMMAND, command);
			if (ret < 0)
				return ret;
			ret = bcb_store();
			if (ret < 0)
				return ret;
		}

		if (android_read_bootmode() == ANDROID_BOOT_MODE_BOOTLOADER) {
			sprintf(cmd, "fastboot usb 0");
			while (1)
				if (run_command(cmd, 0))
					run_command("reset", 0);
		}

		return ret;
	}

	return 0;
}

static struct part_driver *f_part_driver_lookup_type(struct blk_desc *dev_desc)
{
	struct part_driver *drv =
		ll_entry_start(struct part_driver, part_driver);
	const int n_ents = ll_entry_count(struct part_driver, part_driver);
	struct part_driver *entry;

	if (dev_desc->part_type == PART_TYPE_UNKNOWN) {
		for (entry = drv; entry != drv + n_ents; entry++) {
			int ret;

			ret = entry->test(dev_desc);
			if (!ret) {
				dev_desc->part_type = entry->part_type;
				return entry;
			}
		}
	} else {
		for (entry = drv; entry != drv + n_ents; entry++) {
			if (dev_desc->part_type == entry->part_type)
				return entry;
		}
	}

	/* Not found */
	return NULL;
}

static int f_part_get_info_by_name(struct blk_desc *dev_desc, const char *name,
				   struct disk_partition *info)
{
	struct part_driver *part_drv;
	int ret;
	int i;

	part_drv = f_part_driver_lookup_type(dev_desc);
	if (!part_drv)
		return -1;
	for (i = 1; i < part_drv->max_entries; i++) {
		ret = part_drv->get_info(dev_desc, i, info);
		if (ret != 0) {
			/* no more entries in table */
			break;
		}
		if (strcmp(name, (const char *)info->name) == 0) {
			/* matched */
			return i;
		}
	}

	return -1;
}

static int f_part_get_info_by_name_or_alias(struct blk_desc *dev_desc,
					    const char *name, struct disk_partition *info)
{
	int ret;

	ret = f_part_get_info_by_name(dev_desc, name, info);
	if (ret < 0) {
		/* strlen("fastboot_partition_alias_") + 32(part_name) + 1 */
		char env_alias_name[25 + 32 + 1];
		char *aliased_part_name;

		/* check for alias */
		strcpy(env_alias_name, "fastboot_partition_alias_");
		strncat(env_alias_name, name, 32);
		aliased_part_name = env_get(env_alias_name);
		if (aliased_part_name)
			ret = f_part_get_info_by_name(dev_desc,
						      aliased_part_name, info);
	}
	return ret;
}

static void read_raw_image_from_offset(struct blk_desc *dev_desc, struct disk_partition *info,
				       const char *part_name, void *buffer,
		unsigned int read_bytes, unsigned int offset)
{
	lbaint_t blkcnt;
	lbaint_t blks;
	lbaint_t start;

	/* determine number of blocks to write */
	blkcnt = ((read_bytes + (info->blksz - 1)) & ~(info->blksz - 1));
	blkcnt = lldiv(blkcnt, info->blksz);

	start = info->start;

	if (offset % info->blksz) {
		printf("offset should be aligned with block size\n");
		return;
	}

	start += (offset / (info->blksz));

	if (blkcnt > info->size) {
		printf("too large for partition: '%s'\n", part_name);
		return;
	}

	blks = blk_dread(dev_desc, start, blkcnt, buffer);
	if (blks != blkcnt) {
		printf("failed reading to device %d\n", dev_desc->devnum);
		return;
	}
}

int f_mmc_get_part_info(int mmc_dev, const char *part_name,
			struct disk_partition *part_info)
{
	struct blk_desc *dev_desc = blk_get_dev("mmc", mmc_dev);
	int part = 0;

	if (!dev_desc) {
		printf("block device not found");
		return -ENOENT;
	}

	if (!part_name || !part_info) {
		printf("parameter error");
		return -ENOENT;
	}

	part = get_mmc_part_by_name(mmc_dev, part_name);
	blk_dselect_hwpart(dev_desc, part);

	if (part == 1 || part == 2) {
		part_info->start = 0;
		part_info->size = dev_desc->lba;
		part_info->blksz = dev_desc->blksz;
		return 0;
	} else {
		return f_part_get_info_by_name_or_alias(dev_desc, part_name, part_info);
	}
}

int f_mmc_get_part_index(int mmc_dev, const char *part_name)
{
	struct disk_partition part_info;

	return f_mmc_get_part_info(mmc_dev, part_name, &part_info);
}

int f_mmc_save_part_table(int mmc_dev)
{
	struct part_driver *part_drv = NULL;
	int i = 0, j = 0, k = 0, ret = 0;
	struct blk_desc *dev_desc = blk_get_dev("mmc", mmc_dev);

	if (!dev_desc) {
		printf("block device not found");
		return -ENOENT;
	}

	part_drv = f_part_driver_lookup_type(dev_desc);
	if (!part_drv)
		return -1;

	emmc_part_table = (void *)malloc(MAX_GPT_ENTRY * sizeof(struct emmc_part));
	if (!emmc_part_table)
		return -ENOMEM;

	if (blk_dselect_hwpart(dev_desc, 0)) /* UDA */
		return -ENOENT;

	for (j = 1; j < part_drv->max_entries && i < MAX_GPT_ENTRY; i++, j++) {
		emmc_part_table[i].hwpart = 0;
		emmc_part_table[i].part = j;
		ret = part_drv->get_info(dev_desc, j, &emmc_part_table[i].info);
		if (ret != 0) {
			/* no more entries in table */
			break;
		}
	}

	for (k = 4; k < 8; k++) {
		if (blk_dselect_hwpart(dev_desc, k)) /* GPPn */
			break;

		for (j = 1; j < part_drv->max_entries && i < MAX_GPT_ENTRY; i++, j++) {
			emmc_part_table[i].hwpart = k;
			emmc_part_table[i].part = j;
			ret = part_drv->get_info(dev_desc, j, &emmc_part_table[i].info);
			if (ret != 0) {
				/* no more entries in table */
				break;
			}
		}
	}

	if (i == MAX_GPT_ENTRY)
		return -EINVAL;

	return 0;
}

int f_mmc_get_hwpart_from_table(const char *part_name)
{
	int i;

	if (!emmc_part_table)
		return -EINVAL;

	for (i = 0; i < MAX_GPT_ENTRY; i++)
		if (strcmp(part_name, (const char *)&emmc_part_table[i].info.name) == 0)
			return emmc_part_table[i].hwpart;

	return -EINVAL;
}

int f_mmc_get_part_from_table(const char *part_name)
{
	int i;

	if (!emmc_part_table)
		return -EINVAL;

	for (i = 0; i < MAX_GPT_ENTRY; i++)
		if (strcmp(part_name, (const char *)&emmc_part_table[i].info.name) == 0)
			return emmc_part_table[i].part;

	return -EINVAL;
}

void fb_mmc_flash_read_from_offset(const char *cmd, void *read_buffer,
				   unsigned int read_bytes, unsigned int offset)
{
	struct blk_desc *dev_desc;
	struct disk_partition info;
	int mmc_dev = get_mmc_active_dev();
	struct mmc *mmc = find_mmc_device(mmc_dev);

	if (!mmc) {
		printf("invalid mmc device\n");
		return;
	}

	dev_desc = blk_get_dev("mmc", mmc_dev);
	if (!dev_desc || dev_desc->type == DEV_TYPE_UNKNOWN) {
		printf("invalid mmc device\n");
		return;
	}
	if (f_mmc_get_part_info(mmc_dev, cmd, &info) < 0) {
		printf("cannot find partition: '%s'\n", cmd);
		return;
	}

	read_raw_image_from_offset(dev_desc, &info, cmd, read_buffer, read_bytes, offset);
}

void fb_mmc_flash_read(const char *cmd, void *read_buffer,
		       unsigned int read_bytes)
{
	fb_mmc_flash_read_from_offset(cmd, read_buffer, read_bytes, 0);
}

#if IS_ENABLED(CONFIG_SPI_FLASH_MTD)
static struct spi_flash *flash;

struct mtd_info *fb_spi_setup_mtd_dev(void)
{
	struct udevice *new, *bus_dev;
	char mtdids_buf[64];
	int ret;

	if (flash)
		return &flash->mtd;

	ret = spi_find_bus_and_cs(CONFIG_SF_DEFAULT_BUS, CONFIG_SF_DEFAULT_CS, &bus_dev, &new);
	if (!ret)
		device_remove(new, DM_REMOVE_NORMAL);

	ret = spi_flash_probe_bus_cs(CONFIG_SF_DEFAULT_BUS, CONFIG_SF_DEFAULT_CS, &new);
	if (ret) {
		printf("Failed to initialize SPI flash at %u:%u (error %d)\n",
		       CONFIG_SF_DEFAULT_BUS, CONFIG_SF_DEFAULT_CS, ret);
		return NULL;
	}

	flash = dev_get_uclass_priv(new);

	if (flash) {
		snprintf(mtdids_buf, sizeof(mtdids_buf), "%s=%s", flash->mtd.name, flash->mtd.name);
		env_set("mtdids", mtdids_buf);
		return &flash->mtd;
	}

	return NULL;
}
#endif

#if IS_ENABLED(CONFIG_MTD_SPI_NAND) && IS_ENABLED(CONFIG_NAND_RANDOMIZER)
#define SZ_RANDOMIZER_BUFF 4096
#define SZ_MAX_PAGE 8192

u8 random_buf[SZ_MAX_PAGE];
u8 tmp_buff[SZ_MAX_PAGE];
unsigned char randomizer_buff[SZ_RANDOMIZER_BUFF];

static bool is_nand_block_randomized(struct mtd_info *mtd, u32 addr)
{
	return addr / mtd->erasesize >=
		(get_subimg_blks(0) + get_subimg_blks(1));
}

static int syna_spinand_sw_randomizer_read_cb(struct mtd_info *mtd, loff_t from,
					      size_t len, size_t *retlen, u_char *buf)
{
	int ret;
	size_t done = 0;
	size_t copy_len;
	loff_t page_addr;
	u32 page;
	u32 page_off;
	bool randomized_block;

	*retlen = 0;
	if (!len)
		return 0;

	while (done < len) {
		page     = from / mtd->writesize;
		page_off = from % mtd->writesize;
		page_addr = (loff_t)page * mtd->writesize;

		copy_len = mtd->writesize - page_off;
		if (copy_len > (len - done))
			copy_len = len - done;

		struct mtd_oob_ops ops = {
			.mode   = MTD_OPS_PLACE_OOB,
			.len    = mtd->writesize,
			.datbuf = random_buf,
		};

		ret = mtd_read_oob(mtd, page_addr, &ops);
		if (ret)
			return ret;
		if (ops.retlen != mtd->writesize)
			return -EIO;

		randomized_block = is_nand_block_randomized(mtd, page_addr);
		if (randomized_block &&
		    memchr_inv(random_buf, 0xFF, mtd->writesize)) {
			u32 out_len;

			out_len =
			mv_nand_randomizer_randomize_page(page * mtd->writesize,
							  random_buf, NULL, random_buf,
							  NULL);

			if (out_len != mtd->writesize)
				return -EIO;
		}
		memcpy(buf + done, random_buf + page_off, copy_len);

		from += copy_len;
		done += copy_len;
		*retlen = done;
	}

	return 0;
}

static int syna_spinand_sw_randomizer_write_cb(struct mtd_info *mtd, loff_t to,
					       size_t len, size_t *retlen,
					       const u_char *buf)
{
	int ret;
	size_t done = 0;
	u32 page;
	loff_t page_addr;
	size_t copy_len;
	u32 page_off;

	*retlen = 0;
	if (!len)
		return 0;

	while (done < len) {
		page      = to / mtd->writesize;
		page_off  = to % mtd->writesize;
		page_addr = (loff_t)page * mtd->writesize;

		copy_len = mtd->writesize - page_off;
		if (copy_len > (len - done))
			copy_len = len - done;

		struct mtd_oob_ops rops = {
			.mode   = MTD_OPS_PLACE_OOB,
			.len    = mtd->writesize,
			.datbuf = random_buf,
		};

		ret = mtd_read_oob(mtd, page_addr, &rops);
		if (ret)
			return ret;
		if (rops.retlen != mtd->writesize)
			return -EIO;

		memcpy(random_buf + page_off, buf + done, copy_len);

		if (is_nand_block_randomized(mtd, page_addr)) {
			u32 out_len;

			out_len =
			mv_nand_randomizer_randomize_page(page_addr,
							  random_buf, NULL, tmp_buff, NULL);

			if (out_len != mtd->writesize)
				return -EIO;
		} else {
			memcpy(tmp_buff, random_buf, mtd->writesize);
		}

		struct mtd_oob_ops wops = {
			.mode   = MTD_OPS_PLACE_OOB,
			.len    = mtd->writesize,
			.datbuf = tmp_buff,
		};

		ret = mtd_write_oob(mtd, page_addr, &wops);
		if (ret)
			return ret;
		if (wops.retlen != mtd->writesize)
			return -EIO;

		to   += copy_len;
		done += copy_len;
		*retlen = done;
	}

	return 0;
}
#endif

#if IS_ENABLED(CONFIG_MTD_RAW_NAND)
static void syna_nand_fixup_boot_bbt(struct mtd_info *mtd)
{
	struct nand_chip *chip = mtd_to_nand(mtd);
	u32 nblks;
	u32 blk;

	/* Force the (lazy) table build first, then fix it up. */
	mtd_block_isbad(mtd, 0);

	if (!chip->bbt)
		return;

	nblks = 1 + 8 * (CONFIG_NAND_BOOT_PARTITION_SIZE / mtd->erasesize);
	for (blk = 0; blk < nblks; blk++)
		chip->bbt[blk >> 2] &= ~(0x03u << ((blk & 0x03) * 2));
}
#endif

#if IS_ENABLED(CONFIG_MTD_RAW_NAND) || IS_ENABLED(CONFIG_MTD_SPI_NAND)
static struct mtd_info *syna_nand_mtd;

struct mtd_info *syna_nand_init(void)
{
	struct mtd_info *mtd;

	if (syna_nand_mtd)
		return syna_nand_mtd;

	mtd_probe_devices();

	mtd_for_each_device(mtd) {
		if (!mtd_is_partition(mtd) && mtd_type_is_nand(mtd)) {
			syna_nand_mtd = mtd;
			break;
		}
	}

	if (!syna_nand_mtd) {
		printf("%s: No NAND MTD device found\n", __func__);
		return NULL;
	}

#if IS_ENABLED(CONFIG_MTD_RAW_NAND) && IS_ENABLED(CONFIG_NAND_CADENCE)
		struct nand_chip *chip = mtd_to_nand(syna_nand_mtd);

		chip->bbt_options |= NAND_BBT_SCAN2NDPAGE;
		syna_nand_fixup_boot_bbt(syna_nand_mtd);
#elif IS_ENABLED(CONFIG_MTD_SPI_NAND) && IS_ENABLED(CONFIG_NAND_RANDOMIZER)
		mv_nand_randomizer_init(mtd->erasesize, mtd->writesize,
					mtd->oobsize, randomizer_buff,
					SZ_RANDOMIZER_BUFF);
		mtd->_read = syna_spinand_sw_randomizer_read_cb;
		mtd->_write = syna_spinand_sw_randomizer_write_cb;
#endif

	return syna_nand_mtd;
}
#endif

static int do_bootslot(struct cmd_tbl *cmdtp, int flag, int argc, char * const argv[])
{
	int ab_mode;

	if (argc == 1)
		return -1;

	if (strcmp(argv[1], "get") == 0) {
		ab_mode = get_current_slot();
		if (ab_mode != BOOTSEL_A && ab_mode != BOOTSEL_B)
			printf("No bootable slots found\n");
		else
			printf("Active boot slot is %s\n", ab_mode ? "b" : "a");

		return 0;
	}

	if (strcmp(argv[1], "set") == 0) {
		if (argv[2][0] == 'a')
			ab_mode = BOOTSEL_A;
		else if (argv[2][0] == 'b')
			ab_mode = BOOTSEL_B;
		else
			return -1;

		set_active_slot(ab_mode);
		return 0;
	}

	return -1;
}

U_BOOT_CMD(bootslot, 3, 0, do_bootslot,
	   "get/set active Linux boot slot(a/b) in emmc\n",
	   "Examples:\n"
	   "\tbootslot get\n"
	   "\tbootslot set a\n"
);

static int mount_ubifs(const char *pt)
{
	char cmd[128];
	static char last_pt_ubifs[16];

	if (strcmp(pt, last_pt_ubifs) == 0)
		return 0;

	snprintf(cmd, sizeof(cmd), "ubi part %s", pt);
	if (run_command(cmd, 0))
		return -1;

	if (run_command("ubifsmount ubi0", 0))
		return -1;

	strcpy(last_pt_ubifs, pt);
	return 0;
}

static int load_image_from_ubifs(const char *file, void *read_buffer,
				 u32 read_bytes)
{
	char cmd[128];

	snprintf(cmd, sizeof(cmd), "ubifsload 0x%lx %s %x",
		 (uintptr_t)read_buffer, file, read_bytes);
	if (run_command(cmd, 0))
		return -1;

	return 0;
}

int syna_nand_image_read(const char *cmd, void *read_buffer, u32 read_bytes)
{
	const char *pt_ubifs = NULL;
	int ret = -1;

	if ((strcmp(cmd, KERNEL_A_NAME) == 0) || (strcmp(cmd, KERNEL_B_NAME) == 0)) {
		pt_ubifs = strcmp(cmd, KERNEL_A_NAME) == 0 ? ROOTFS_A : ROOTFS_B;
		if (mount_ubifs(pt_ubifs) == 0) {
			ret = load_image_from_ubifs(KERNEL_UBIFS_NAME,
						    read_buffer, read_bytes);
		} else {
			printf("Mount %s fail\n", pt_ubifs);
			run_command("reset", 0);
		}
	} else {
		printf("Unknown image name %s\n", cmd);
		run_command("reset", 0);
	}

	return ret;
}
