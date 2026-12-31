// SPDX-License-Identifier: GPL-2.0-only
/* OSSI TFA9873 haptic codec. I2S1 playback on bus 3 only. */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/workqueue.h>
#include "tfa9873-ossi.h"

static const struct regmap_config hap_regmap_config = {
	.reg_bits = 8,
	.val_bits = 16,
	.val_format_endian = REGMAP_ENDIAN_BIG,
	.max_register = 0xff,
	.cache_type = REGCACHE_NONE,
};

static DEFINE_MUTEX(hap_lock);
static struct regmap *map;
static struct gpio_desc *reset;
static bool active, configured, fault;
module_param(active, bool, 0444);

static int hap_check(void)
{
	unsigned int status, pll, prot;
	int ret;

	ret = regmap_read(map, 0x10, &status);
	if (!ret)
		ret = regmap_read(map, 0x11, &pll);
	if (!ret)
		ret = regmap_read(map, 0x13, &prot);
	if (ret)
		return ret;
	/* Same B0 protection, clock and TDM flags as the speaker devices. */
	if ((status & 0x47e) != 0x56 || (pll & 0x140) != 0x40 ||
	    (prot & 0x10f) != 0x10f) {
		pr_err("ossi-haptic: status=%04x pll=%04x prot=%04x\n",
		       status, pll, prot);
		return -EIO;
	}
	return 0;
}

static void hap_fail(void)
{
	hap_power_down(map);
	if (gpiod_set_value_cansleep(reset, 1))
		pr_err("ossi-haptic: reset failed\n");
	fault = true;
	active = false;
}

static void hap_monitor(struct work_struct *work);
static DECLARE_DELAYED_WORK(monitor, hap_monitor);

static void hap_monitor(struct work_struct *work)
{
	guard(mutex)(&hap_lock);
	if (!active)
		return;
	if (hap_check())
		hap_fail();
	else
		schedule_delayed_work(&monitor, msecs_to_jiffies(100));
}

int ossi_haptic_set(bool on);
int ossi_haptic_set(bool on)
{
	int ret;

	guard(mutex)(&hap_lock);
	if (!map || fault)
		return on ? -ENODEV : 0;
	if (active == on)
		return 0;
	ret = on ? hap_power_up(map, configured) : hap_power_down(map);
	if (!ret && on) {
		msleep(30);
		ret = hap_check();
	}
	if (ret) {
		hap_fail();
		return ret;
	}
	configured = true;
	active = on;
	if (on)
		schedule_delayed_work(&monitor, msecs_to_jiffies(100));
	else
		cancel_delayed_work(&monitor);
	return 0;
}
EXPORT_SYMBOL_GPL(ossi_haptic_set);

static void hap_stop(struct i2c_client *client)
{
	scoped_guard(mutex, &hap_lock) {
		if (!map)
			return;
		hap_fail();
		map = NULL;
	}
	cancel_delayed_work_sync(&monitor);
}

static int hap_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct device_node *np = dev_of_node(dev);
	struct device_node *controller = dev_of_node(&client->adapter->dev);
	u32 gpio[3], id;
	unsigned int rev;
	struct regmap *reg;
	int ret;

	if (!of_machine_is_compatible("oplus,ossi") || !np || !controller ||
	    !of_device_is_compatible(np, "oplus,ossi-tfa9873-id") ||
	    !np->parent || !of_node_name_eq(np->parent, "i2c-bus") ||
	    np->parent->parent != controller || of_alias_get_id(controller, "i2c") != 3 ||
	    client->adapter->nr != 3 || client->addr != 0x34 ||
	    of_property_read_u32(np, "i2s-id", &id) || id != 1 ||
	    of_property_read_u32_array(np, "reset-gpios", gpio, ARRAY_SIZE(gpio)) ||
	    gpio[1] != 185 || gpio[2] != 0)
		return -ENODEV;
	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -EOPNOTSUPP;
	guard(mutex)(&hap_lock);
	if (map)
		return -EBUSY;
	reg = devm_regmap_init_i2c(client, &hap_regmap_config);
	if (IS_ERR(reg))
		return PTR_ERR(reg);
	reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(reset))
		return dev_err_probe(dev, PTR_ERR(reset), "reset GPIO\n");
	usleep_range(5000, 5500);
	ret = gpiod_set_value_cansleep(reset, 0);
	if (ret)
		return ret;
	usleep_range(5000, 5500);
	ret = regmap_read(reg, 3, &rev);
	if (ret || rev != HAP_REV) {
		gpiod_set_value_cansleep(reset, 1);
		return dev_err_probe(dev, ret ?: -ENODEV, "chip ID\n");
	}
	configured = fault = false;
	map = reg;
	dev_info(dev, "TFA9873 rev %04x, I2S1\n", rev);
	return 0;
}

static const struct of_device_id hap_match[] = {
	{ .compatible = "oplus,ossi-tfa9873-id" },
	{}
};
MODULE_DEVICE_TABLE(of, hap_match);

static struct i2c_driver hap_driver = {
	.driver = {
		.name = "ossi-haptic",
		.of_match_table = hap_match,
	},
	.probe = hap_probe,
	.remove = hap_stop,
	.shutdown = hap_stop,
};

module_i2c_driver(hap_driver);
MODULE_DESCRIPTION("OSSI TFA9873 haptic amplifier");
MODULE_LICENSE("GPL");
