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

#include <linux/delay.h>
#include <asm/io.h>
#include <linux/kconfig.h>
#include <mtd.h>
#include "Galois_memmap.h"
#include "global.h"
#include "mem_init.h"

#ifdef CONFIG_SYNA_RESCUE_MODE
#include <asm/gpio.h>
#include <command.h>
#define GPIO_RESCUE_SET     48   // GPIO39 / PortB16
#define GPIO_RESCUE_DETECT  47   // GPIO38 / PortB15
#endif

#if defined(CONFIG_SYNA_SPI_UBOOT) || defined(CONFIG_SYNA_USB_UBOOT)
static void init_clock(void)
{
	writel(0x00000008, 0xF7EA0710);
	writel(0x00000012, 0xF7922000);
	writel(0x00000013, 0xF7922000);
	writel(0x00000000, 0xF7922008);
	writel(0x00000032, 0xF792200C);
	writel(0x00000000, 0xF7922010);
	writel(0x00000000, 0xF7922004);
	writel(0x0000001B, 0xF7922000);
	writel(0x00000001, 0xF7922014);
	writel(0x00000002, 0xF7922018);
	writel(0x0000001A, 0xF7922000);
	writel(0x00000018, 0xF7922000);
	writel(0x00000000, 0xF7EA0710);
	writel(0x00000001, 0xF7EA0710);
	writel(0x00000012, 0xF7EA0200);
	writel(0x00000013, 0xF7EA0200);
	writel(0x00000000, 0xF7EA0208);
	writel(0x00000017, 0xF7EA020C);
	writel(0x00000000, 0xF7EA0210);
	writel(0x00000000, 0xF7EA0204);
	writel(0x0000001B, 0xF7EA0200);
	writel(0x00000001, 0xF7EA0214);
	writel(0x00000002, 0xF7EA0218);
	writel(0x0000001A, 0xF7EA0200);
	writel(0x00000018, 0xF7EA0200);
	writel(0x00000000, 0xF7EA0710);
	writel(0x00000002, 0xF7EA0710);
	writel(0x00000012, 0xF7EA0220);
	writel(0x00000013, 0xF7EA0220);
	writel(0x00000000, 0xF7EA0228);
	writel(0x00000013, 0xF7EA022C);
	writel(0x00000000, 0xF7EA0230);
	writel(0x00000000, 0xF7EA0224);
	writel(0x0000001B, 0xF7EA0220);
	writel(0x00000000, 0xF7EA0234);
	writel(0x00000004, 0xF7EA0238);
	writel(0x0000001A, 0xF7EA0220);
	writel(0x00000018, 0xF7EA0220);
	writel(0x00000000, 0xF7EA0710);
	writel(0x000002A9, 0xF7EA0720);
	writel(0x000002A9, 0xF7EA0720);
	writel(0x000002A3, 0xF7EA0720);
	writel(0x000002B3, 0xF7EA0720);
	writel(0x00000293, 0xF7EA0720);
	writel(0x000002A9, 0xF7EA0724);
	writel(0x000002A9, 0xF7EA0724);
	writel(0x000002A3, 0xF7EA0724);
	writel(0x000002B3, 0xF7EA0724);
	writel(0x000000B3, 0xF7EA0724);
	writel(0x000002A9, 0xF7EA0728);
	writel(0x000002A9, 0xF7EA0728);
	writel(0x000002A1, 0xF7EA0728);
	writel(0x000002A1, 0xF7EA0728);
	writel(0x000001A1, 0xF7EA0728);
	writel(0x000002A9, 0xF7EA072C);
	writel(0x000002A9, 0xF7EA072C);
	writel(0x000002A1, 0xF7EA072C);
	writel(0x000002A1, 0xF7EA072C);
	writel(0x000001A1, 0xF7EA072C);
	writel(0x000002A9, 0xF7EA0730);
	writel(0x000002A9, 0xF7EA0730);
	writel(0x000002A1, 0xF7EA0730);
	writel(0x000002A1, 0xF7EA0730);
	writel(0x000001A1, 0xF7EA0730);
	writel(0x000002A9, 0xF7EA0768);
	writel(0x000002A9, 0xF7EA0768);
	writel(0x000002A1, 0xF7EA0768);
	writel(0x000002A1, 0xF7EA0768);
	writel(0x000002E1, 0xF7EA0768);
	writel(0x000002A9, 0xF7EA076C);
	writel(0x000002A9, 0xF7EA076C);
	writel(0x000002A1, 0xF7EA076C);
	writel(0x000002A1, 0xF7EA076C);
	writel(0x000002E1, 0xF7EA076C);
	writel(0x000002A9, 0xF7EA0770);
	writel(0x000002A9, 0xF7EA0770);
	writel(0x000002A7, 0xF7EA0770);
	writel(0x000002B7, 0xF7EA0770);
	writel(0x00000137, 0xF7EA0770);
	writel(0x000002A9, 0xF7EA0778);
	writel(0x000002A9, 0xF7EA0778);
	writel(0x000002A9, 0xF7EA0778);
	writel(0x000002B9, 0xF7EA0778);
	writel(0x00000299, 0xF7EA0778);
	writel(0x000002A9, 0xF7EA077C);
	writel(0x000002A9, 0xF7EA077C);
	writel(0x000002A1, 0xF7EA077C);
	writel(0x000002A1, 0xF7EA077C);
	writel(0x000002E1, 0xF7EA077C);
	writel(0x000002A9, 0xF7EA0780);
	writel(0x000002A9, 0xF7EA0780);
	writel(0x000002A1, 0xF7EA0780);
	writel(0x000002A1, 0xF7EA0780);
	writel(0x000002E1, 0xF7EA0780);
	writel(0x000002A9, 0xF7EA0784);
	writel(0x000002A9, 0xF7EA0784);
	writel(0x000002A1, 0xF7EA0784);
	writel(0x000002A1, 0xF7EA0784);
	writel(0x000001A1, 0xF7EA0784);
	writel(0x000002A9, 0xF7EA0788);
	writel(0x000002A9, 0xF7EA0788);
	writel(0x000002A3, 0xF7EA0788);
	writel(0x000002B3, 0xF7EA0788);
	writel(0x00000293, 0xF7EA0788);
	writel(0x000002A9, 0xF7EA078C);
	writel(0x000002A9, 0xF7EA078C);
	writel(0x000002A1, 0xF7EA078C);
	writel(0x000002A1, 0xF7EA078C);
	writel(0x000000A1, 0xF7EA078C);
	writel(0x000002A9, 0xF7EA0790);
	writel(0x000002A9, 0xF7EA0790);
	writel(0x000002A1, 0xF7EA0790);
	writel(0x000002A1, 0xF7EA0790);
	writel(0x000000A1, 0xF7EA0790);
	writel(0x000002A9, 0xF7EA0794);
	writel(0x000002A9, 0xF7EA0794);
	writel(0x000002A1, 0xF7EA0794);
	writel(0x000002A1, 0xF7EA0794);
	writel(0x000002E1, 0xF7EA0794);
	writel(0x000002A9, 0xF7EA0798);
	writel(0x000002A9, 0xF7EA0798);
	writel(0x000002A1, 0xF7EA0798);
	writel(0x000002A1, 0xF7EA0798);
	writel(0x000002E1, 0xF7EA0798);
	writel(0x000002A9, 0xF7EA079C);
	writel(0x000002A9, 0xF7EA079C);
	writel(0x000002A1, 0xF7EA079C);
	writel(0x000002A1, 0xF7EA079C);
	writel(0x000001A1, 0xF7EA079C);
	writel(0x000002A9, 0xF7EA07A0);
	writel(0x000002A9, 0xF7EA07A0);
	writel(0x000002A1, 0xF7EA07A0);
	writel(0x000002A1, 0xF7EA07A0);
	writel(0x000000A1, 0xF7EA07A0);
	writel(0x000002A9, 0xF7EA07A4);
	writel(0x000002A9, 0xF7EA07A4);
	writel(0x000002A1, 0xF7EA07A4);
	writel(0x000002A1, 0xF7EA07A4);
	writel(0x000000A1, 0xF7EA07A4);
}
#endif

static void set_drive_strength(void)
{
	u32 offset, val, drv, ds_mask;

	for (offset = RA_Gbl_TW0_SCLCntl; offset <= RA_Gbl_I2S3_DICntl; offset += 4) {
		switch (offset) {
		case RA_Gbl_TW0_SCLCntl ... RA_Gbl_TW1_SDACntl:
		case RA_Gbl_TW2_SCLCntl ... RA_Gbl_TW2_SDACntl:
		case RA_Gbl_SPI1_SS2nCntl:
			drv = 0x7;
			ds_mask = 0xf;
			break;
		case RA_Gbl_SPI1_SS0nCntl ... RA_Gbl_SPI1_SS1nCntl:
		case RA_Gbl_SPI1_SS3nCntl ... RA_Gbl_SPI1_SCLKCntl:
			drv = 0x7;
			ds_mask = 0x7;
			break;
		case RA_Gbl_GPIO_A0Cntl ... RA_Gbl_GPIO_A1Cntl:
		case RA_Gbl_RGMII_CLK_OUTCntl ... RA_Gbl_RGMIIRXCTLCntl:
			drv = 0x6;
			ds_mask = 0x7;
			break;
		default:
			continue;
		}

		val = readl((long)(MEMMAP_CHIP_CTRL_REG_BASE + offset));
		val = (val & ~ds_mask) | drv;
		writel(val, (long)(MEMMAP_CHIP_CTRL_REG_BASE + offset));
	}
}

static void tw_init_mdio(void)
{
	u32 value;

	/* set to RGMII MDIO */
	value = readl(MEMMAP_CHIP_CTRL_REG_BASE + RA_Gbl_PERIF + RA_PERIF_TW_PORT_CTRL);
	value &=  ~(1 << LSb32PERIF_TW_PORT_CTRL_RGMII_MDIO_SEL);
	writel(value, MEMMAP_CHIP_CTRL_REG_BASE + RA_Gbl_PERIF + RA_PERIF_TW_PORT_CTRL);
	udelay(1);
}

#ifdef CONFIG_SYNA_RESCUE_MODE
static void setup_rescue_mode_gpio(void)
{
	gpio_request(GPIO_RESCUE_SET, "SET");
	gpio_direction_output(GPIO_RESCUE_SET, 1);

	gpio_request(GPIO_RESCUE_DETECT, "DETECT");
	gpio_direction_input(GPIO_RESCUE_DETECT);
}

static void rescue_trigger_detect(void)
{
	// Clear detect pin to 0 briefly before reading input
	gpio_direction_output(GPIO_RESCUE_DETECT, 0);
	udelay(10);
	gpio_direction_input(GPIO_RESCUE_DETECT);

	if (gpio_get_value(GPIO_RESCUE_DETECT) == 1) {
		// Boot Rescue Image
		run_command("run rescue_boot", 0);
	}
}
#endif

static void init_nand_interface(void)
{
	writel(MSK32PERIF_EMMC_TST_CTL_EMMC_PHY_TST_INTF_SEL |
		MSK32PERIF_EMMC_TST_CTL_EMMC_PHY_TST_PAD_MODE,
		MEMMAP_CHIP_CTRL_REG_BASE + RA_Gbl_PERIF + RA_PERIF_EMMC_TST_CTL);
}

int board_init(void)
{
	//board related things like clock may be inited here
#if defined(CONFIG_SYNA_SPI_UBOOT) || defined(CONFIG_SYNA_USB_UBOOT)
	init_clock();
#endif
	set_drive_strength();
	tw_init_mdio();

	if (IS_ENABLED(CONFIG_NAND_CADENCE))
		init_nand_interface();

	return 0;
}

int board_late_init(void)
{
	unsigned int result = 0;
#ifdef CONFIG_CMD_SYNA_MTDPARTS
	const char *mtdids = NULL;
	const char *mtdparts = NULL;
#endif

#ifdef CONFIG_SYNA_RESCUE_MODE
	setup_rescue_mode_gpio();
	rescue_trigger_detect();
#endif

#ifdef CONFIG_SYNA_TZ_MR
	get_mem_region_list_from_tz();
#endif

#ifdef CONFIG_CMD_SYNA_MTDPARTS
	board_mtdparts_default(&mtdids, &mtdparts);
#endif

	return result;
}

