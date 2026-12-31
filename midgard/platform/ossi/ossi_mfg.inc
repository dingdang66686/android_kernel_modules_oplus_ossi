// SPDX-License-Identifier: GPL-2.0
static int mt6893_gpu_unlock_spm(struct device *dev)
{
	struct regmap *spm;
	u32 val;
	int ret, i;

	spm = syscon_regmap_lookup_by_phandle(dev->of_node, "mediatek,spm");
	if (IS_ERR(spm))
		return dev_err_probe(dev, PTR_ERR(spm), "failed to get mediatek,spm\n");

	for (i = 0; i < 2; i++) {
		ret = regmap_read(spm, i ? 0x170 : 0x16c, &val);
		if (ret)
			return dev_err_probe(dev, ret, "failed to read SPM status\n");
		if (val & GENMASK(8, 2))
			return dev_err_probe(dev, -EINVAL, "SPM status busy: %08x\n", val);
	}

	for (i = 0; i < 7; i++) {
		ret = regmap_read(spm, 0x308 + i * 4, &val);
		if (ret)
			return dev_err_probe(dev, ret, "failed to read SPM domain %d\n", i);
		if (val != 0x1112)
			return dev_err_probe(dev, -EINVAL, "SPM domain %d is %08x\n", i, val);
	}

	ret = regmap_write(spm, 0, 0x0b160001);
	if (ret)
		return dev_err_probe(dev, ret, "failed to unlock SPM\n");

	return 0;
}

static int mt6893_gpu_enable_mfgcg(struct device *dev)
{
	struct regmap *spm, *mfgcfg;
	u32 val;
	int ret, i;

	spm = syscon_regmap_lookup_by_phandle(dev->of_node, "mediatek,spm");
	if (IS_ERR(spm))
		return dev_err_probe(dev, PTR_ERR(spm), "failed to get mediatek,spm\n");

	for (i = 0; i < 2; i++) {
		ret = regmap_read(spm, i ? 0x170 : 0x16c, &val);
		if (ret)
			return dev_err_probe(dev, ret, "failed to read SPM status\n");
		if ((val & GENMASK(8, 2)) != GENMASK(8, 2))
			return dev_err_probe(dev, -EINVAL, "SPM status not ready: %08x\n", val);
	}

	mfgcfg = syscon_regmap_lookup_by_phandle(dev->of_node, "mediatek,mfgcfg");
	if (IS_ERR(mfgcfg))
		return dev_err_probe(dev, PTR_ERR(mfgcfg), "failed to get mediatek,mfgcfg\n");

	ret = regmap_write(mfgcfg, 8, 1);
	if (ret)
		goto err;
	ret = regmap_read_poll_timeout(mfgcfg, 0, val, !(val & 1), 5, 10000);
	if (ret)
		goto err;
	ret = regmap_update_bits(mfgcfg, 0x20, GENMASK(25, 22), GENMASK(25, 22));
	if (ret)
		goto err;
	ret = regmap_update_bits(mfgcfg, 0x2c, GENMASK(15, 12), GENMASK(15, 12));
	if (ret)
		goto err;
	ret = regmap_update_bits(mfgcfg, 0xb0, GENMASK(10, 9), 0);
	if (ret)
		goto err;
	ret = regmap_update_bits(mfgcfg, 0xb4, BIT(4), BIT(4));
	if (ret)
		goto err;
	ret = regmap_update_bits(mfgcfg, 0xb0, BIT(19) | BIT(8), 0);
	if (ret)
		goto err;
	ret = regmap_update_bits(mfgcfg, 0x24, BIT(0), BIT(0));
	if (ret)
		goto err;
	ret = regmap_write(mfgcfg, 0x130, 3);
	if (ret)
		goto err;

	return 0;

err:
	return dev_err_probe(dev, ret, "failed to enable MFG clock gates\n");
}

