// SPDX-License-Identifier: GPL-2.0
/* Aggregate built-in initcalls in the original subsystem → device → late order.
 * 4.19 leaves permanent character devices, notifiers and threads installed.
 * Once registered these must remain resident even if a subsequent init fails.
 */
#include <linux/module.h>
#include <linux/sizes.h>
#include <scp.h>

#define STEP(fn) { #fn, ossi_##fn }
struct hub_step {
	const char *name;
	int (*run)(void);
};
#include "steps.h"

static int init_error;
module_param(init_error, int, 0444);

static int __init ossi_hub_init(void)
{
	phys_addr_t base = scp_get_reserve_mem_phys(SENS_MEM_ID);
	size_t size = scp_get_reserve_mem_size(SENS_MEM_ID);
	int i;

	if (!base || size != SZ_1M || upper_32_bits(base + size - 1) ||
	    !scp_get_reserve_mem_virt(SENS_MEM_ID))
		return -ENODEV;
	for (i = 0; i < ARRAY_SIZE(steps); i++) {
		init_error = steps[i].run();
		if (init_error) {
			pr_err("ossi-hub: %s failed %d\n", steps[i].name, init_error);
			return i ? 0 : init_error;
		}
	}
	return 0;
}
module_init(ossi_hub_init);
MODULE_LICENSE("GPL");
