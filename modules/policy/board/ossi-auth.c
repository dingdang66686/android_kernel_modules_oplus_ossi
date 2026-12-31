// SPDX-License-Identifier: GPL-2.0-only
/* PEYM00 battery authentication. Vendor SWI and ECC linked unchanged. */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/random.h>
#include "oplus_optiga.h"
#include "Platform/board.h"
#include "ECC/Optiga_Ecc.h"
#include "SWI/Optiga_Nvm.h"
#include "ossi-auth.h"

/* SWI uses global state. Only the single PEYM00 device may own this bus. */
static struct oplus_optiga_chip chip;
static struct gpio_desc *data;
static bool io_error;
static int result = -ENODATA;

struct oplus_optiga_chip *oplus_get_optiga_info(void)
{
	return &chip;
}

void set_optiga_pin(uint8_t level)
{
	if (gpiod_set_raw_value(data, level))
		io_error = true;
}

int get_optiga_pin(void)
{
	int val = gpiod_get_raw_value(data);

	if (val < 0)
		io_error = true;
	return val > 0;
}

void set_optiga_pin_dir(uint8_t dir)
{
	if (dir ? gpiod_direction_output_raw(data, 1) : gpiod_direction_input(data))
		io_error = true;
}

#define DEFAULT_ADDR 0
#define MAX_DEV 8
#define g_oplus_optiga_chip (&chip)
#define chg_err pr_debug
#include "vendor-auth.inc"

int ossi_battery_authentic(int *value)
{
	int state = READ_ONCE(result);

	if (state < 0)
		return state;
	*value = state;
	return 0;
}

static void authenticate(struct work_struct *work)
{
	unsigned int i;
	int state = -EIO;

	/* Never accept a cached boot argument or a partial transfer. */
	if (wait_for_random_bytes())
		return;
	for (i = 0; i < 5; i++) {
		io_error = false;
		state = optiga_authenticate();
		if (io_error)
			state = -EIO;
		if (state == 1)
			break;
		msleep(20);
	}
	WRITE_ONCE(result, state);
	dev_info(chip.dev, "battery authentication result %d\n", state);
}

static int auth_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct pinctrl *p;
	struct gpio_desc *line;
	u32 cpu, key;

	if (!of_machine_is_compatible("oplus,ossi") ||
	    !of_node_name_eq(dev->of_node, "optiga") ||
	    of_property_read_u32(dev->of_node, "key-id", &key) || key != 1 ||
	    of_property_read_u32(dev->of_node, "cpu-id", &cpu) || cpu >= nr_cpu_ids)
		return -ENODEV;
	if (data)
		return -EBUSY;
	p = devm_pinctrl_get_select(dev, "optiga_active");
	if (IS_ERR(p))
		return dev_err_probe(dev, PTR_ERR(p), "battery pinctrl\n");
	line = devm_gpiod_get(dev, "data", GPIOD_ASIS);
	if (IS_ERR(line))
		return dev_err_probe(dev, PTR_ERR(line), "battery SWI\n");
	if (gpiod_cansleep(line) || gpiod_is_active_low(line))
		return -EINVAL;
	if (gpiod_direction_output_raw(line, 0))
		return -EIO;
	data = line;
	chip.dev = dev;
	chip.key_id = key;
	chip.cpu_id = cpu;
	spin_lock_init(&chip.slock);
	Ecc_SwitchKey(key);
	Nvm_SwitchUID(key);
	INIT_DELAYED_WORK(&chip.auth_work, authenticate);
	schedule_delayed_work_on(cpu_online(cpu) ? cpu : WORK_CPU_UNBOUND,
				 &chip.auth_work, 0);
	flush_delayed_work(&chip.auth_work);
	return 0;
}

static void auth_remove(struct platform_device *pdev)
{
	cancel_delayed_work_sync(&chip.auth_work);
	WRITE_ONCE(result, -ENODATA);
	gpiod_direction_input(data);
	data = NULL;
}

static const struct of_device_id auth_of_match[] = {
	{ .compatible = "oplus-optiga" }, {}
};
MODULE_DEVICE_TABLE(of, auth_of_match);

struct platform_driver ossi_auth_driver = {
	.probe = auth_probe,
	.remove = auth_remove,
	.driver = {
		.name = "ossi-optiga",
		.of_match_table = auth_of_match,
		.suppress_bind_attrs = true,
	},
};
