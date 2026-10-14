// SPDX-License-Identifier: GPL-2.0+
// Cadence XSPI flash controller driver
// Copyright (C) 2020-21 Cadence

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

#include <clk.h>
#include <log.h>
#include <dm.h>
#include <dm/read.h>
#include <fdtdec.h>
#include <malloc.h>
#include <reset.h>
#include <spi.h>
#include <spi-mem.h>
#include <dm/device_compat.h>
#include <linux/err.h>
#include <linux/errno.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/sizes.h>
#include <linux/delay.h>
#include <linux/time.h>
#include "cadence_xspi.h"

static void cdns_xspi_reset(struct cdns_xspi_priv *priv)
{
	reset_assert_bulk(&priv->resets);
	mdelay(1);
	reset_deassert_bulk(&priv->resets);
}

static int cdns_xspi_wait_for_controller_idle(struct cdns_xspi_priv *priv)
{
	u32 ctrl_stat;
	u32 timeout = 10;

	do {
		ctrl_stat = readl(priv->regbase + CDNS_XSPI_CTRL_STATUS_REG);
		if ((ctrl_stat & CDNS_XSPI_CTRL_BUSY) == 0)
			return 0;

		mdelay(1);
	} while (--timeout);

	return -ETIMEDOUT;
}

static int cdns_xspi_wait_for_controller_init_completed(struct cdns_xspi_priv *priv)
{
	u32 ctrl_stat;
	u32 timeout = 10;

	do {
		ctrl_stat = readl(priv->regbase + CDNS_XSPI_CTRL_STATUS_REG);
		if (ctrl_stat & CDNS_XSPI_INIT_COMPLETED)
			return 0;

		mdelay(1);
	} while (--timeout);

	return -ETIMEDOUT;
}

static int cdns_xspi_is_dll_locked(struct cdns_xspi_priv *priv)
{
	u32 value;

	return readl_poll_timeout(priv->regbase +
				 CDNS_XSPI_DATASLICE_RFILE_PHY_DLL_OBS_REG_0,
				 value, value & CDNS_XSPI_DLL_LOCK, 10000);
}

static int cdns_xspi_configure_clock(struct cdns_xspi_priv *priv, uint hz)
{
	ulong divider;
	u32 value;
	int ret;

	/* Round up so the output never exceeds the requested frequency. */
	if (!hz)
		return -EINVAL;

	divider = DIV_ROUND_UP(priv->ser_hz, hz);
	if (!divider)
		return -EINVAL;
	/* Keep the selected slave speed if a lower rate is not achievable. */
	if (divider > 16)
		return priv->initialized ? 0 : -EINVAL;

	/* dctrl encodes divisor minus one: 0 = /1, 2 = /3. */
	value = readl(priv->clk_ctrl);
	value |= CDNS_XSPI_CLK_EN;
	value &= ~(CDNS_XSPI_CLK_DCTRL | CDNS_XSPI_CLK_DIV_CHNG_EN);
	value |= FIELD_PREP(CDNS_XSPI_CLK_DCTRL, divider - 1);
	writel(value, priv->clk_ctrl);
	writel(value | CDNS_XSPI_CLK_DIV_CHNG_EN, priv->clk_ctrl);

	value = readl(priv->regbase + CDNS_XSPI_DLL_PHY_CTRL);
	writel(value | CDNS_XSPI_DLL_RST_N,
	       priv->regbase + CDNS_XSPI_DLL_PHY_CTRL);

	ret = cdns_xspi_is_dll_locked(priv);
	if (ret)
		return ret;

	debug("XSPI clock: %lu Hz (source %lu Hz, divider %lu)\n",
	      priv->ser_hz / divider, priv->ser_hz, divider);

	return 0;
}

static int cdns_xspi_set_data_mode(struct cdns_xspi_priv *priv)
{
	int ret = 0;

	ret = cdns_xspi_wait_for_controller_idle(priv);
	if (ret < 0)
		return -EIO;

	writel(FIELD_PREP(CDNS_XSPI_CTRL_WORK_MODE, CDNS_XSPI_WORK_MODE_STIG),
	       priv->regbase + CDNS_XSPI_CTRL_CONFIG_REG);

	return 0;
}

static int cdns_xspi_configure_phy(struct cdns_xspi_priv *priv)
{
	u32 rdata = 0;
	u32 rd_dly = 3;

	rdata = readl(priv->regbase + CDNS_XSPI_DLL_PHY_CTRL);
	writel(rdata & (~CDNS_XSPI_DLL_RST_N), priv->regbase + CDNS_XSPI_DLL_PHY_CTRL);

	writel(0x80000101, priv->regbase + CDNS_XSPI_PHY_DATASLICE_RFILE_PHY_DQ_TIMING);
	writel(0x00000404 | (INTERNAL_LPBK_DQS << LPBK_DQS_SET_POS),
			priv->regbase + CDNS_XSPI_PHY_DATASLICE_RFILE_PHY_DQS_TIMING);
	writel(0x00000030 | (rd_dly << RD_DEL_SEL_POS),
			priv->regbase + CDNS_XSPI_PHY_DATASLICE_RFILE_PHY_GATE_LPBK_CTRL);
	writel(0x00000013, priv->regbase + CDNS_XSPI_PHY_DATASLICE_RFILE_PHY_DLL_MASTER_CTRL);
	writel(0x00000f3f, priv->regbase + CDNS_XSPI_PHY_DATASLICE_RFILE_PHY_DLL_SLAVE_CTRL);
	writel(0x0, priv->regbase + CDNS_XSPI_PHY_CTB_RFILE_PHY_CTRL);

	rdata = readl(priv->regbase + CDNS_XSPI_DLL_PHY_CTRL);
	writel(rdata | CDNS_XSPI_DLL_RST_N, priv->regbase + CDNS_XSPI_DLL_PHY_CTRL);

	return cdns_xspi_is_dll_locked(priv);
}

static int cdns_xspi_init(struct cdns_xspi_priv *priv)
{
	int ret;

	cdns_xspi_reset(priv);

	ret = cdns_xspi_wait_for_controller_init_completed(priv);
	if (ret)
		return ret;

	ret = cdns_xspi_configure_phy(priv);
	if (ret)
		return ret;

	return cdns_xspi_set_data_mode(priv);
}

static void cdns_xspi_trigger_command(struct cdns_xspi_priv *priv,
				      u32 cmd_regs[5])
{
	writel(cmd_regs[4], priv->regbase + CDNS_XSPI_CMD_REG_4);
	writel(cmd_regs[3], priv->regbase + CDNS_XSPI_CMD_REG_3);
	writel(cmd_regs[2], priv->regbase + CDNS_XSPI_CMD_REG_2);
	writel(cmd_regs[1], priv->regbase + CDNS_XSPI_CMD_REG_1);
	writel(cmd_regs[0], priv->regbase + CDNS_XSPI_CMD_REG_0);
}

static int cdns_xspi_probe(struct udevice *bus)
{
	struct cdns_xspi_plat *plat = dev_get_plat(bus);
	struct cdns_xspi_priv *priv = dev_get_priv(bus);

	priv->regbase = plat->regbase;
	priv->membase = plat->membase;
	priv->memsize = plat->memsize;
	priv->resets = plat->resets;
	priv->clk_ctrl = plat->clk_ctrl;
	priv->ser_hz = clk_get_rate(&plat->ser_clk);
	if (IS_ERR_VALUE(priv->ser_hz))
		return (int)priv->ser_hz;
	if (!priv->ser_hz)
		return -EINVAL;

	return 0;
}

static int cdns_xspi_remove(struct udevice *dev)
{
	debug("%s,%d\n", __func__, __LINE__);

	return 0;
}

static int cdns_xspi_set_speed(struct udevice *bus, uint hz)
{
	struct cdns_xspi_priv *priv = dev_get_priv(bus);
	int ret;

	/* A zero rate means keep the speed selected by the SPI slave. */
	if (!hz && priv->initialized)
		return 0;

	if (priv->initialized && hz == priv->cur_hz)
		return 0;

	ret = cdns_xspi_configure_clock(priv, hz);
	if (ret)
		return ret;

	priv->cur_hz = hz;
	if (priv->initialized)
		return 0;

	ret = cdns_xspi_init(priv);
	if (!ret)
		priv->initialized = true;

	return ret;
}

static int cdns_xspi_set_mode(struct udevice *bus, uint mode)
{
	debug("%s,%d mode %d\n", __func__, __LINE__, mode);

	return 0;
}

static int cdns_xspi_wait_stig_completion(struct cdns_xspi_priv *priv)
{
	u32 irq_status;
	u32 cmd_status;
	u32 timeout = 10;
	int ret = 0;

	do {
		irq_status = readl(priv->regbase + CDNS_XSPI_INTR_STATUS_REG);
	} while (!(irq_status & CDNS_XSPI_STIG_DONE));

	writel(CDNS_XSPI_STIG_DONE, priv->regbase + CDNS_XSPI_INTR_STATUS_REG);

	do {
		cmd_status = readl(priv->regbase + CDNS_XSPI_CMD_STATUS_REG);
		if (cmd_status)
			break;

		mdelay(1);
	} while (--timeout);

	if (cmd_status & CDNS_XSPI_CMD_STATUS_COMPLETED) {
		if ((cmd_status & CDNS_XSPI_CMD_STATUS_FAILED) != 0) {
			if (cmd_status & CDNS_XSPI_CMD_STATUS_DQS_ERROR) {
				puts("Incorrect DQS pulses detected\n");
				ret = -EPROTO;
			}
			if (cmd_status & CDNS_XSPI_CMD_STATUS_CRC_ERROR) {
				puts("CRC error received\n");
				ret = -EPROTO;
			}
			if (cmd_status & CDNS_XSPI_CMD_STATUS_BUS_ERROR) {
				puts("Error resp on system DMA interface\n");
				ret = -EPROTO;
			}
			if (cmd_status & CDNS_XSPI_CMD_STATUS_INV_SEQ_ERROR) {
				puts("Invalid command sequence detected\n");
				ret = -EPROTO;
			}
		}
	} else {
		puts("Fatal err - command not completed\n");
		ret = -EPROTO;
	}

	return ret;
}

static void cdns_xspi_wait_sdma_completion(struct cdns_xspi_priv *priv)
{
	u32 irq_status;

	do {
		irq_status = readl(priv->regbase + CDNS_XSPI_INTR_STATUS_REG);
	} while (!(irq_status & CDNS_XSPI_SDMA_TRIGGER));

	writel(CDNS_XSPI_SDMA_TRIGGER, priv->regbase + CDNS_XSPI_INTR_STATUS_REG);
}

static void cdns_xspi_ioread8_rep(void         *addr, void *buffer, uint32_t count)
{
	u32 *buf32 = (uint32_t *)buffer;
	u32 aligned_count = count / sizeof(uint32_t);
	u32 remainder = count % sizeof(uint32_t);
	u8 *buf8 = (uint8_t *)buffer + (aligned_count * sizeof(uint32_t));

	while (aligned_count--)
		*buf32++ = readl(addr);

	while (remainder--)
		*buf8++ = readb(addr);
}

static void cdns_xspi_iowrite8_rep(void *addr, const void *buffer, uint32_t count)
{
	const u32 *buf32 = (const uint32_t *)buffer;
	u32 aligned_count = count / sizeof(uint32_t);
	u32 remainder = count % sizeof(uint32_t);
	const u8 *buf8 = (const u8 *)buffer + (aligned_count * sizeof(uint32_t));

	while (aligned_count--)
		writel(*buf32++, addr);

	while (remainder--)
		writeb(*buf8++, addr);
}

static void cdns_xspi_sdma_handle(struct cdns_xspi_priv *priv)
{
	u32 sdma_size, sdma_trd_info;
	u8 sdma_dir;

	sdma_size = readl(priv->regbase + CDNS_XSPI_SDMA_SIZE_REG);
	sdma_trd_info = readl(priv->regbase + CDNS_XSPI_SDMA_TRD_INFO_REG);
	sdma_dir = FIELD_GET(CDNS_XSPI_SDMA_DIR, sdma_trd_info);

	switch (sdma_dir) {
	case CDNS_XSPI_SDMA_DIR_READ:
		cdns_xspi_ioread8_rep(priv->membase, priv->in_buffer, sdma_size);
		break;

	case CDNS_XSPI_SDMA_DIR_WRITE:
		cdns_xspi_iowrite8_rep(priv->membase, priv->out_buffer, sdma_size);
		break;
	}
}

static int cdns_xspi_mem_exec_op(struct spi_slave *spi,
				   const struct spi_mem_op *op)
{
	struct udevice *bus = spi->dev->parent;
	struct cdns_xspi_priv *priv = dev_get_priv(bus);
	u32 cmd_regs[5];
	u32 data_phase = op->data.dir != SPI_MEM_NO_DATA;
	int ret = 0;

	if (priv->cur_cs != spi_chip_select(spi->dev))
		priv->cur_cs = spi_chip_select(spi->dev);

	ret = cdns_xspi_wait_for_controller_idle(priv);
	if (ret < 0)
		return -EIO;

	memset(cmd_regs, 0, sizeof(cmd_regs));
	cmd_regs[1] = CDNS_XSPI_CMD_FLD_P1_INSTR_CMD_1(op, data_phase);
	cmd_regs[2] = CDNS_XSPI_CMD_FLD_P1_INSTR_CMD_2(op);
	cmd_regs[3] = CDNS_XSPI_CMD_FLD_P1_INSTR_CMD_3(op);
	cmd_regs[4] = CDNS_XSPI_CMD_FLD_P1_INSTR_CMD_4(op, priv->cur_cs);

	cdns_xspi_trigger_command(priv, cmd_regs);

	if (data_phase)	{
		cmd_regs[0] = CDNS_XSPI_STIG_DONE_FLAG;
		cmd_regs[1] = CDNS_XSPI_CMD_FLD_DSEQ_CMD_1(op);
		cmd_regs[2] = CDNS_XSPI_CMD_FLD_DSEQ_CMD_2(op);
		cmd_regs[3] = CDNS_XSPI_CMD_FLD_DSEQ_CMD_3(op);
		cmd_regs[4] = CDNS_XSPI_CMD_FLD_DSEQ_CMD_4(op, priv->cur_cs);

		priv->in_buffer = op->data.buf.in;
		priv->out_buffer = op->data.buf.out;

		cdns_xspi_trigger_command(priv, cmd_regs);

		cdns_xspi_wait_sdma_completion(priv);
		cdns_xspi_sdma_handle(priv);
	}

	cdns_xspi_wait_stig_completion(priv);

	return ret;
}

static int cdns_xspi_of_to_plat(struct udevice *bus)
{
	struct cdns_xspi_plat *plat = dev_get_plat(bus);
	int ret;

	/* Serial source clock and SoC divider register are described by DT. */
	plat->clk_ctrl = dev_read_addr_name_ptr(bus, "clk_ctrl");
	if (!plat->clk_ctrl)
		return -EINVAL;

	ret = clk_get_by_name(bus, "ser_xspi", &plat->ser_clk);
	if (ret)
		return ret;

	/* Get the controller base address */
	plat->regbase = devfdt_get_addr_index_ptr(bus, 0);
	if (!plat->regbase)
		return -EINVAL;

	/* Get the config space base address and size */
	plat->membase = devfdt_get_addr_size_index_ptr(bus, 1,
						       &plat->memsize);

	ret = reset_get_bulk(bus, &plat->resets);
	if (ret) {
		dev_warn(bus, "Can't get reset: %d\n", ret);
		if (ret == -ENOENT || ret == -EOPNOTSUPP)
			return 0;
		else
			return ret;
	}

	if (!plat->membase)
		return -EINVAL;

	debug("%s: regbase=%p membase=%p\n",
	       __func__, plat->regbase, plat->membase);

	return 0;
}

static const struct spi_controller_mem_ops cdns_xspi_mem_ops = {
	.exec_op = cdns_xspi_mem_exec_op,
};

static const struct dm_spi_ops cdns_xspi_ops = {
	.set_speed	= cdns_xspi_set_speed,
	.set_mode	= cdns_xspi_set_mode,
	.mem_ops	= &cdns_xspi_mem_ops,
};

static const struct udevice_id cdns_xspi_ids[] = {
	{ .compatible = "cdns,xspi-nor" },
	{ }
};

U_BOOT_DRIVER(cdns_xspi) = {
	.name = "cadence_xspi",
	.id = UCLASS_SPI,
	.of_match = cdns_xspi_ids,
	.ops = &cdns_xspi_ops,
	.of_to_plat = cdns_xspi_of_to_plat,
	.plat_auto	= sizeof(struct cdns_xspi_plat),
	.priv_auto	= sizeof(struct cdns_xspi_priv),
	.probe = cdns_xspi_probe,
	.remove = cdns_xspi_remove,
	.flags = DM_FLAG_OS_PREPARE,
};
