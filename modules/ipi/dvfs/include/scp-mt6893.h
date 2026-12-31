// SPDX-License-Identifier: GPL-2.0
/* MT6893-specific glue for the 4.19 SCP DVFS driver. */
#include <linux/mfd/mt6397/core.h>
#include <linux/mfd/mt6359p/registers.h>
#include "ossi_vcore.h"
#include "scp-fmeter.h"

#ifndef MTK_SIP_KERNEL_SCP_DVFS_CTRL
#define MTK_SIP_KERNEL_SCP_DVFS_CTRL MTK_SIP_SMC_CMD(0x232)
#endif

/* MT6359P pmic.c and pmic_lp_api.c.  Use the existing parent MFD regmap.
 * VGPU11 is shared VCORE on PEYM00. Only touch its separate SSHUB selector
 * and the SCP's own SRCLKEN11 controls. */
static int scp_pmic_field(u32 addr, u32 mask, u32 data)
{
	unsigned int rb;
	int ret = regmap_update_bits(dvfs.pmic_regmap, addr, mask, data);

	if (!ret)
		ret = regmap_read(dvfs.pmic_regmap, addr, &rb);
	if (ret)
		return ret;
	return (rb & mask) == data ? 0 : -EIO;
}

static int pmic_scp_set_vcore(unsigned int uv)
{
	if (uv < 550000 || uv > 750000 || uv % 6250)
		return -ERANGE;
	return scp_pmic_field(MT6359P_BUCK_VGPU11_SSHUB_CON0,
			      GENMASK(10, 4), ((uv - 400000) / 6250) << 4);
}

static int scp_update_pmic_vow_lp_mode(bool on)
{
	int ret;

	ret = scp_pmic_field(0x15a0, BIT(11), 0); /* VGPU11_OP_MODE */
	if (!ret)
		ret = scp_pmic_field(0x1594, BIT(11), BIT(11)); /* OP_EN */
	if (!ret)
		ret = scp_pmic_field(0x159a, BIT(11), on ? BIT(11) : 0); /* OP_CFG */
	return ret;
}

static int mt_pmic_sshub_init(void)
{
	int ret;

	if (!dvfs.pmic_sshub_en)
		return -ENODEV;
	ret = pmic_scp_set_vcore(dvfs.opp[0].tuned_vcore);
	if (!ret)
		ret = scp_update_pmic_vow_lp_mode(dvfs.vow_lp_en_gear != -1);
	if (!ret)
		ret = scp_pmic_field(MT6359P_BUCK_VGPU11_SSHUB_CON0, BIT(0), BIT(0));
	if (!ret)
		ret = scp_pmic_field(MT6359P_LDO_VSRAM_OTHERS_SSHUB, BIT(0), 0);
	if (!ret)
		ret = scp_pmic_field(0x1ac, BIT(2), 0); /* PMRC_CON1 */
	return ret;
}

static int scp_platform_init(struct platform_device *pdev, struct device_node *node)
{
	struct device_node *pmic __free(device_node) = of_parse_phandle(node, "pmic", 0);
	struct device_node *top __free(device_node) = of_parse_phandle(node, "fmeter-clksys", 0);
	struct platform_device *mfd;
	struct mt6397_chip *chip;
	struct resource res;

	if (!of_device_is_compatible(pmic, "mediatek,mt6359p") ||
	    !of_device_is_compatible(top, "mediatek,mt6893-topckgen") ||
	    of_address_to_resource(top, 0, &res) ||
	    res.start != 0x10000000 || resource_size(&res) < 0x228)
		return -ENODEV;
	mfd = of_find_device_by_node(pmic);
	if (!mfd)
		return -EPROBE_DEFER;
	chip = platform_get_drvdata(mfd);
	if (chip && chip->chip_id == MT6359_CHIP_ID)
		dvfs.pmic_regmap = chip->regmap;
	put_device(&mfd->dev);
	if (!dvfs.pmic_regmap)
		return -ENODEV;
	topck_base = devm_ioremap(&pdev->dev, res.start, resource_size(&res));
	return topck_base ? 0 : -ENOMEM;
}

/* The active DT gives DVFSRC gears in ascending order. The original
 * get_vcore_uv_table indexed them in descending order. Use the same
 * firmware call as ossi_ddr::query_vcore to read calibrated microvolts. */
static int scp_read_voltage(struct dvfs_opp *opp)
{
	struct arm_smccc_res res;
	static const unsigned int nominal[] = {575000, 600000, 650000, 725000, 750000};

	if (opp->dvfsrc_opp >= ARRAY_SIZE(nominal) || nominal[opp->dvfsrc_opp] != opp->vcore)
		return -EINVAL;
	arm_smccc_smc(MTK_SIP_SMC_CMD(0x506), 4, opp->dvfsrc_opp, 0, 0, 0, 0, 0, &res);
	if (res.a0 || res.a1 < 550000 || res.a1 > 750000 || res.a1 % 6250)
		return -ERANGE;
	opp->tuned_vcore = res.a1;
	return 0;
}
