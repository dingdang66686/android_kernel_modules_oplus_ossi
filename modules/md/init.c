// SPDX-License-Identifier: GPL-2.0-only
/* Combine the 4.19 built-in initcalls in their dependency order. */
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/skbuff.h>
#include <linux/netdevice.h>

extern int modem_run_env_ready(int md_id);
extern unsigned int get_modem_is_enabled(int md_id);

/* PEYM00 LK assigns no-map carveouts. Never remap ordinary RAM or
 * release boot reservations as CMA after the page allocator is online. */
bool md_reserved(const char *compatible, phys_addr_t addr, size_t size)
{
	struct device_node *np;
	struct resource res;

	if (!size || !PAGE_ALIGNED(addr))
		return false;
	for_each_compatible_node(np, NULL, compatible) {
		if (!of_property_read_bool(np, "no-map") || of_address_to_resource(np, 0, &res))
			continue;
		if (addr >= res.start && addr <= res.end && size - 1 <= res.end - addr) {
			of_node_put(np);
			return true;
		}
	}
	return false;
}

/* No USB diagnostic bypass or MBIM gadget in the running configuration. */
int rawbulk_push_upstream_buffer(int id, const void *buf, unsigned int len)
{
	return -ENODEV;
}

int mbim_start_xmit(struct sk_buff *skb, int ifid)
{
	dev_kfree_skb_any(skb);
	return -ENODEV;
}

/* Built-in initcalls can publish callbacks before a later initcall fails.
 * Pin the module as soon as registration begins, and expose the failure. */
static int startup = -EINPROGRESS;
module_param(startup, int, 0444);
#define START(fn) do { extern int fn(void); startup = fn(); \
	if (startup) { pr_err("ossi-md: " #fn " error %d\n", startup); return 0; } } while (0)

static int __init ossi_md_init(void)
{
	int len;
	const void *p = of_get_property(of_chosen, "ccci,modem_info_v2", &len);
	u32 info[12];

	if (!p || len != sizeof(info))
		return -ENODEV;
	memcpy(info, p, sizeof(info));
	if (info[1] || !info[2] || info[2] > SZ_64K || info[3] || info[4] != 3 ||
	    !info[5] || info[5] > info[2] / 76 || !(info[6] & 1) || info[7] ||
	    !md_reserved("mediatek,ccci_tag_mem", info[0], SZ_64K))
		return -EINVAL;
	START(ccci_util_init);
	if (!get_modem_is_enabled(0) || !modem_run_env_ready(0)) {
		startup = -ENODEV;
		pr_err("ossi-md: no MD1 boot image from LK\n");
		return 0;
	}
	START(ccci_init);
	START(ccci_rtc_init);
	START(md_clk_init);
	START(mt6577_auxadc_init);
	START(ccci_auxadc_init);
	START(ccci_cldma_init);
	START(ccci_hif_dpmaif_init);
	START(ccci_hif_ccif_init);
	START(modem_cd_init);
	pr_info("ossi-md: MD1 registration complete\n");
	return 0;
}
module_init(ossi_md_init);
MODULE_IMPORT_NS("IIO_CONSUMER");
MODULE_LICENSE("GPL");
