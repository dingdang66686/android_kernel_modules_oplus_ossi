static bool md_reserved(const char *compatible, phys_addr_t addr, size_t size)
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
