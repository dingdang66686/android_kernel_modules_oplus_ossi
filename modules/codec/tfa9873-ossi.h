/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * TFA9873 0x0b73 settings from the MT6893 6.6 tfa_haptic driver.
 * Copyright (C) 2014-2020 NXP Semiconductors
 * Copyright 2020 GOODIX
 *
 * Playback only, 48 kHz, two 32-bit slots, 16 significant bits.
 * Keep this table in sync with test-audio.py and the board vendor source.
 */
#define HAP_REV		0x0b73
#define HAP_PWDN	BIT(0)
#define HAP_I2CR	BIT(1)
#define HAP_AMPE	BIT(3)
#define HAP_MANSCONF	BIT(2)
#define HAP_POR		BIT(0)

struct hap_setting {
	u8 reg;
	u16 mask;
	u16 value;
};

/* The manufacturer 0x0b73 v20 sequence, then the board's slot assignment. */
static const struct hap_setting hap_settings[] = {
	{ 0x02, 0xffff, 0x0628 },
	{ 0x61, 0xffff, 0x0183 },
	{ 0x63, 0xffff, 0x005a },
	{ 0x6f, 0xffff, 0x0082 },
	{ 0x70, 0xffff, 0xa3eb },
	{ 0x71, 0xffff, 0x107e },
	{ 0x73, 0xffff, 0x0187 },
	{ 0x83, 0xffff, 0x071c },
	{ 0x85, 0xffff, 0x0380 },
	{ 0xd5, 0xffff, 0x004d },
	{ 0x02, 0x000f, 0x0008 }, /* AUDFS */
	{ 0x20, 0x0001, 0x0001 }, /* TDME */
	{ 0x20, 0x001e, 0x0002 }, /* TDMSLOTS */
	{ 0x20, 0xf000, 0x2000 }, /* TDMNBCK */
	{ 0x21, 0x01f0, 0x01f0 }, /* TDMSLLN */
	{ 0x22, 0x007c, 0x003c }, /* TDMSSIZE */
	{ 0x68, 0x0007, 0x0002 }, /* TDMSRCMAP */
	{ 0x27, 0x000f, 0x0000 }, /* TDMVSS */
	{ 0x26, 0xf000, 0x1000 }, /* TDMCSS */
	{ 0x23, 0x0010, 0x0010 }, /* TDMVSE */
	{ 0x23, 0x0008, 0x0008 }, /* TDMCSE */
	{ 0x68, 0x0018, 0x0008 }, /* TDMSRCAS */
	{ 0x68, 0x0060, 0x0040 }, /* TDMSRCBS */
	{ 0x00, 0x0010, 0x0010 }, /* DCA */
	{ 0x04, 0x0100, 0x0000 }, /* FSSYNCEN */
	{ 0x74, 0x01f0, 0x00b0 }, /* DCTRIP */
	{ 0x75, 0x1f00, 0x1000 }, /* DCTRIPT */
	{ 0x62, 0xc000, 0x4000 }, /* LNMODE */
	{ 0x01, 0x0040, 0x0040 }, /* MUTETO */
	{ 0x01, 0x0004, 0x0004 }, /* MANSCONF */
};

static int hap_configure(struct regmap *map)
{
	unsigned int i, value;
	int ret;

	ret = regmap_update_bits(map, 0x00, HAP_I2CR, HAP_I2CR);
	if (ret)
		return ret;
	ret = regmap_write(map, 0x0f, 0x5a6b);
	if (ret)
		return ret;
	ret = regmap_read(map, 0xfb, &value);
	if (ret)
		return ret;
	ret = regmap_write(map, 0xa0, (value ^ 0x5a) & 0xffff);
	if (ret)
		return ret;
	ret = regmap_write(map, 0xa1, 0x5a);
	if (ret)
		return ret;

	for (i = 0; i < ARRAY_SIZE(hap_settings); i++) {
		const struct hap_setting *s = &hap_settings[i];

		if (s->mask == 0xffff)
			ret = regmap_write(map, s->reg, s->value);
		else
			ret = regmap_update_bits(map, s->reg, s->mask, s->value);
		if (ret)
			return ret;
	}
	return 0;
}

static int hap_power_down(struct regmap *map)
{
	int ret, amp;

	/* Always attempt both operations, even if the first one failed. */
	ret = regmap_update_bits(map, 0x00, HAP_PWDN, HAP_PWDN);
	amp = regmap_update_bits(map, 0x00, HAP_AMPE, 0);
	return ret ?: amp;
}

static int hap_power_up(struct regmap *map, bool configured)
{
	unsigned int status;
	int ret;

	ret = regmap_read(map, 0x10, &status);
	if (ret)
		return ret;
	if (!configured || (status & HAP_POR)) {
		ret = hap_configure(map);
		if (ret)
			return ret;
	}
	ret = regmap_update_bits(map, 0x00, HAP_PWDN, 0);
	if (ret)
		return ret;
	ret = regmap_update_bits(map, 0x01, HAP_MANSCONF, HAP_MANSCONF);
	if (ret)
		return ret;
	return regmap_update_bits(map, 0x00, HAP_AMPE, HAP_AMPE);
}
