/* SPDX-License-Identifier: GPL-2.0 */
#ifndef OSSI_MT6893_BIN_H
#define OSSI_MT6893_BIN_H

#include <linux/of.h>
#include <linux/unaligned.h>
#include "mt6893-cpu.h"

/* The bootloader supplies the named DVFS cells and the legacy segment
 * via /chosen. Never access the fuse controller or export raw values.
 * An absent tag is not a valid level zero.
 */
static int read_bin(void)
{
	static const char * const names[] = { "efuse_segment_cell", "efuse_fabinfo2_cell" };
	static const u32 offsets[] = { 0x78, 0x210 };
	struct device_node *np, *cell, *parent;
	const u8 *atag;
	u32 words, reg[2], value[2];
	int i, len, idx, ret = -ENODEV;

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt-cpufreq");
	if (!np || !of_chosen)
		goto out;
	atag = of_get_property(of_chosen, "atag,devinfo", &len);
	if (!atag || len < 4)
		goto out;
	words = get_unaligned_le32(atag);
	if (words <= 7 || words > (len - 4) / 4)
		goto out;
	for (i = 0; i < ARRAY_SIZE(names); i++) {
		idx = of_property_match_string(np, "nvmem-cell-names", names[i]);
		if (idx < 0)
			goto out;
		cell = of_parse_phandle(np, "nvmem-cells", idx);
		if (!cell)
			goto out;
		parent = of_get_parent(cell);
		if (of_device_is_compatible(parent, "mediatek,devinfo") &&
		    !of_property_read_u32_array(cell, "reg", reg, 2) &&
		    reg[0] == offsets[i] && reg[1] == 4 && reg[0] / 4 < words)
			value[i] = get_unaligned_le32(atag + 4 + reg[0]);
		else
			ret = -EINVAL;
		of_node_put(parent);
		of_node_put(cell);
		if (ret == -EINVAL)
			goto out;
	}
	/* MT6893 4.19 uses word 7, while the 6.6 cell names word 30.
	 * Compare decoded levels. Both fall back to word 132 bit 13. */
	ret = mt6893_checked_level(get_unaligned_le32(atag + 4 + 7 * 4), value[0], value[1]);
out:
	of_node_put(np);
	return ret;
}

#endif
