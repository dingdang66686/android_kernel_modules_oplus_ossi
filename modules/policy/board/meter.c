// SPDX-License-Identifier: GPL-2.0-only
/* Map 6.6 MT6359P power_supply units to MT6893R's original gauge API. */
#include <linux/power_supply.h>
#include <oplus_gauge.h>
#include <mt-plat/v1/charger_type.h>
#include "ossi-auth.h"

extern int peym_fg_event(unsigned int event, int select);
extern int charger_get_vbus(void);
static struct oplus_gauge_chip gauge;

static int read_meter(enum power_supply_property prop, int div, int error)
{
	union power_supply_propval val;
	struct power_supply *psy = power_supply_get_by_name("mtk-battery");
	int ret;

	if (!psy)
		return error;
	ret = power_supply_get_property(psy, prop, &val);
	power_supply_put(psy);
	return ret ? error : val.intval / div;
}

int battery_get_bat_voltage(void) { return read_meter(POWER_SUPPLY_PROP_VOLTAGE_NOW, 1000, -EIO); }
int battery_get_bat_current(void) { return read_meter(POWER_SUPPLY_PROP_CURRENT_NOW, 100, 0); }
int battery_get_bat_current_mA(void) { return battery_get_bat_current() / 10; }
int battery_get_bat_temperature(void) { return read_meter(POWER_SUPPLY_PROP_TEMP, 10, -127); }
int battery_get_soc(void) { return read_meter(POWER_SUPPLY_PROP_CAPACITY, 1, -1); }
int battery_get_uisoc(void) { return battery_get_soc(); }
int battery_get_vbus(void) { return charger_get_vbus(); }
int battery_meter_get_charger_voltage(void) { return charger_get_vbus(); }
int pmic_get_battery_voltage(void) { return battery_get_bat_voltage(); }
int pmic_get_charging_current(void) { return battery_get_bat_current_mA(); }
bool pmic_is_battery_exist(void) { return read_meter(POWER_SUPPLY_PROP_PRESENT, 1, 0) == 1; }
bool is_fuelgauge_apply(void) { return READ_ONCE(gauge.dev) != NULL; }
bool set_charge_power_sel(int sel) { return peym_fg_event(0x2000000, sel) != 0; }

/* No BIF device or PMIC VBUS switch on 21061. MT6360 owns VINOVP. */
int pmic_is_bif_exist(void) { return 0; }
int pmic_get_bif_battery_voltage(int *mv) { return -EOPNOTSUPP; }
int pmic_enable_hw_vbus_ovp(bool enable) { return -EOPNOTSUPP; }

static int meter_fg_30_get_battery_temperature(void) { return read_meter(POWER_SUPPLY_PROP_TEMP, 1, -1270); }
static int meter_fg_30_get_battery_soc(void) { return battery_get_uisoc(); }
static int meter_fg_30_get_average_current(void) { return -battery_get_bat_current_mA(); }
static int meter_fg_30_get_battery_fcc(void) { return read_meter(POWER_SUPPLY_PROP_CHARGE_FULL, 1000, -1); }
static int meter_fg_30_get_prev_battery_fcc(void) { return meter_fg_30_get_battery_fcc(); }
static int meter_fg_30_get_batt_remaining_capacity(void) { return read_meter(POWER_SUPPLY_PROP_CHARGE_COUNTER, 1000, -1); }
static int meter_fg_30_get_prev_batt_remaining_capacity(void) { return meter_fg_30_get_batt_remaining_capacity(); }
static bool meter_fg_30_get_battery_authenticate(void)
{
	int valid;
	return !ossi_battery_authentic(&valid) && valid == 1;
}
static int external_auth(void) { return meter_fg_30_get_battery_authenticate(); }
static struct oplus_external_auth_chip external = { .get_external_auth_hmac = external_auth };
static void meter_fg_30_set_battery_full(bool full)
{
	static bool done;

	if (full && !done && peym_fg_event(0x100000, 0))
		return;
	done = full;
}

#define FG_INTR_CHARGER_OUT 4
#define FG_INTR_CHARGER_IN 8
static void fg_in(struct work_struct *work) { peym_fg_event(FG_INTR_CHARGER_IN, 0); }
static void fg_out(struct work_struct *work) { peym_fg_event(FG_INTR_CHARGER_OUT, 0); }
static DECLARE_WORK(plug, fg_in);
static DECLARE_WORK(unplug, fg_out);
static struct workqueue_struct *events;

int wakeup_fg_algo_atomic(unsigned int event)
{
	if (!events)
		return -EAGAIN;
	if (event != FG_INTR_CHARGER_IN && event != FG_INTR_CHARGER_OUT)
		return -EINVAL;
	queue_work(events, event == FG_INTR_CHARGER_IN ? &plug : &unplug);
	return 0;
}

#include "meter-vendor.inc"

int peym_meter_init(struct device *dev)
{
	int state;

	if (ossi_battery_authentic(&state) == -ENODATA ||
	    !pmic_is_battery_exist() || battery_get_bat_voltage() <= 0 ||
	    battery_get_uisoc() < 0 || meter_fg_30_get_battery_temperature() == -1270)
		return -EPROBE_DEFER;
	if (!events)
		events = alloc_ordered_workqueue("peym-fg", WQ_MEM_RECLAIM);
	if (!events)
		return -ENOMEM;
	gauge.dev = dev;
	gauge.gauge_ops = &battery_meter_fg_30_gauge;
	oplus_external_auth_init(&external);
	oplus_gauge_init(&gauge);
	return 0;
}

void peym_meter_exit(void)
{
	if (events)
		destroy_workqueue(events);
	events = NULL;
}

MODULE_IMPORT_NS("IIO_CONSUMER");
