/* SPDX-License-Identifier: GPL-2.0 */
#ifndef OSSI_MT6893_PREFLIGHT_H
#define OSSI_MT6893_PREFLIGHT_H

#include <linux/cpufreq.h>
#include <linux/of_address.h>
#include <linux/thermal.h>

#include "mt6893-bin.h"
#include "mt6893-rails.h"
#include "mt6893-plan.h"

/* Verify the live OPP tables independent of their child node order.
 * FW indices run from highest frequency (0) to lowest (15).
 */
static int check_opps(struct device_node *table, unsigned int c)
{
	u32 seen = 0;

	if (!table || !of_device_is_available(table) ||
	    !of_device_is_compatible(table, "operating-points-v2") ||
	    !of_property_read_bool(table, "opp-shared"))
		return -EINVAL;
	for_each_available_child_of_node_scoped(table, node) {
		u64 hz;
		u32 uv, i;

		if (of_property_read_u64(node, "opp-hz", &hz) ||
		    of_property_read_u32(node, "opp-microvolt", &uv) ||
		    of_property_read_bool(node, "turbo-mode") ||
		    of_property_present(node, "opp-supported-hw"))
			return -EINVAL;
		for (i = 0; i < DVFS_NR_OPPS; i++) {
			const struct mt6893_pvt *o = &bin1_pvt[c][i];

			if (o->mhz * 1000000ULL == hz && o->vproc * 6250U == uv)
				break;
		}
		if (i == DVFS_NR_OPPS || (seen & BIT(i)))
			return -EINVAL;
		seen |= BIT(i);
	}
	return seen == 0xffff ? 0 : -EINVAL;
}

static int check_board(struct device_node *np)
{
	struct resource r;
	u32 state, flag, c;

	if (!of_machine_is_compatible("oplus,ossi") ||
	    !of_machine_is_compatible("mediatek,mt6893") ||
	    num_possible_cpus() != 8 || num_online_cpus() != 8 ||
	    !of_device_is_available(np) ||
	    of_address_to_resource(np, 1, &r) ||
	    r.start != 0x11bc00 || resource_size(&r) != DVFS_LEN ||
	    of_property_read_u32(np, "state", &state) || state != 1 ||
	    of_property_read_u32(np, "change_flag", &flag) || flag != 0)
		return -ENODEV;
	if (cpufreq_get_current_driver())
		return -EBUSY;
	for (c = 0; c < 3; c++) {
		struct device_node *table = NULL;
		int cpu, ret = 0;

		for (cpu = first_cpu[c]; cpu < first_cpu[c + 1]; cpu++) {
			struct device_node *cpu_np = of_get_cpu_node(cpu, NULL);
			struct device_node *opp = of_parse_phandle(cpu_np, "operating-points-v2", 0);

			of_node_put(cpu_np);
			if (cpu == first_cpu[c]) {
				table = opp;
				ret = check_opps(table, c);
			} else {
				if (table != opp)
					ret = -EINVAL;
				of_node_put(opp);
			}
			if (ret)
				break;
		}
		of_node_put(table);
		if (ret)
			return ret;
	}
	return 0;
}

static int read_rails(struct device_node *np, u32 *uv)
{
	unsigned int i;
	int ret;

	for (i = 0; i < CPU_RAILS; i++) {
		struct rail_sample s;

		ret = i < VSRAM1 ? read_vproc(np, i, &s) : read_vsram(i, &s);
		if (ret)
			return ret;
		if (!s.enabled || s.measured_uv != s.target_uv)
			return -EAGAIN;
		uv[i] = s.measured_uv;
	}
	return 0;
}

static int cpu_temperature(int *temp)
{
	struct thermal_zone_device *zone = thermal_zone_get_zone_by_name("lvts-max");

	if (IS_ERR(zone))
		return PTR_ERR(zone);
	return thermal_zone_get_temp(zone, temp);
}

#endif
