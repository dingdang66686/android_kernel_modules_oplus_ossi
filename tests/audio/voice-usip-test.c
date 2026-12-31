// SPDX-License-Identifier: GPL-2.0-only
/* Host-only. The copied ioctl body uses synthetic storage, never modem memory. */
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <assert.h>
typedef uint64_t phys_addr_t, dma_addr_t;
struct vm_area_struct {
	unsigned long vm_start, vm_end, vm_pgoff, vm_flags;
};
#define VM_SHARED 1
#define VM_EXEC 2
#define PAGE_ALIGNED(x) (!((x) & 4095))
#include "voice-usip-guard.h"

struct file;
#define __user
#define pr_warn(...) ((void)0)
#define pr_info(...) ((void)0)
#define copy_to_user(dst,src,n) (memcpy((dst),(src),(n)), 0)
#define copy_from_user copy_to_user
#include "usip-ioctl.inc"

int main(void)
{
	struct vm_area_struct m = {0x1000, 0x31000, 0, VM_SHARED};
	uint64_t size = UINT64_MAX;
	unsigned int mode = 1;
	_Static_assert(GET_USIP_EMI_SIZE == 0xc00844f0, "32-bit speech HAL command");
	assert(usip_ioctl(NULL, GET_USIP_EMI_SIZE, (uintptr_t)&size) == -ENODEV);
	usip.memory_ready = true;
	assert(!usip_ioctl(NULL, GET_USIP_EMI_SIZE, (uintptr_t)&size));
	assert(size == 0x30000);
	assert(usip_ioctl(NULL, SET_USIP_ADSP_PHONE_CALL_ENH_CONFIG,
			  (uintptr_t)&mode) == -EOPNOTSUPP);
	assert(!usip_ioctl(NULL, GET_USIP_ADSP_PHONE_CALL_ENH_CONFIG, (uintptr_t)&mode));
	assert(!mode);
	assert(usip_layout_ok(0x100000, 0x100000, 0x20000, 0x60000, 0x120000, 0x60000));
	assert(!usip_layout_ok(0, 0, 0, 0, 0, 0));
	assert(!usip_layout_ok(0x100000, 0x100000, 0x20000, 0x20000, 0x120000, 0x20000));
	assert(!usip_layout_ok(0x100000, 0x100000, 0x20000, 0x60000, 0x120000, 0x50000));
	assert(!usip_layout_ok(0x100000, 0x100000, 0x20001, 0x60000, 0x120001, 0x60000));
	assert(!usip_layout_ok(0x100000, 0x100000, 0x20000, 0x60000, 0x110000, 0x60000));
	assert(!usip_layout_ok(0x100000, 0x70000, 0x20000, 0x60000, 0x120000, 0x60000));
	assert(usip_mapping_ok(&m, size));
	m.vm_end += 4096;
	assert(!usip_mapping_ok(&m, size));
	m.vm_end -= 4096;
	m.vm_pgoff = 1;
	assert(!usip_mapping_ok(&m, size));
	m.vm_pgoff = 0;
	m.vm_flags |= VM_EXEC;
	assert(!usip_mapping_ok(&m, size));
	m.vm_flags = 0;
	assert(!usip_mapping_ok(&m, size));
	puts("USIP: Gen95 ioctl, AP-only mapping and reserved region checks passed");
}
