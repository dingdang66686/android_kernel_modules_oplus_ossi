// SPDX-License-Identifier: GPL-2.0-only
/* Existing HAL names. Read the same channels as the original board driver.
 * Only the Oplus workers decide when and how to limit charging. */
#include <linux/thermal.h>
static int peym_get_temp(struct thermal_zone_device *tz, int *temp)
{
	struct charger_manager *info = thermal_zone_device_priv(tz);
	const char *name = thermal_zone_device_type(tz);
	int val, ret, hi, i;

	if (!strcmp(name, "mtktsbattery")) {
		val = oplus_force_get_battery_temp();
		if (val < -400 || val > 1250)
			return -ENODATA;
		*temp = val * 100;
		return 0;
	}
	if (!strcmp(name, "mtktscharger")) {
		ret = charger_dev_get_adc(info->chg1_dev, ADC_CHANNEL_TEMP_JC, &val, &hi);
		if (ret < 0)
			return ret;
		*temp = val * 1000;
		return 0;
	}
	ret = iio_read_channel_processed(!strcmp(name, "usb_left") ?
			info->usb_temp_v_l_chan : info->usb_temp_v_r_chan, &val);
	if (ret < 0)
		return ret;
	if (val > con_volt_20131[0])
		return -ERANGE;
	for (i = 1; i < ARRAY_SIZE(con_volt_20131); i++) {
		if (val < con_volt_20131[i])
			continue;
		*temp = con_temp_20131[i-1] * 1000 + (con_volt_20131[i-1] - val) * 1000 /
			(con_volt_20131[i-1] - con_volt_20131[i]);
		return 0;
	}
	return -ERANGE;
}

static const struct thermal_zone_device_ops peym_zops = { .get_temp = peym_get_temp };
static void peym_zone_drop(void *tz) { thermal_zone_device_unregister(tz); }
static void peym_zones(struct device *dev, struct charger_manager *info)
{
	static const char * const names[] = { "mtktsbattery", "mtktscharger", "usb_left", "usb_right" };
	struct thermal_zone_device *tz;
	int i;

	for (i = 0; i < ARRAY_SIZE(names); i++) {
		tz = thermal_tripless_zone_device_register(names[i], info, &peym_zops, NULL);
		if (IS_ERR(tz) || devm_add_action_or_reset(dev, peym_zone_drop, tz) ||
		    thermal_zone_device_enable(tz))
			dev_warn(dev, "thermal readout unavailable for %s\n", names[i]);
	}
}
