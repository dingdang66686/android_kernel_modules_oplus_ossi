// SPDX-License-Identifier: GPL-2.0-only
/* PEYM00 board resources for Oplus's G3S SPI transport. */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/pinctrl/consumer.h>
#include <linux/regulator/consumer.h>
#include <linux/spi/spi.h>
#include "goodix_optical_fp/gf_spi_tee.h"

struct ossi_fp {
	struct gpio_desc *irq, *reset, *cs;
	struct regulator *dvdd;
	struct pinctrl *pins;
	struct pinctrl_state *spi, *cs_func, *idle;
	bool enabled;
};

static struct ossi_fp *board(struct gf_dev *gf)
{
	return spi_get_drvdata(gf->spi);
}

static void put_pins(void *p)
{
	pinctrl_put(p);
}

int ossi_fp_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct device_node *np __free(device_node) =
		of_find_compatible_node(NULL, NULL, "goodix,goodix_fp");
	struct platform_device *pdev;
	struct ossi_fp *fp;
	struct fwnode_handle *fw;
	u32 cfg[3];
	int ret;

	if (!np || !of_device_is_compatible(dev->of_node, "oplus,oplus_fp") ||
	    of_property_read_u32_array(dev->of_node, "dvdd-config", cfg, 3) ||
	    cfg[0] != 3300000 || cfg[1] != 3300000)
		return -ENODEV;
	fp = devm_kzalloc(dev, sizeof(*fp), GFP_KERNEL);
	if (!fp)
		return -ENOMEM;
	fp->dvdd = devm_regulator_get_optional(dev, "dvdd");
	if (IS_ERR(fp->dvdd))
		return dev_err_probe(dev, PTR_ERR(fp->dvdd), "LDO5 supply\n");
	pdev = of_find_device_by_node(np);
	if (!pdev)
		return -EPROBE_DEFER;
	fp->pins = pinctrl_get(&pdev->dev);
	put_device(&pdev->dev);
	if (IS_ERR(fp->pins))
		return dev_err_probe(dev, PTR_ERR(fp->pins), "fingerprint pinctrl\n");
	ret = devm_add_action_or_reset(dev, put_pins, fp->pins);
	if (ret)
		return ret;
	fp->spi = pinctrl_lookup_state(fp->pins, "gf_spi_drive_6mA");
	fp->cs_func = pinctrl_lookup_state(fp->pins, "gf_cs_func");
	fp->idle = pinctrl_lookup_state(fp->pins, "default");
	if (IS_ERR(fp->spi) || IS_ERR(fp->cs_func) || IS_ERR(fp->idle))
		return dev_err_probe(dev, -EINVAL, "pin states\n");
	fw = of_fwnode_handle(np);
	fp->irq = devm_fwnode_gpiod_get(dev, fw, "irq", GPIOD_IN, "goodix_irq");
	if (IS_ERR(fp->irq))
		return dev_err_probe(dev, PTR_ERR(fp->irq), "IRQ GPIO\n");
	fp->reset = devm_fwnode_gpiod_get(dev, fw, "reset", GPIOD_OUT_LOW, "goodix_reset");
	if (IS_ERR(fp->reset))
		return dev_err_probe(dev, PTR_ERR(fp->reset), "reset GPIO\n");
	fp->cs = devm_fwnode_gpiod_get(dev, fw, "cs", GPIOD_OUT_LOW, "goodix_cs");
	if (IS_ERR(fp->cs))
		return dev_err_probe(dev, PTR_ERR(fp->cs), "CS GPIO\n");
	spi_set_drvdata(spi, fp);
	return 0;
}

int gf_parse_dts(struct gf_dev *gf)
{
	struct ossi_fp *fp = board(gf);
	int ret;

	gf->is_optical = true;
	ret = pinctrl_select_state(fp->pins, fp->idle);
	if (ret)
		return ret;
	return pinctrl_select_state(fp->pins, fp->spi);
}

int gf_power_on(struct gf_dev *gf)
{
	struct ossi_fp *fp = board(gf);
	int ret;

	if (fp->enabled)
		return 0;
	ret = regulator_set_voltage(fp->dvdd, 3300000, 3300000);
	if (ret)
		return ret;
	ret = regulator_enable(fp->dvdd);
	if (!ret)
		fp->enabled = true;
	return ret;
}

int gf_rst_pull_down(struct gf_dev *gf)
{
	gpiod_set_value_cansleep(board(gf)->reset, 0);
	return 0;
}

int gf_cs_pull_down(struct gf_dev *gf)
{
	struct ossi_fp *fp = board(gf);
	int ret = pinctrl_select_state(fp->pins, fp->idle);

	return ret ?: gpiod_direction_output(fp->cs, 0);
}

int gf_power_off(struct gf_dev *gf)
{
	struct ossi_fp *fp = board(gf);
	int ret;

	if (!fp->enabled)
		return 0;
	gf_rst_pull_down(gf);
	gf_cs_pull_down(gf);
	ret = regulator_disable(fp->dvdd);
	if (!ret)
		fp->enabled = false;
	return ret;
}

void gf_cleanup(struct gf_dev *gf)
{
	gf_power_off(gf);
}

int gf_hw_reset(struct gf_dev *gf, unsigned int ms)
{
	struct ossi_fp *fp = board(gf);
	int ret;

	if (!fp->enabled)
		return -EHOSTDOWN;
	gf_rst_pull_down(gf);
	msleep(20);
	gpiod_set_value_cansleep(fp->reset, 1);
	gpiod_set_value_cansleep(fp->cs, 1);
	ret = pinctrl_select_state(fp->pins, fp->cs_func);
	msleep(ms);
	return ret;
}

int gf_power_reset(struct gf_dev *gf)
{
	int ret = gf_power_off(gf);

	if (ret)
		return ret;
	msleep(50);
	ret = gf_power_on(gf);
	return ret ?: gf_hw_reset(gf, 3);
}

int gf_irq_num(struct gf_dev *gf)
{
	return gpiod_to_irq(board(gf)->irq);
}
