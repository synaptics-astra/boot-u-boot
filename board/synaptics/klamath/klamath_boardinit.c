// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (C) 2016~2025 Synaptics Incorporated. All rights reserved.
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

#include <asm/io.h>
#include <linux/kconfig.h>
#include <mtd.h>
#include "Galois_memmap.h"
#include "global.h"
#include "mem_init.h"
#include "mcu_gbl_cfg.h"
#include <linux/delay.h>

// Check GPIO30/PortA30
// GPIO group gpio@44_ not existed for nand, so 78 for nand and 86 for emmc
#if (IS_ENABLED(CONFIG_SYNA_RESCUE_MODE))
#include <asm/gpio.h>
#include <command.h>
#if (IS_ENABLED(CONFIG_CMD_SYNA_SPINAND_BURNING))
#define GPIO_RESCUE_DETECT  78
#else
#define GPIO_RESCUE_DETECT  86
#endif
#endif

static void init_clock(void)
{
	writel(0X00000008, 0XF7E10400);
	writel(0X00000012, 0XF7E32000);
	writel(0X00000013, 0XF7E32000);
	writel(0X00000000, 0XF7E32008);
	writel(0X00000032, 0XF7E3200C);
	writel(0X00000000, 0XF7E32010);
	writel(0X00000000, 0XF7E32004);
	writel(0X0000001B, 0XF7E32000);
	writel(0X00000001, 0XF7E32014);
	writel(0X00000002, 0XF7E32018);
	udelay(1);
	writel(0X0000001A, 0XF7E32000);
	udelay(1);
	writel(0X00000018, 0XF7E32000);
	udelay(120);
	writel(0X00000000, 0XF7E10400);

	writel(0X00000001, 0XF7E10400);
	writel(0X00000012, 0XF7E10200);
	writel(0X00000013, 0XF7E10200);
	writel(0X00000000, 0XF7E10208);
	writel(0X00000029, 0XF7E1020C);
	writel(0X00000000, 0XF7E10210);
	writel(0X00000000, 0XF7E10204);
	writel(0X0000001B, 0XF7E10200);
	writel(0X00000002, 0XF7E10214);
	writel(0X00000006, 0XF7E10218);
	udelay(1);
	writel(0X0000001A, 0XF7E10200);
	udelay(1);
	writel(0X00000018, 0XF7E10200);
	udelay(120);
	writel(0X00000000, 0XF7E10400);

	writel(0X00000002, 0XF7E10400);
	writel(0X00000012, 0XF7E10220);
	writel(0X00000013, 0XF7E10220);
	writel(0X00000000, 0XF7E10228);
	writel(0X00000027, 0XF7E1022C);
	writel(0X00000000, 0XF7E10230);
	writel(0X00000000, 0XF7E10224);
	writel(0X0000001B, 0XF7E10220);
	writel(0X00000001, 0XF7E10234);
	writel(0X00000004, 0XF7E10238);
	udelay(1);
	writel(0X0000001A, 0XF7E10220);
	udelay(1);
	writel(0X00000018, 0XF7E10220);
	udelay(120);
	writel(0X00000000, 0XF7E10400);
	writel(0X000002A9, 0XF7E10440);
	writel(0X000002A9, 0XF7E10440);
	writel(0X000002A9, 0XF7E10440);
	writel(0X000002B9, 0XF7E10440);
	writel(0X00000299, 0XF7E10440);
	writel(0X000002A9, 0XF7E10444);
	writel(0X000002A9, 0XF7E10444);
	writel(0X000002A9, 0XF7E10444);
	writel(0X000002B9, 0XF7E10444);
	writel(0X000000B9, 0XF7E10444);
	writel(0X000002A9, 0XF7E10448);
	writel(0X000002A9, 0XF7E10448);
	writel(0X000002A3, 0XF7E10448);
	writel(0X000002B3, 0XF7E10448);
	writel(0X000001B3, 0XF7E10448);
	writel(0X000002A9, 0XF7E1044C);
	writel(0X000002A9, 0XF7E1044C);
	writel(0X000002A3, 0XF7E1044C);
	writel(0X000002B3, 0XF7E1044C);
	writel(0X000000B3, 0XF7E1044C);
	writel(0X000002A9, 0XF7E10450);
	writel(0X000002A9, 0XF7E10450);
	writel(0X000002A3, 0XF7E10450);
	writel(0X000002B3, 0XF7E10450);
	writel(0X000002F3, 0XF7E10450);
	writel(0X000002A9, 0XF7E10454);
	writel(0X000002A9, 0XF7E10454);
	writel(0X000002A3, 0XF7E10454);
	writel(0X000002B3, 0XF7E10454);
	writel(0X000001B3, 0XF7E10454);
	writel(0X000002A9, 0XF7E10458);
	writel(0X000002A9, 0XF7E10458);
	writel(0X000002A3, 0XF7E10458);
	writel(0X000002B3, 0XF7E10458);
	writel(0X000001B3, 0XF7E10458);
	writel(0X000002A9, 0XF7E1045C);
	writel(0X000002A9, 0XF7E1045C);
	writel(0X000002A3, 0XF7E1045C);
	writel(0X000002B3, 0XF7E1045C);
	writel(0X000001B3, 0XF7E1045C);
	writel(0X000002A9, 0XF7E10460);
	writel(0X000002A9, 0XF7E10460);
	writel(0X000002A9, 0XF7E10460);
	writel(0X000002B9, 0XF7E10460);
	writel(0X000000B9, 0XF7E10460);
	writel(0X000002A9, 0XF7E10464);
	writel(0X000002A9, 0XF7E10464);
	writel(0X000002A3, 0XF7E10464);
	writel(0X000002B3, 0XF7E10464);
	writel(0X000002F3, 0XF7E10464);
	writel(0X000002A9, 0XF7E10468);
	writel(0X000002A9, 0XF7E10468);
	writel(0X000002A3, 0XF7E10468);
	writel(0X000002B3, 0XF7E10468);
	writel(0X000002F3, 0XF7E10468);
	writel(0X00000272, 0XF7E1046C);
	writel(0X00000273, 0XF7E1046C);
	writel(0X000002A9, 0XF7E10470);
	writel(0X000002A9, 0XF7E10470);
	writel(0X000002A7, 0XF7E10470);
	writel(0X000002B7, 0XF7E10470);
	writel(0X00000137, 0XF7E10470);
	writel(0X00000136, 0XF7E10474);
	writel(0X00000137, 0XF7E10474);
	writel(0X00000136, 0XF7E10478);
	writel(0X00000137, 0XF7E10478);
	writel(0X00000136, 0XF7E1047C);
	writel(0X00000137, 0XF7E1047C);
	writel(0X000002A9, 0XF7E104AC);
	writel(0X000002A9, 0XF7E104AC);
	writel(0X000002A1, 0XF7E104AC);
	writel(0X000002A1, 0XF7E104AC);
	writel(0X00000281, 0XF7E104AC);
	writel(0X000002A9, 0XF7E104B0);
	writel(0X000002A9, 0XF7E104B0);
	writel(0X000002A9, 0XF7E104B0);
	writel(0X000002B9, 0XF7E104B0);
	writel(0X00000299, 0XF7E104B0);
	writel(0X000002A9, 0XF7E104B4);
	writel(0X000002A9, 0XF7E104B4);
	writel(0X000002A3, 0XF7E104B4);
	writel(0X000002B3, 0XF7E104B4);
	writel(0X000002F3, 0XF7E104B4);
	writel(0X000002A9, 0XF7E104B8);
	writel(0X000002A9, 0XF7E104B8);
	writel(0X000002A3, 0XF7E104B8);
	writel(0X000002B3, 0XF7E104B8);
	writel(0X000000B3, 0XF7E104B8);
	writel(0X000002A9, 0XF7E104BC);
	writel(0X000002A9, 0XF7E104BC);
	writel(0X000002A3, 0XF7E104BC);
	writel(0X000002B3, 0XF7E104BC);
	writel(0X00000133, 0XF7E104BC);
	writel(0X000000B8, 0XF7E104C0);
	writel(0X000000B9, 0XF7E104C0);
	writel(0X000001B2, 0XF7E104C4);
	writel(0X000001B3, 0XF7E104C4);
	writel(0X00000172, 0XF7E104C8);
	writel(0X00000173, 0XF7E104C8);
	writel(0X000000B8, 0XF7E104CC);
	writel(0X000000B9, 0XF7E104CC);
	writel(0X00000172, 0XF7E104D0);
	writel(0X00000173, 0XF7E104D0);
	writel(0X000001B2, 0XF7E104D4);
	writel(0X000001B3, 0XF7E104D4);
	writel(0X00000028, 0XF7E104E0);
	writel(0X00000014, 0XF7E104E4);
	writel(0X00000028, 0XF7E104E8);
	writel(0X00000014, 0XF7E104EC);
}

static void set_drive_strength(void)
{
	unsigned int offset, val, drv;

	/* SOC, total 60 pads, all have 4-bit DS
	 *      0x08800 GPIO23Cntl ... 0x088EC GPIO22Cntl
	 */
	for (offset = RA_Gbl_GPIO23Cntl; offset <= RA_Gbl_GPIO22Cntl; offset += 4) {
		switch (offset) {
		case RA_Gbl_GPIO16Cntl ... RA_Gbl_GPIO21Cntl: /* SDIO2 */
		case RA_Gbl_GPIO48Cntl ... RA_Gbl_GPIO51Cntl: /* RGMII2 */
		case RA_Gbl_GPIO57Cntl ... RA_Gbl_GPIO58Cntl: /* RGMII2 */
			drv = 0xA;
			break;

		default:
			drv = 0x7;
			break;
		}

		val = readl((long)(MEMMAP_CHIP_CTRL_REG_BASE + offset));
		val = (val & ~0xf) | drv;
		writel(val, (long)(MEMMAP_CHIP_CTRL_REG_BASE + offset));
	}

	/* SM, total 41 pads, all are 4bits.
	 *      0x00C00 SM_GPIO31Cntl ... 0x00CA0 SM_GPIO0Cntl
	 */
	for (offset = RA_mcu_gbl_cfg_SM_GPIO31Cntl;
	    offset <= RA_mcu_gbl_cfg_SM_GPIO0Cntl; offset += 4) {
		switch (offset) {
		/* xSPI CLKn, CLK */
		case RA_mcu_gbl_cfg_SM_GPIO24Cntl ... RA_mcu_gbl_cfg_SM_GPIO23Cntl:
			drv = 0xd;
			break;
		/* xSPI D0-D7, CS0, RWDS/DQS */
		case RA_mcu_gbl_cfg_SM_GPIO30Cntl ... RA_mcu_gbl_cfg_SM_GPIO27Cntl:
		case RA_mcu_gbl_cfg_SM_GPIO25Cntl:
		case RA_mcu_gbl_cfg_SM_GPIO22Cntl ... RA_mcu_gbl_cfg_SM_GPIO18Cntl:
			drv = 0xa;
			break;
		/* skip xtal */
		case RA_mcu_gbl_cfg_SM_XTAL32K_ICntl ... RA_mcu_gbl_cfg_SM_XTAL_ICntl:
			continue;
		default:
			drv = 0x7;
			break;
		}

		val = readl((long)(SOC_SM_SYS_CTRL_REG_BASE + offset));
		val = (val & ~0xf) | drv;
		writel(val, (long)(SOC_SM_SYS_CTRL_REG_BASE + offset));
	}
}

static void set_pin_status(void)
{
	unsigned int offset, val;

	/* disable IE bit for RGMII2 TX pins */
	for (offset = RA_Gbl_GPIO48Cntl; offset <= RA_Gbl_GPIO58Cntl; offset += 4) {
		switch (offset) {
		case RA_Gbl_GPIO48Cntl ... RA_Gbl_GPIO51Cntl: /* RGMII2 */
		case RA_Gbl_GPIO57Cntl ... RA_Gbl_GPIO58Cntl: /* RGMII2 */
			val = readl((void __iomem *)(uintptr_t)(MEMMAP_CHIP_CTRL_REG_BASE + offset));
			val &= ~0x10UL;
			writel(val, (void __iomem *)(uintptr_t)(MEMMAP_CHIP_CTRL_REG_BASE + offset));
			break;

		default:
			break;
		}
	}

	/* disable PE bit for SDIO2 CLK */
	val = readl((void __iomem *)(uintptr_t)(MEMMAP_CHIP_CTRL_REG_BASE + RA_Gbl_GPIO21Cntl));
	val &= ~0x20UL;
	writel(val, (void __iomem *)(uintptr_t)(MEMMAP_CHIP_CTRL_REG_BASE + RA_Gbl_GPIO21Cntl));
}

static void tw_init_mdio(void)
{
	u32 val;

	/* set to RGMII1 MDIO */
	val = readl((void __iomem *)(uintptr_t)(MEMMAP_CHIP_CTRL_REG_BASE + RA_Gbl_PERIF + RA_PERIF_TW_PORT_CTRL));
	val |=  (1 << LSb32PERIF_TW_PORT_CTRL_RGMII_MDIO_MDC_SEL);
	writel(val, (void __iomem *)(uintptr_t)(MEMMAP_CHIP_CTRL_REG_BASE + RA_Gbl_PERIF + RA_PERIF_TW_PORT_CTRL));
	udelay(1);
}

static void init_sdio2_lpclk(void)
{
	u32 val;

	val = readl((void __iomem *)(uintptr_t)(MEMMAP_CHIP_CTRL_REG_BASE + RA_Gbl_chipCntl));

	val |= BIT(LSb32Gbl_chipCntl_SDIO2_LPBK_CLK_EN) |
		BIT(LSb32Gbl_chipCntl_SDIO2_LPBK_CLK_SEL);

	writel(val, (void __iomem *)(uintptr_t)(MEMMAP_CHIP_CTRL_REG_BASE + RA_Gbl_chipCntl));
}

#if (IS_ENABLED(CONFIG_SYNA_RESCUE_MODE))
static void setup_rescue_mode_gpio(void)
{
	gpio_request(GPIO_RESCUE_DETECT, "DETECT");
	gpio_direction_input(GPIO_RESCUE_DETECT);
}

static void rescue_trigger_detect(void)
{
	// Clear detect pin to 1 briefly before reading input
	gpio_direction_output(GPIO_RESCUE_DETECT, 1);
	udelay(10);
	gpio_direction_input(GPIO_RESCUE_DETECT);

	if (gpio_get_value(GPIO_RESCUE_DETECT) == 0) {
		// Boot Rescue Image
		run_command("run rescue_boot", 0);
	}
}
#endif

int board_init(void)
{
	/* board related things like clock may be inited here */
	init_clock();

	set_drive_strength();
	set_pin_status();
	tw_init_mdio();
	init_sdio2_lpclk();

	return 0;
}

int board_late_init(void)
{
	unsigned int result = 0;
#ifdef CONFIG_CMD_SYNA_MTDPARTS
	const char *mtdids = NULL;
	const char *mtdparts = NULL;
#endif

#if (IS_ENABLED(CONFIG_SYNA_RESCUE_MODE))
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

