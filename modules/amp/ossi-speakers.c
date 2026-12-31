// SPDX-License-Identifier: GPL-2.0-only
/*
 * Oplus OSSI dual-path TFA9873 speaker playback driver.
 * PEYM00 ODM tfa98xx.cnt: Stereo @346, Handset @398.
 * RCV_OUT_DEVICE_CTRL_PRE_PMU selects CHIP_SELECTOR_LEFT (0x34).
 */

#include <linux/bits.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/mutex.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/workqueue.h>

#define OSSI_I2C_BUS		9
#define OSSI_ADDR_34		0x34
#define OSSI_ADDR_35		0x35
#define OSSI_CHIP_ID		0x0b73
#define OSSI_PATH_COUNT		2
#define OSSI_MONITOR_MS		250

#define OSSI_REG_CTRL		0x00
#define OSSI_REG_MANSCONF	0x01
#define OSSI_REG_CFG02		0x02
#define OSSI_REG_ID		0x03
#define OSSI_REG_CFG04		0x04
#define OSSI_REG_STATUS		0x10
#define OSSI_REG_PLL		0x11
#define OSSI_REG_PROT		0x13
#define OSSI_REG_CFG20		0x20
#define OSSI_REG_CFG21		0x21
#define OSSI_REG_CFG22		0x22
#define OSSI_REG_CFG23		0x23
#define OSSI_REG_CFG26		0x26
#define OSSI_REG_CFG59		0x59
#define OSSI_REG_CFG5F		0x5f
#define OSSI_REG_CFG62		0x62
#define OSSI_REG_CFG70		0x70
#define OSSI_REG_CFG74		0x74
#define OSSI_REG_CFG75		0x75
#define OSSI_REG_CFG76		0x76

#define OSSI_CTRL_PWDN		BIT(0)
#define OSSI_CTRL_AMPE		BIT(3)
#define OSSI_CTRL_DCA		BIT(4)
#define OSSI_MANSCONF_MAN	BIT(2)
#define OSSI_STATUS_BST_OCPOK	BIT(1)
#define OSSI_STATUS_OTPOK	BIT(2)
#define OSSI_STATUS_OCP		BIT(3)
#define OSSI_STATUS_UVPOK	BIT(4)
#define OSSI_STATUS_MANALARM	BIT(5)
#define OSSI_STATUS_CLKS	BIT(6)
#define OSSI_STATUS_TDMERR	BIT(10)
#define OSSI_PLL_LOCKED		BIT(6)
#define OSSI_PLL_TDMLUTER	BIT(8)
#define OSSI_PROT_OCPOK		GENMASK(3, 0)
#define OSSI_PROT_OVDS		BIT(8)

struct ossi_spk {
	struct device *dev;
	struct regmap *regmap;
	u8 addr;
};

struct ossi_reg_setting {
	u8 reg;
	u16 mask;
	u16 stereo;
	u16 handset;
};

enum ossi_output {
	OSSI_OFF,
	OSSI_MEDIA,
	OSSI_HANDSET,
	OSSI_HANDSFREE,
};

static DEFINE_MUTEX(ossi_spk_lock);
static DEFINE_MUTEX(ossi_spk_api_lock);
static struct ossi_spk *ossi_spk_devs[OSSI_PATH_COUNT];
static enum ossi_output ossi_spk_route;
static bool ossi_spk_fault;

int ossi_speakers_set(bool on);
int ossi_voice_amp_set(bool on, bool handsfree);

static int ossi_spk_check_path(struct ossi_spk *spk);
static void ossi_spk_monitor_work(struct work_struct *work);
static DECLARE_DELAYED_WORK(ossi_spk_monitor, ossi_spk_monitor_work);

static const struct regmap_config ossi_regmap_config = {
	.reg_bits = 8,
	.val_bits = 16,
	.reg_format_endian = REGMAP_ENDIAN_BIG,
	.val_format_endian = REGMAP_ENDIAN_BIG,
	.cache_type = REGCACHE_NONE,
	.max_register = OSSI_REG_CFG76,
};

/*
 * Keep the known I2S3 connection: one audio sink per chip, no auxiliary
 * data or sense feedback on the two playback slots. Handset has no DCVOS
 * override, so restore SpeakerL's device default (38), with DCA off.
 * INPLEV and TDMSPKG form one setting. Do not vary them for call volume.
 */
static const struct ossi_reg_setting ossi_spk_path[] = {
	/* register      mask    Stereo  Handset */
	{ OSSI_REG_CFG02, 0x001f, 0x0008, 0x0018 },
	{ OSSI_REG_CFG04, 0x0100, 0x0000, 0x0000 },
	{ OSSI_REG_CFG20, 0xf01f, 0x2003, 0x2003 },
	{ OSSI_REG_CFG21, 0x01f0, 0x01f0, 0x01f0 },
	{ OSSI_REG_CFG22, 0x007c, 0x007c, 0x007c },
	{ OSSI_REG_CFG23, 0x001b, 0x0001, 0x0001 },
	{ OSSI_REG_CFG62, 0xc000, 0x0000, 0xc000 },
	{ OSSI_REG_CFG5F, 0x03c0, 0x0180, 0x03c0 },
	{ OSSI_REG_CFG59, 0x0001, 0x0001, 0x0000 },
	{ OSSI_REG_CFG70, 0x000f, 0x0009, 0x0009 },
	{ OSSI_REG_CFG74, 0x41f0, 0x00a0, 0x00b0 },
	{ OSSI_REG_CFG75, 0x1f00, 0x1000, 0x1000 },
	{ OSSI_REG_CFG76, 0x7e00, 0x5e00, 0x4c00 },
};

static int ossi_spk_index(u8 addr)
{
	if (addr == OSSI_ADDR_34)
		return 0;
	if (addr == OSSI_ADDR_35)
		return 1;
	return -EINVAL;
}

static int ossi_spk_write(struct ossi_spk *spk, u8 reg, u16 mask, u16 val)
{
	int ret;

	ret = regmap_update_bits(spk->regmap, reg, mask, val);
	if (ret)
		dev_err(spk->dev,
			"ossi-spk: reg 0x%02x mask 0x%04x val 0x%04x failed: %d\n",
			reg, mask, val, ret);
	return ret;
}

/* AMPE off, DCA off, PWDN asserted. */
static int ossi_spk_quiet(struct ossi_spk *spk)
{
	return ossi_spk_write(spk, OSSI_REG_CTRL,
			      OSSI_CTRL_AMPE | OSSI_CTRL_DCA | OSSI_CTRL_PWDN,
			      OSSI_CTRL_PWDN);
}

static int ossi_spk_quiet_all_locked(void)
{
	int ret = 0;
	int r;
	int i;

	for (i = 0; i < OSSI_PATH_COUNT; i++) {
		if (!ossi_spk_devs[i])
			continue;
		r = ossi_spk_quiet(ossi_spk_devs[i]);
		if (r && !ret)
			ret = r;
	}
	return ret;
}

static int ossi_spk_verify(struct ossi_spk *spk, u8 reg, u16 mask, u16 expected)
{
	unsigned int val;
	int ret = regmap_read(spk->regmap, reg, &val);

	if (ret)
		return ret;
	if ((val & mask) == expected)
		return 0;
	dev_err(spk->dev, "ossi-spk: reg %#x mismatch %#x/%#x\n",
		reg, val & mask, expected);
	return -EIO;
}

static int ossi_spk_prepare(struct ossi_spk *spk, enum ossi_output route)
{
	size_t i;
	int ret;

	/* Keep the amplifier muted and powered down while configuring. */
	ret = ossi_spk_quiet(spk);
	if (ret)
		return ret;

	for (i = 0; i < ARRAY_SIZE(ossi_spk_path); i++) {
		const struct ossi_reg_setting *cfg = &ossi_spk_path[i];
		u16 val = route == OSSI_HANDSET ? cfg->handset : cfg->stereo;

		ret = ossi_spk_write(spk, cfg->reg, cfg->mask, val);
		if (!ret && route != OSSI_MEDIA)
			ret = ossi_spk_verify(spk, cfg->reg, cfg->mask, val);
		if (ret)
			return ret;
	}
	ret = ossi_spk_write(spk, OSSI_REG_CFG26, 0x000f,
			     spk->addr == OSSI_ADDR_34 ? 0x0000 : 0x0001);
	if (ret)
		return ret;

	ret = ossi_spk_write(spk, OSSI_REG_CTRL, OSSI_CTRL_PWDN, 0);
	if (ret)
		return ret;
	ret = ossi_spk_write(spk, OSSI_REG_MANSCONF, OSSI_MANSCONF_MAN,
			     OSSI_MANSCONF_MAN);
	if (ret)
		return ret;

	msleep(30);
	return ossi_spk_check_path(spk);
}

static int ossi_spk_check_path(struct ossi_spk *spk)
{
	unsigned int status, pll, prot;
	const unsigned int required = OSSI_STATUS_BST_OCPOK |
				      OSSI_STATUS_OTPOK |
				      OSSI_STATUS_UVPOK | OSSI_STATUS_CLKS;
	int ret;

	/*
	 * The temp ADC (0x16) is unusable on this device: it reads 0 during
	 * playback and 0x100 while muted. Use the TFA9873 B0 hardware
	 * protection status instead.
	 */
	ret = regmap_read(spk->regmap, OSSI_REG_STATUS, &status);
	if (ret) {
		dev_err(spk->dev, "ossi-spk: monitor status read failed: %d\n",
			ret);
		return ret;
	}
	if ((status & required) != required ||
	    (status & (OSSI_STATUS_OCP | OSSI_STATUS_MANALARM |
		       OSSI_STATUS_TDMERR))) {
		dev_err(spk->dev, "ossi-spk: monitor bad status 0x%04x\n",
			status);
		return -EIO;
	}

	ret = regmap_read(spk->regmap, OSSI_REG_PLL, &pll);
	if (ret) {
		dev_err(spk->dev, "ossi-spk: monitor PLL read failed: %d\n",
			ret);
		return ret;
	}
	if (!(pll & OSSI_PLL_LOCKED) || (pll & OSSI_PLL_TDMLUTER)) {
		dev_err(spk->dev, "ossi-spk: monitor bad PLL 0x%04x\n", pll);
		return -EIO;
	}

	ret = regmap_read(spk->regmap, OSSI_REG_PROT, &prot);
	if (ret) {
		dev_err(spk->dev, "ossi-spk: monitor prot read failed: %d\n",
			ret);
		return ret;
	}
	if ((prot & (OSSI_PROT_OVDS | OSSI_PROT_OCPOK)) !=
	    (OSSI_PROT_OVDS | OSSI_PROT_OCPOK)) {
		dev_err(spk->dev, "ossi-spk: monitor bad prot 0x%04x\n", prot);
		return -EIO;
	}
	return 0;
}

static int ossi_spk_readback(struct ossi_spk *spk, bool handset)
{
	unsigned int ctrl, gain, dcvos;
	int ret;

	ret = regmap_read(spk->regmap, OSSI_REG_CTRL, &ctrl);
	if (ret)
		return ret;
	ret = regmap_read(spk->regmap, OSSI_REG_CFG5F, &gain);
	if (ret)
		return ret;
	ret = regmap_read(spk->regmap, OSSI_REG_CFG76, &dcvos);
	if (ret)
		return ret;

	ctrl &= OSSI_CTRL_AMPE | OSSI_CTRL_DCA | OSSI_CTRL_PWDN;
	gain &= 0x03c0;
	dcvos &= 0x7e00;
	if (ctrl != (handset ? OSSI_CTRL_AMPE : OSSI_CTRL_AMPE | OSSI_CTRL_DCA) ||
	    gain != (handset ? 0x03c0 : 0x0180) ||
	    dcvos != (handset ? 0x4c00 : 0x5e00)) {
		dev_err(spk->dev,
			"ossi-spk: readback addr 0x%02x ctrl 0x%04x gain 0x%04x dcvos 0x%04x\n",
			spk->addr, ctrl, gain, dcvos);
		return -EIO;
	}
	dev_info_ratelimited(spk->dev,
			     "ossi-spk: readback addr 0x%02x ctrl 0x%04x gain 0x%04x dcvos 0x%04x\n",
			     spk->addr, ctrl, gain, dcvos);
	return 0;
}

static int ossi_spk_check_all_locked(int paths)
{
	int ret = 0;
	int r;
	int i;

	for (i = 0; i < paths; i++) {
		r = ossi_spk_check_path(ossi_spk_devs[i]);
		if (r && !ret)
			ret = r;
	}
	return ret;
}

static void ossi_spk_monitor_work(struct work_struct *work)
{
	int ret;

	mutex_lock(&ossi_spk_lock);
	if (ossi_spk_route == OSSI_OFF || ossi_spk_fault) {
		mutex_unlock(&ossi_spk_lock);
		return;
	}

	ret = ossi_spk_check_all_locked(ossi_spk_route == OSSI_HANDSET ? 1 : OSSI_PATH_COUNT);
	if (ret) {
		ossi_spk_fault = true;
		ossi_spk_quiet_all_locked();
		dev_err(ossi_spk_devs[0]->dev,
			"ossi-spk: monitor fault, both paths off (latched)\n");
	} else {
		schedule_delayed_work(&ossi_spk_monitor,
				      msecs_to_jiffies(OSSI_MONITOR_MS));
	}
	mutex_unlock(&ossi_spk_lock);
}

/* I2S3 must stay clocked through power down. A media standby request must
 * never switch off a call, or let a call standby clear a media fault.
 */
static int ossi_spk_set(enum ossi_output route, bool on, bool shutdown)
{
	bool handset = route == OSSI_HANDSET;
	int paths = handset ? 1 : OSSI_PATH_COUNT;
	u16 enable = OSSI_CTRL_AMPE | (handset ? 0 : OSSI_CTRL_DCA);
	int i, ret = 0;

	mutex_lock(&ossi_spk_api_lock);
	mutex_lock(&ossi_spk_lock);
	if (!shutdown && ossi_spk_route != OSSI_OFF &&
	    (ossi_spk_route == OSSI_MEDIA) != (route == OSSI_MEDIA)) {
		ret = on ? -EBUSY : 0;
		goto out;
	}
	if (!on) {
		ret = ossi_spk_quiet_all_locked();
		ossi_spk_fault = !!ret;
		if (!ret)
			ossi_spk_route = OSSI_OFF;
		if (ossi_spk_devs[0])
			dev_info(ossi_spk_devs[0]->dev, "ossi-spk: playback off ret=%d\n", ret);
		goto out;
	}
	if (ossi_spk_fault) {
		ret = -EIO;
		goto out;
	}
	if (ossi_spk_route == route)
		goto out;
	if (!ossi_spk_devs[0] || !ossi_spk_devs[1]) {
		ossi_spk_quiet_all_locked();
		ret = -ENODEV;
		goto out;
	}
	ossi_spk_route = route;
	if (route != OSSI_MEDIA) {
		/* Break before make, including speakerphone -> receiver. */
		ret = ossi_spk_quiet_all_locked();
		if (ret)
			goto fail;
		for (i = 0; i < OSSI_PATH_COUNT; i++) {
			ret = ossi_spk_verify(ossi_spk_devs[i], OSSI_REG_CTRL,
					      OSSI_CTRL_AMPE | OSSI_CTRL_DCA |
					      OSSI_CTRL_PWDN, OSSI_CTRL_PWDN);
			if (ret)
				goto fail;
		}
	}
	for (i = 0; i < paths; i++) {
		ret = ossi_spk_prepare(ossi_spk_devs[i], route);
		if (ret)
			goto fail;
	}
	for (i = 0; i < paths; i++) {
		ret = ossi_spk_write(ossi_spk_devs[i], OSSI_REG_CTRL,
				     OSSI_CTRL_AMPE | OSSI_CTRL_DCA, enable);
		if (ret)
			goto fail;
	}
	msleep(30);
	for (i = 0; i < paths; i++) {
		ret = ossi_spk_readback(ossi_spk_devs[i], handset);
		if (ret)
			goto fail;
	}
	ret = ossi_spk_check_all_locked(paths);
	if (ret)
		goto fail;
	schedule_delayed_work(&ossi_spk_monitor, msecs_to_jiffies(OSSI_MONITOR_MS));
	dev_info(ossi_spk_devs[0]->dev, "ossi-spk: playback on route=%s\n",
		 handset ? "Handset" : route == OSSI_HANDSFREE ? "Handsfree" : "Stereo");
	goto out;

fail:
	ossi_spk_fault = true;
	ossi_spk_quiet_all_locked();
	dev_err(ossi_spk_devs[0]->dev, "ossi-spk: enable failed %d, both paths off\n", ret);
out:
	mutex_unlock(&ossi_spk_lock);
	if (!on && (shutdown || ossi_spk_route == OSSI_OFF || ret))
		cancel_delayed_work_sync(&ossi_spk_monitor);
	mutex_unlock(&ossi_spk_api_lock);
	return ret;
}

int ossi_speakers_set(bool on)
{
	return ossi_spk_set(OSSI_MEDIA, on, false);
}
EXPORT_SYMBOL_GPL(ossi_speakers_set);

int ossi_voice_amp_set(bool on, bool handsfree)
{
	return ossi_spk_set(handsfree ? OSSI_HANDSFREE : OSSI_HANDSET, on, false);
}
EXPORT_SYMBOL_GPL(ossi_voice_amp_set);

static int ossi_spk_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct ossi_spk *spk;
	unsigned int id;
	int idx;
	int ret;

	if (!of_machine_is_compatible("oplus,ossi"))
		return -ENODEV;
	if (client->adapter->nr != OSSI_I2C_BUS)
		return -ENODEV;
	if (client->addr != OSSI_ADDR_34 && client->addr != OSSI_ADDR_35)
		return -ENODEV;

	idx = ossi_spk_index(client->addr);
	if (idx < 0)
		return -ENODEV;

	spk = devm_kzalloc(dev, sizeof(*spk), GFP_KERNEL);
	if (!spk)
		return -ENOMEM;
	spk->dev = dev;
	spk->addr = client->addr;
	spk->regmap = devm_regmap_init_i2c(client, &ossi_regmap_config);
	if (IS_ERR(spk->regmap))
		return dev_err_probe(dev, PTR_ERR(spk->regmap),
				     "ossi-spk: regmap init failed\n");

	ret = regmap_read(spk->regmap, OSSI_REG_ID, &id);
	if (ret)
		return dev_err_probe(dev, ret, "ossi-spk: ID read failed\n");
	if (id != OSSI_CHIP_ID)
		return dev_err_probe(dev, -ENODEV,
				     "ossi-spk: unexpected ID 0x%04x\n", id);

	ret = ossi_spk_quiet(spk);
	if (ret)
		return ret;

	mutex_lock(&ossi_spk_lock);
	if (ossi_spk_devs[idx]) {
		mutex_unlock(&ossi_spk_lock);
		return -EBUSY;
	}
	ossi_spk_devs[idx] = spk;
	mutex_unlock(&ossi_spk_lock);

	i2c_set_clientdata(client, spk);
	return 0;
}

static void ossi_spk_remove(struct i2c_client *client)
{
	struct ossi_spk *spk = i2c_get_clientdata(client);
	int idx;

	mutex_lock(&ossi_spk_api_lock);
	mutex_lock(&ossi_spk_lock);
	ossi_spk_route = OSSI_OFF;
	ossi_spk_quiet_all_locked();
	if (spk) {
		idx = ossi_spk_index(spk->addr);
		if (idx >= 0 && ossi_spk_devs[idx] == spk)
			ossi_spk_devs[idx] = NULL;
	}
	ossi_spk_fault = false;
	mutex_unlock(&ossi_spk_lock);

	cancel_delayed_work_sync(&ossi_spk_monitor);
	mutex_unlock(&ossi_spk_api_lock);
	i2c_set_clientdata(client, NULL);
}

static void ossi_spk_shutdown(struct i2c_client *client)
{
	ossi_spk_set(OSSI_OFF, false, true);
}

static const struct of_device_id ossi_spk_of_match[] = {
	{ .compatible = "nxp,tfa98xx" },
	{ }
};
MODULE_DEVICE_TABLE(of, ossi_spk_of_match);

static struct i2c_driver ossi_spk_driver = {
	.driver = {
		.name = "ossi-spk",
		.of_match_table = ossi_spk_of_match,
	},
	.probe = ossi_spk_probe,
	.remove = ossi_spk_remove,
	.shutdown = ossi_spk_shutdown,
};
module_i2c_driver(ossi_spk_driver);

MODULE_DESCRIPTION("Oplus OSSI dual-path TFA9873 speaker playback driver");
MODULE_LICENSE("GPL");
