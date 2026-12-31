// SPDX-License-Identifier: GPL-2.0-only
/* PEYM00 ODM board identification. Both hardware strap values describe
 * the same part. Export only the shared device-tree name, read-only.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include "include/oplus_fp_common.h"

static fp_vendor_t model;
fp_vendor_t get_fpsensor_type(void)
{
	return model;
}
EXPORT_SYMBOL_GPL(get_fpsensor_type);

static char part[32];
static struct proc_dir_entry *entry;

static int show_part(struct seq_file *m, void *unused)
{
	seq_puts(m, part);
	return 0;
}

static int __init ossi_part_init(void)
{
	struct device_node *np;
	const char *name;
	u32 id, type, pins;
	unsigned int seen = 0;

	if (!of_machine_is_compatible("oplus,ossi"))
		return -ENODEV;
	np = of_find_compatible_node(NULL, NULL, "oplus,fp_common");
	if (!np || !of_device_is_available(np) ||
	    of_property_read_u32(np, "oplus,fp_gpio_num", &pins) || pins != 1)
		goto out;
	for_each_available_child_of_node_scoped(np, child) {
		if (of_property_read_u32(child, "oplus,fp-id", &id) || id > 1 ||
		    (seen & BIT(id)) || of_property_read_u32(child, "vendor-chip", &type) ||
		    type != FP_GOODIX_OPTICAL_95 || of_property_read_string(child, "chip-name", &name) ||
		    !*name || (seen && strcmp(name, part)) || strscpy(part, name) < 0)
			goto out;
		model = type;
		seen |= BIT(id);
	}
	if (seen != 3)
		goto out;
	of_node_put(np);
	entry = proc_create_single("fp_id", 0444, NULL, show_part);
	return entry ? 0 : -ENOMEM;
out:
	of_node_put(np);
	return -ENODEV;
}
module_init(ossi_part_init);

static void __exit ossi_part_exit(void)
{
	proc_remove(entry);
}
module_exit(ossi_part_exit);
MODULE_LICENSE("GPL");
