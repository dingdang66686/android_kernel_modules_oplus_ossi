/* SPDX-License-Identifier: GPL-2.0-only */
/* PEYM00 LK reserves its own SCP image outside the AP/SCP shared pool.
 * Check the live reservation before mapping anything from the TCM header. */
static bool scp_loader_ready(void)
{
	const struct scp_region_info_st *h = &scp_region_info_copy;
	struct device_node *parent __free(device_node) =
		of_find_node_by_path("/reserved-memory");
	struct resource r;

	if (!parent)
		return false;
	for_each_child_of_node_scoped(parent, np) {
		if (!strstr(np->name, "-SCP-reserved") || of_address_to_resource(np, 0, &r))
			continue;
		pr_notice("[SCP] LK %pR loader=%x+%x firmware=%x+%x dram=%x+%x dump=%x+%x\n",
			  &r, h->ap_loader_start, h->ap_loader_size, h->ap_firmware_start,
			  h->ap_firmware_size, h->ap_dram_start, h->ap_dram_size,
			  h->regdump_start, h->regdump_size);
#define SCP_INSIDE(addr, len) ((addr) >= r.start && (len) && (u64)(addr) + (len) <= r.end + 1)
		return SCP_INSIDE(h->ap_loader_start, h->ap_loader_size) &&
		       h->ap_loader_size <= scpreg.total_tcmsize &&
		       SCP_INSIDE(h->ap_firmware_start, h->ap_firmware_size) &&
		       h->ap_dram_size <= SZ_1M &&
		       SCP_INSIDE(h->ap_dram_start, ALIGN((u64)h->ap_dram_size, 1024) * 4) &&
		       /* scp_do_regdump uses offsets in the 1 MiB MMIO bank. */
		       h->regdump_start == 0x10700000 && h->regdump_size == SZ_1M;
#undef SCP_INSIDE
	}
	return false;
}
