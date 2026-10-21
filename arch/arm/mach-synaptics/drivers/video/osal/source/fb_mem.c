// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (C) 2016~2026 Synaptics Incorporated. All rights reserved.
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

#include <asm/cache.h>
#include <limits.h>
#include <malloc.h>
#include <linux/kernel.h>
#include "fb_mem.h"
#include "mem_init.h"

/*
 * Metadata stored immediately before the aligned buffer
 * returned to callers. Tracks the offset from the original
 * allocation and backing memory type so DISP_FreeMemory()
 * can release memory correctly.
 */
struct disp_allocation {
	size_t offset;
	bool system_memory;
};

static bool use_system_memory = true;

void DISP_SetSystemMemory(bool enable)
{
	use_system_memory = enable;
}

enum disp_memory_type DISP_GetMemoryType(void)
{
	return use_system_memory ? DISP_MEM_SYSTEM : DISP_MEM_CMA;
}

void *DISP_AllocateMemory(size_t size, size_t alignment, enum disp_memory_type type)
{
	struct disp_allocation *allocation;
	size_t overhead, total;
	void *base, *buffer;
	bool system_memory = type == DISP_MEM_SYSTEM ||
			     (type == DISP_MEM_AUTO && use_system_memory);

	/*
	 * Reject unsupported allocation types,
	 * zero-sized allocations and invalid alignments.
	 */
	if ((type != DISP_MEM_AUTO && type != DISP_MEM_SYSTEM &&
	     type != DISP_MEM_CMA) || !size || (alignment && (alignment & (alignment - 1))))
		return NULL;

	alignment = max(alignment, (size_t)ARCH_DMA_MINALIGN);
	if (alignment > INT_MAX || size > INT_MAX - (ARCH_DMA_MINALIGN - 1))
		return NULL;

	size = ALIGN(size, ARCH_DMA_MINALIGN);
	overhead = sizeof(*allocation) + alignment - 1;
	if (overhead > INT_MAX || size > INT_MAX - overhead)
		return NULL;
	total = size + overhead;

	base = system_memory ? malloc(total) : malloc_ion_cacheable(total);
	if (!base)
		return NULL;

	buffer = (void *)ALIGN((uintptr_t)base + sizeof(*allocation), alignment);
	allocation = (struct disp_allocation *)buffer - 1;
	allocation->offset = (uintptr_t)buffer - (uintptr_t)base;
	allocation->system_memory = system_memory;

	return buffer;
}

void DISP_FreeMemory(void *buffer)
{
	struct disp_allocation *allocation;
	void *base;

	if (!buffer)
		return;

	/* The allocation's owner does not change when flashing selects a new pool. */
	allocation = (struct disp_allocation *)buffer - 1;
	base = (char *)buffer - allocation->offset;
	if (allocation->system_memory)
		free(base);
	else
		free_ion_cacheable(base);
}
