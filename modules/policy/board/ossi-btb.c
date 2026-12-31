// SPDX-License-Identifier: GPL-2.0-only
/* PEYM00. High selects both connectors on AUXADC1/2, low selects PA2/1.
 * Wiring and settling time from oplus_ts_tempntc_s.c on MT6893.
 */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/iio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/thermal.h>
#include "ossi-auth.h"

struct btb {
	struct gpio_desc *select;
	struct iio_channel *bat, *usb;
	struct delayed_work work;
};

static DEFINE_MUTEX(btb_lock);
static int battery_mc, usb_mc;
static unsigned long expires;
static bool valid;
static struct btb *btb_active;
static bool btb_online;

void oplus_chg_adc_switch_ctrl(void)
{
	mutex_lock(&btb_lock);
	if (btb_active && (!btb_online || !valid || time_after_eq(jiffies, expires)))
		mod_delayed_work(system_freezable_wq, &btb_active->work, 0);
	mutex_unlock(&btb_lock);
}

int oplus_chg_get_battery_btb_temp_cal(void)
{
	int bat, usb;

	return ossi_btb_read(&bat, &usb) ? 125 : bat / 1000;
}

int oplus_chg_get_usb_btb_temp_cal(void)
{
	int bat, usb;

	return ossi_btb_read(&bat, &usb) ? 125 : usb / 1000;
}

static int decode_btb(int mv)
{
	static const int volts[] = {
#include "ossi-btb-ntc.h"
	};
	int i;

	if (mv > volts[0] || mv < volts[ARRAY_SIZE(volts) - 1])
		return -ERANGE;
	for (i = 1; i < ARRAY_SIZE(volts); i++)
		if (mv >= volts[i])
			return (i - 41) * 1000 + (volts[i - 1] - mv) * 1000 /
				(volts[i - 1] - volts[i]);
	return -ERANGE;
}

int ossi_btb_read(int *bat, int *usb)
{
	int ret = 0;

	mutex_lock(&btb_lock);
	if (!valid || time_after_eq(jiffies, expires)) {
		ret = -ENODATA;
	} else {
		*bat = battery_mc;
		*usb = usb_mc;
	}
	mutex_unlock(&btb_lock);
	return ret;
}

static void sample_btb(struct work_struct *work)
{
	struct btb *b = container_of(to_delayed_work(work), struct btb, work);
	struct power_supply *psy;
	union power_supply_propval online = {};
	int bat, usb;
	bool ok;

	gpiod_set_value_cansleep(b->select, 1);
	msleep(100);
	ok = gpiod_get_value_cansleep(b->select) == 1 &&
	     iio_read_channel_processed(b->bat, &bat) >= 0 &&
	     iio_read_channel_processed(b->usb, &usb) >= 0;
	gpiod_set_value_cansleep(b->select, 0);
	if (ok) {
		bat = decode_btb(bat);
		usb = decode_btb(usb);
		ok = bat != -ERANGE && usb != -ERANGE;
	}
	psy = power_supply_get_by_name("ac");
	if (psy) {
		power_supply_get_property(psy, POWER_SUPPLY_PROP_ONLINE, &online);
		power_supply_put(psy);
	}
	mutex_lock(&btb_lock);
	btb_online = !!online.intval;
	valid = ok;
	if (valid) {
		battery_mc = bat;
		usb_mc = usb;
		expires = jiffies + (online.intval ? 3 : 12) * HZ;
	}
	mutex_unlock(&btb_lock);
	/* Drain the mux sampling window before the AUXADC clock stops. */
	queue_delayed_work(system_freezable_wq, &b->work,
			   msecs_to_jiffies(online.intval ? 800 : 5000));
}

static int read_btb(struct thermal_zone_device *tz, int *temp)
{
	int bat, usb, ret;

	ret = ossi_btb_read(&bat, &usb);
	if (!ret)
		*temp = !strcmp(thermal_zone_device_type(tz), "battery_btb") ? bat : usb;
	return ret;
}

static const struct thermal_zone_device_ops btb_ops = { .get_temp = read_btb };

static void unregister_btb(void *tz)
{
	thermal_zone_device_unregister(tz);
}

static int btb_probe(struct platform_device *pdev)
{
	static const char * const names[] = { "battery_btb", "usb_btb" };
	struct device *dev = &pdev->dev;
	struct thermal_zone_device *tz;
	struct btb *b;
	int i, ret;

	if (!of_machine_is_compatible("oplus,21061"))
		return -ENODEV;
	b = devm_kzalloc(dev, sizeof(*b), GFP_KERNEL);
	if (!b)
		return -ENOMEM;
	/* Original driver assigns the two channel names in reverse. */
	b->bat = devm_iio_channel_get(dev, "auxadc1-usb_btb_temp");
	if (IS_ERR(b->bat))
		return PTR_ERR(b->bat);
	b->usb = devm_iio_channel_get(dev, "auxadc2-battery_btb_temp");
	if (IS_ERR(b->usb))
		return PTR_ERR(b->usb);
	b->select = devm_gpiod_get(dev, "qcom,ntcctrl", GPIOD_OUT_LOW);
	if (IS_ERR(b->select))
		return dev_err_probe(dev, PTR_ERR(b->select), "NTC mux\n");
	for (i = 0; i < ARRAY_SIZE(names); i++) {
		tz = thermal_tripless_zone_device_register(names[i], b, &btb_ops, NULL);
		if (IS_ERR(tz))
			return PTR_ERR(tz);
		ret = devm_add_action_or_reset(dev, unregister_btb, tz);
		if (ret)
			return ret;
		ret = thermal_zone_device_enable(tz);
		if (ret)
			return ret;
	}
	platform_set_drvdata(pdev, b);
	INIT_DELAYED_WORK(&b->work, sample_btb);
	mutex_lock(&btb_lock);
	btb_active = b;
	mutex_unlock(&btb_lock);
	queue_delayed_work(system_freezable_wq, &b->work, 0);
	return 0;
}

static void btb_remove(struct platform_device *pdev)
{
	struct btb *b = platform_get_drvdata(pdev);

	mutex_lock(&btb_lock);
	btb_active = NULL;
	mutex_unlock(&btb_lock);
	cancel_delayed_work_sync(&b->work);
	mutex_lock(&btb_lock);
	valid = false;
	mutex_unlock(&btb_lock);
}

static const struct of_device_id btb_ids[] = {
	{ .compatible = "oplus,ntc_ctrl" }, {}
};
MODULE_DEVICE_TABLE(of, btb_ids);

struct platform_driver ossi_btb_driver = {
	.probe = btb_probe,
	.remove = btb_remove,
	.driver = { .name = "ossi-btb", .of_match_table = btb_ids },
};
