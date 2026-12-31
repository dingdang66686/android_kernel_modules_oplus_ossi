// SPDX-License-Identifier: GPL-2.0-only
/* MD1 cacheable Bank4 layout: validate the firmware's USIP entry against
 * the complete reserved region and the independently exposed CCCI slot. */
static bool usip_layout_ok(phys_addr_t base, unsigned int total, unsigned int off,
			   unsigned int len, phys_addr_t ap, int size)
{
	return base && ap && PAGE_ALIGNED(ap) && off < total &&
	       len <= total - off && ap >= base && ap - base == off &&
	       size >= 0x30000 && len == size;
}

static bool usip_mapping_ok(const struct vm_area_struct *area, size_t limit)
{
	return !area->vm_pgoff && (area->vm_flags & VM_SHARED) &&
	       !(area->vm_flags & VM_EXEC) && area->vm_end > area->vm_start &&
	       area->vm_end - area->vm_start <= limit;
}
