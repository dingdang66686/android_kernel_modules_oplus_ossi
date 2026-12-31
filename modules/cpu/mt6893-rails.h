/* SPDX-License-Identifier: GPL-2.0 */
#ifndef OSSI_MT6893_CPU_RAILS_H
#define OSSI_MT6893_CPU_RAILS_H

#include <linux/mfd/mt6359p/registers.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/regulator/mt6315-regulator.h>
#include <linux/spmi.h>

extern struct regmap *pwrap_node_to_regmap(struct device_node *);

enum cpu_rail { VPROC1, VPROC2, VSRAM1, VSRAM2, CPU_RAILS };

struct rail_sample {
	bool enabled;
	u32 target_uv;
	u32 measured_uv;
};

/*
 * The MT6315 on SPMI port 7 also drives VGPU via buck 1. CPU rail 2 is buck
 * 3 on that IC. Cross-check the actual controller, USID and buck via DT.
 */
static int read_vproc(struct device_node *dvfsp, enum cpu_rail id, struct rail_sample *s)
{
	static const struct {
		const char *property, *name;
		unsigned int usid, mask, target, actual, status;
	} buck[] = {
		{ "proc1-supply", "6_vbuck1", 6, BIT(0), MT6315_BUCK_TOP_ELR0,
		  MT6315_VBUCK1_DBG0, MT6315_VBUCK1_DBG4 },
		{ "proc2-supply", "7_vbuck3", 7, BIT(2), MT6315_BUCK_TOP_ELR4,
		  MT6315_VBUCK3_DBG0, MT6315_VBUCK3_DBG4 },
	};
	struct device_node *rail, *chip, *parent;
	struct spmi_device *spmi;
	const char *name;
	u8 enable, actual, target, status;
	int err = -ENODEV;

	if (id >= ARRAY_SIZE(buck))
		return -EINVAL;
	rail = of_parse_phandle(dvfsp, buck[id].property, 0);
	if (!rail)
		return -ENOENT;
	if (of_property_read_string(rail, "regulator-name", &name) ||
	    strcmp(name, buck[id].name)) {
		of_node_put(rail);
		return -EINVAL;
	}
	parent = of_get_next_parent(rail);
	chip = of_get_next_parent(parent);
	if (!chip)
		return -ENODEV;
	parent = of_get_parent(chip);
	if (!of_device_is_compatible(chip, "mediatek,mt6315") ||
	    !of_device_is_compatible(parent, "mediatek,mt6893-spmi-m")) {
		of_node_put(chip);
		of_node_put(parent);
		return -EINVAL;
	}
	of_node_put(parent);
	spmi = spmi_find_device_by_of_node(chip);
	of_node_put(chip);
	if (!spmi)
		return -EPROBE_DEFER;

	if (spmi->usid != buck[id].usid)
		goto put;
	err = spmi_ext_register_readl(spmi, MT6315_BUCK_TOP_CON0, &enable, 1);
	if (!err)
		err = spmi_ext_register_readl(spmi, buck[id].target, &target, 1);
	if (!err)
		err = spmi_ext_register_readl(spmi, buck[id].actual, &actual, 1);
	if (!err)
		err = spmi_ext_register_readl(spmi, buck[id].status, &status, 1);
	if (!err) {
		s->enabled = (enable & buck[id].mask) && (status & BIT(0));
		s->target_uv = target * 6250U;
		s->measured_uv = actual * 6250U;
	}
put:
	spmi_device_put(spmi);
	return err;
}

static int read_vsram(enum cpu_rail id, struct rail_sample *s)
{
	static const struct {
		unsigned int ctl, mon, target, actual;
	} ldo[] = {
		[VSRAM1] = { MT6359P_LDO_VSRAM_PROC1_CON0, MT6359P_LDO_VSRAM_PROC1_MON,
			     MT6359P_LDO_VSRAM_PROC1_ELR, MT6359P_LDO_VSRAM_PROC1_VOSEL1 },
		[VSRAM2] = { MT6359P_LDO_VSRAM_PROC2_CON0, MT6359P_LDO_VSRAM_PROC2_MON,
			     MT6359P_LDO_VSRAM_PROC2_ELR, MT6359P_LDO_VSRAM_PROC2_VOSEL1 },
	};
	struct device_node *np;
	struct regmap *map;
	unsigned int ctl, mon, target, actual;
	int err;

	if (id != VSRAM1 && id != VSRAM2)
		return -EINVAL;
	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6885-pwrap");
	if (!np)
		return -ENODEV;
	map = pwrap_node_to_regmap(np);
	of_node_put(np);
	if (IS_ERR_OR_NULL(map))
		return map ? PTR_ERR(map) : -EPROBE_DEFER;
	err = regmap_read(map, ldo[id].ctl, &ctl);
	if (!err)
		err = regmap_read(map, ldo[id].mon, &mon);
	if (!err)
		err = regmap_read(map, ldo[id].target, &target);
	if (!err)
		err = regmap_read(map, ldo[id].actual, &actual);
	if (!err) {
		s->enabled = (ctl & 1) && (mon & 1);
		s->target_uv = 500000U + (target & 0x7f) * 6250U;
		s->measured_uv = 500000U + ((actual >> 8) & 0x7f) * 6250U;
	}
	return err;
}

#endif
