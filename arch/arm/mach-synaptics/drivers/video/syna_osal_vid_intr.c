// SPDX-License-Identifier: GPL-2.0+

/* Copyright (C) 2016~2026 Synaptics Incorporated. All rights reserved.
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

#include "syna_osal_vid_intr.h"

#define MAX_INTR_HANDLER	2

struct intr_handler_info {
	interrupt_handler_t *cb;
	void *arg;
	int irq, enabled;
};

static struct intr_handler_info intr_handlers[MAX_INTR_HANDLER];

/**
 * syna_osal_vid_intr_get_handler - Retrieve or allocate a handler slot for an IRQ.
 * @irq: Target hardware interrupt request line.
 * @p_intr_handler: Double pointer to receive the matching or free handler entry.
 *
 * Traverses the static handler table to find an existing registration matching @irq.
 * If no existing match is found, it locates the first available free slot.
 *
 * Return: 1 if an existing handler for @irq is found; 0 if a free slot was allocated;
 *         -1 if the table is completely full.
 */
static int syna_osal_vid_intr_get_handler(int irq, struct intr_handler_info **p_intr_handler)
{
	int first_free_ndx = -1;
	int ndx;

	for (ndx = 0; ndx < MAX_INTR_HANDLER; ndx++) {
		if (intr_handlers[ndx].cb && intr_handlers[ndx].irq == irq) {
			*p_intr_handler = &intr_handlers[ndx];
			return 1; // Found existing registration for this IRQ
		}
		if (!intr_handlers[ndx].cb && first_free_ndx == -1)
			first_free_ndx = ndx;
	}

	// If not found, use the first available free slot
	if (first_free_ndx != -1) {
		*p_intr_handler = &intr_handlers[first_free_ndx];
		return 0;
	}

	// Table is completely full
	*p_intr_handler = NULL;

	return -1;
}

int syna_osal_vid_intr_register(int irq, interrupt_handler_t *handler, void *arg)
{
	struct intr_handler_info *p_ihi;

	//If already found/registered or intr table is full, then no-action
	if (syna_osal_vid_intr_get_handler(irq, &p_ihi)) {
		//Check if table is full
		if (!p_ihi)
			return -ENOMEM;
		else
			return -1;
	}

	p_ihi->cb = handler;
	p_ihi->arg = arg;
	p_ihi->irq = irq;
	p_ihi->enabled = 1;

	irq_install_handler(p_ihi->irq, p_ihi->cb, p_ihi->arg);

	return 0;
}

int syna_osal_vid_intr_unregister(int irq)
{
	int ret_val = -1;
	struct intr_handler_info *p_ihi;

	//If not found/registered, then no-action
	if (syna_osal_vid_intr_get_handler(irq, &p_ihi) == 1) {
		irq_free_handler(p_ihi->irq);
		p_ihi->cb = NULL;
		p_ihi->enabled = 0;
		ret_val = 0;
	}

	return ret_val;
}

int syna_osal_vid_intr_enable(int irq)
{
	int ret_val = -1;
	struct intr_handler_info *p_ihi;

	//If not found/registered or already enabled, then no-action
	if ((syna_osal_vid_intr_get_handler(irq, &p_ihi) == 1) &&
	    !p_ihi->enabled) {
		irq_install_handler(p_ihi->irq, p_ihi->cb, p_ihi->arg);
		p_ihi->enabled = 1;
		ret_val = 0;
	}

	return ret_val;
}

int syna_osal_vid_intr_disable(int irq)
{
	int ret_val = -1;
	struct intr_handler_info *p_ihi;

	//If not found/registered or already disabled, then no-action
	if ((syna_osal_vid_intr_get_handler(irq, &p_ihi) == 1) &&
	    p_ihi->enabled) {
		irq_free_handler(p_ihi->irq);
		p_ihi->enabled = 0;
		ret_val = 0;
	}

	return ret_val;
}
