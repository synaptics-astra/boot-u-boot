/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Copyright (C) 2016~2024 Synaptics Incorporated. All rights reserved.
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

#include <linux/types.h>
#include <limits.h>
#include <errno.h>
#include "com_type.h"
#include <irq_func.h>

/**
 * syna_osal_vid_intr_register - Register a video interrupt handler callback.
 * @irq: Hardware interrupt line number.
 * @handler: Callback function pointer to execute on interrupt.
 * @arg: Private driver context argument passed to the callback.
 *
 * Registers a callback routine for the specified video interrupt line
 *
 * Return: 0 on success, or a negative error code
 *        (-1 if already registered, -ENOMEM if table full).
 */
int syna_osal_vid_intr_register(int irq, interrupt_handler_t *handler, void *arg);

/**
 * syna_osal_vid_intr_unregister - Unregister a previously registered
 *					video interrupt handler.
 * @irq: Hardware interrupt line number.
 *
 * Removes and clears the callback registration for the specified video
 *
 * Return: 0 on success, or -1 if no active handler is found for @irq.
 */
int syna_osal_vid_intr_unregister(int irq);

/**
 * syna_osal_vid_intr_enable - Enable a specific video interrupt handler.
 * @irq: Hardware interrupt line number.
 *
 * Return: 0 on success, or -1 if the handler is not registered.
 */
int syna_osal_vid_intr_enable(int irq);

/**
 * syna_osal_vid_intr_disable - Disable a specific video interrupt handler.
 * @irq: Hardware interrupt line number.
 *
 * Return: 0 on success, or -1 if the handler is not registered.
 */
int syna_osal_vid_intr_disable(int irq);

