/*
 * Copyright (C) 2017 MediaTek Inc.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */
#include "imgsensor_hwcfg_custom.h"
struct IMGSENSOR_SENSOR_LIST
    gimgsensor_sensor_list_21061[MAX_NUM_OF_SUPPORT_SENSOR] = {
#if defined(OV64B_MIPI_RAW)
{OV64B_SENSOR_ID, SENSOR_DRVNAME_OV64B_MIPI_RAW, OV64B_MIPI_RAW_SensorInit},
#endif
#if defined(IMX471_MIPI_RAW)
{IMX471_SENSOR_ID, SENSOR_DRVNAME_IMX471_MIPI_RAW, IMX471_MIPI_RAW_SensorInit},
#endif
#if defined(IMX355_MIPI_RAW)
{IMX355_SENSOR_ID, SENSOR_DRVNAME_IMX355_MIPI_RAW, IMX355_MIPI_RAW_SensorInit},
#endif
#if defined(OV02B10_MIPI_RAW)
{OV02B10_SENSOR_ID, SENSOR_DRVNAME_OV02B10_MIPI_RAW, OV02B10_MIPI_RAW_SensorInit},
#endif
    /*  ADD sensor driver before this line */
    {0, {0}, NULL}, /* end of list */
};
struct IMGSENSOR_HW_CFG imgsensor_custom_config_21061[] = {
    {
        IMGSENSOR_SENSOR_IDX_MAIN,
        IMGSENSOR_I2C_DEV_0,
        {
            {IMGSENSOR_HW_PIN_MCLK,  IMGSENSOR_HW_ID_MCLK},
            {IMGSENSOR_HW_PIN_AVDD,  IMGSENSOR_HW_ID_REGULATOR},
            {IMGSENSOR_HW_PIN_DOVDD, IMGSENSOR_HW_ID_REGULATOR},
            {IMGSENSOR_HW_PIN_DVDD,  IMGSENSOR_HW_ID_GPIO},
            {IMGSENSOR_HW_PIN_PDN,   IMGSENSOR_HW_ID_GPIO},
            {IMGSENSOR_HW_PIN_RST,   IMGSENSOR_HW_ID_GPIO},
            {IMGSENSOR_HW_PIN_NONE,  IMGSENSOR_HW_ID_NONE},
        },
    },
    {
        IMGSENSOR_SENSOR_IDX_SUB,
        IMGSENSOR_I2C_DEV_1,
        {
            {IMGSENSOR_HW_PIN_MCLK,  IMGSENSOR_HW_ID_MCLK},
            {IMGSENSOR_HW_PIN_AVDD,  IMGSENSOR_HW_ID_GPIO},
            {IMGSENSOR_HW_PIN_DOVDD, IMGSENSOR_HW_ID_REGULATOR},
            {IMGSENSOR_HW_PIN_DVDD,  IMGSENSOR_HW_ID_REGULATOR},
            {IMGSENSOR_HW_PIN_PDN,   IMGSENSOR_HW_ID_GPIO},
            {IMGSENSOR_HW_PIN_RST,   IMGSENSOR_HW_ID_GPIO},
            {IMGSENSOR_HW_PIN_NONE, IMGSENSOR_HW_ID_NONE},
        },
    },
    {
        IMGSENSOR_SENSOR_IDX_MAIN2,
        IMGSENSOR_I2C_DEV_2,
        {
            {IMGSENSOR_HW_PIN_MCLK,  IMGSENSOR_HW_ID_MCLK},
            {IMGSENSOR_HW_PIN_AVDD,  IMGSENSOR_HW_ID_REGULATOR},
            {IMGSENSOR_HW_PIN_DOVDD, IMGSENSOR_HW_ID_REGULATOR},
            {IMGSENSOR_HW_PIN_DVDD,  IMGSENSOR_HW_ID_REGULATOR},
            {IMGSENSOR_HW_PIN_RST,   IMGSENSOR_HW_ID_GPIO},
            {IMGSENSOR_HW_PIN_NONE,  IMGSENSOR_HW_ID_NONE},
        },
    },
    {
        IMGSENSOR_SENSOR_IDX_SUB2,
        IMGSENSOR_I2C_DEV_3,
        {
            {IMGSENSOR_HW_PIN_MCLK,  IMGSENSOR_HW_ID_MCLK},
            {IMGSENSOR_HW_PIN_AVDD,  IMGSENSOR_HW_ID_REGULATOR},
            {IMGSENSOR_HW_PIN_DOVDD, IMGSENSOR_HW_ID_REGULATOR},
            {IMGSENSOR_HW_PIN_RST,   IMGSENSOR_HW_ID_GPIO},
            {IMGSENSOR_HW_PIN_NONE,  IMGSENSOR_HW_ID_NONE},
        },
    },

    {IMGSENSOR_SENSOR_IDX_NONE}
};
struct IMGSENSOR_HW_POWER_SEQ sensor_power_sequence_21061[] = {
#if defined(OV64B_MIPI_RAW)
    {
        SENSOR_DRVNAME_OV64B_MIPI_RAW,
        {
            {RST, Vol_Low, 1},
            {SensorMCLK, Vol_High, 1},
            {AVDD, Vol_2800, 2},
            {DOVDD, Vol_1800, 1},
            {DVDD, Vol_1100, 5},
            {RST, Vol_High, 5},
        },
    },
#endif
#if defined(IMX471_MIPI_RAW)
    {
        SENSOR_DRVNAME_IMX471_MIPI_RAW,
        {
            {RST, Vol_Low, 1},
            {AVDD, Vol_2900, 0},
            {DVDD, Vol_1100, 0},
            {DOVDD, Vol_1800, 1},
            {SensorMCLK, Vol_High, 1},
            {RST, Vol_High, 2}
        },
    },
#endif
#if defined(IMX355_MIPI_RAW)
    {
        SENSOR_DRVNAME_IMX355_MIPI_RAW,
        {
            {RST, Vol_Low, 1},
            {AVDD, Vol_2800, 0},
            {DVDD, Vol_1200, 0},
            {DOVDD, Vol_1800, 1},
            {SensorMCLK, Vol_High, 1},
            {RST, Vol_High, 2},
        },
    },
#endif
#if defined(OV02B10_MIPI_RAW)
    {
        SENSOR_DRVNAME_OV02B10_MIPI_RAW,
        {
            {RST, Vol_Low, 1},
            {DOVDD, Vol_1800, 1},
            {AVDD, Vol_2800, 5, Vol_Low, 5},
            {RST, Vol_High, 5, Vol_Low, 5},
            {SensorMCLK, Vol_High, 5, Vol_Low, 5},
        },
    },
#endif
    /* add new sensor before this line */
    {NULL,},
};
struct CAMERA_DEVICE_INFO gImgEepromInfo= {
    .i4SensorNum = 4,
    .pCamModuleInfo = {
        {OV64B_SENSOR_ID,   0xA0, {0x00, 0x06}, 0xB0, 1, {0x92,0xFF,0xFF,0x94}, "Cam_r0", "ov64b2q"},
        {IMX471_SENSOR_ID,  0xA8, {0x00, 0x06}, 0xB0, 0, {0xFF,0xFF,0xFF,0xFF}, "Cam_f",  "imx471"},
        {IMX355_SENSOR_ID,  0xA2, {0x00, 0x06}, 0xB0, 0, {0xFF,0xFF,0xFF,0xFF}, "Cam_r1", "imx355"},
        {OV02B10_SENSOR_ID, 0xA4, {0x00, 0x06}, 0xE0, 0, {0xFF,0xFF,0xFF,0xFF}, "Cam_r2", "ov02b10"},
    },

    .i4MWDataIdx = IMGSENSOR_SENSOR_IDX_MAIN2,
    .i4MTDataIdx = 0xFF,
    .i4FrontDataIdx = 0xFF,
    .i4NormDataLen = 40,
    .i4MWDataLen = DUALCAM_CALI_DATA_LENGTH_TOTAL_QCOM,
    .i4MWStereoAddr = {OV64B_STEREO_START_ADDR, IMX355_STEREO_START_ADDR},
    .i4MTStereoAddr = {0xFFFF, 0xFFFF},
    .i4FrontStereoAddr = {0xFFFF, 0xFFFF},
    .i4DistortionAddr = IMX355_DISTORTIONPARAMS_START_ADDR,
};
// SPDX-License-Identifier: GPL-2.0
/* PEYM00 glue for imgsensor_hwcfg_mt6885.c and the live panel regulator. */
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/of.h>

static DEFINE_MUTEX(power_lock);
static struct regulator *vcamio;
static struct regmap *fan;
static struct pinctrl *pins;
static unsigned int users[8], steps[4];
static bool borrowed[8];
static struct IMGSENSOR_HW_DEVICE *mclk;

/* Selectors from fan53870_cam_ldo_set_voltage(). Don't reset the chip,
 * write a full enable byte, or take ownership of a boot-enabled rail. */
static int fan_supply(unsigned int n, int mv, bool on)
{
	static const int voltage[] = {0,1100,1250,0,0,2800,2900,2850};
	static const u8 code[] = {0,0x89,0x9b,0,0,0xb3,0xbf,0xb9};
	unsigned int v, mask;
	int err;

	if (n >= ARRAY_SIZE(code) || !code[n] || voltage[n] != mv)
		return -EINVAL;
	mask = BIT(n-1);
	if (!on) {
		if (!users[n]) return -EINVAL;
		if (users[n] == 1 && !borrowed[n]) {
			err = regmap_update_bits(fan, 3, mask, 0);
			if (err) return err;
		}
		users[n]--;
		return 0;
	}
	if (users[n]) {
		users[n]++;
		return 0;
	}
	err = regmap_read(fan, 3, &v);
	if (err) return err;
	borrowed[n] = v & mask;
	if (!borrowed[n]) {
		err = regmap_write(fan, 3+n, code[n]);
		if (err) return err;
		err = regmap_update_bits(fan, 0xb+(n-1)/2, n%2 ? 7 : 0x38, 0);
		if (err) return err;
	}
	err = regmap_read(fan, 3+n, &v);
	if (err || v != code[n]) return err ?: -EBUSY;
	if (!borrowed[n]) {
		err = regmap_update_bits(fan, 3, mask, mask);
		if (err) return err;
	}
	users[n]++;
	return 0;
}

int ossi_af_supply(bool on);
int ossi_af_supply(bool on)
{
	guard(mutex)(&power_lock);
	return fan_supply(6, 2900, on);
}

extern int ossi_lens_init(struct device *dev);

static int set_pin(const char *name)
{
	struct pinctrl_state *st = pinctrl_lookup_state(pins, name);

	return IS_ERR(st) ? PTR_ERR(st) : pinctrl_select_state(pins, st);
}

static int change_pin(int id, struct IMGSENSOR_HW_POWER_INFO *p, bool on)
{
	static const int fan53870_avdd[4][2] = {{7,2850},{0,0},{5,2800},{5,2800}};
	static const int fan53870_dvdd[3][2] = {{0,0},{1,1100},{2,1250}};
	int level = on ? p->pin_state_on : p->pin_state_off;
	char name[28];
	int ret;

	switch (p->pin) {
	case RST:
		snprintf(name, sizeof(name), "cam%d_rst%d", id, level == Vol_High);
		ret = set_pin(name);
		break;
	case SensorMCLK:
		ret = mclk->set(mclk->pinstance, id, p->pin, level);
		break;
	case DOVDD:
		ret = on ? regulator_enable(vcamio) : regulator_disable(vcamio);
		break;
	case AVDD:
		ret = id == 1 ? set_pin(on ? "cam1_ldo_vcama_1" : "cam1_ldo_vcama_0") :
			fan_supply(fan53870_avdd[id][0], fan53870_avdd[id][1], on);
		break;
	case DVDD:
		if (id >= ARRAY_SIZE(fan53870_dvdd)) return -EINVAL;
		ret = !id ? set_pin(on ? "cam0_ldo_vcamd_1" : "cam0_ldo_vcamd_0") :
			fan_supply(fan53870_dvdd[id][0], fan53870_dvdd[id][1], on);
		break;
	default:
		return -EINVAL;
	}
	if (ret)
		pr_err("PEYM00 slot %d pin %d enable %d failed %d\n", id, p->pin, on, ret);
	if (p->pin_on_delay)
		fsleep(p->pin_on_delay * 1000);
	return ret;
}

static int power_down(int id)
{
	struct IMGSENSOR_HW_POWER_INFO *seq = sensor_power_sequence_21061[id].pwr_info;
	int ret = 0;

	while (steps[id])
		ret |= change_pin(id, &seq[--steps[id]], false);
	return ret;
}

enum IMGSENSOR_RETURN imgsensor_hw_power(struct IMGSENSOR_HW *hw,
		struct IMGSENSOR_SENSOR *sensor, enum IMGSENSOR_HW_POWER_STATUS status)
{
	unsigned int id = sensor->inst.sensor_idx;
	struct IMGSENSOR_HW_POWER_INFO *seq;
	int ret = 0;

	if (id >= ARRAY_SIZE(steps)) return IMGSENSOR_RETURN_ERROR;
	mutex_lock(&power_lock);
	seq = sensor_power_sequence_21061[id].pwr_info;
	if (status == IMGSENSOR_HW_POWER_STATUS_OFF) {
		ret = power_down(id);
	} else if (!steps[id]) {
		while (steps[id] < IMGSENSOR_HW_POWER_INFO_MAX && seq[steps[id]].pin) {
			ret = change_pin(id, &seq[steps[id]], true);
			if (ret) {
				power_down(id);
				break;
			}
			steps[id]++;
		}
	}
	mutex_unlock(&power_lock);
	return ret ? IMGSENSOR_RETURN_ERROR : IMGSENSOR_RETURN_SUCCESS;
}

enum IMGSENSOR_RETURN imgsensor_hw_init(struct IMGSENSOR_HW *hw)
{
	struct device *dev = &hw->common.pplatform_device->dev;
	struct device_node *node;
	struct i2c_client *client;

	vcamio = devm_regulator_get_optional(dev, "ossi-vcamio");
	if (IS_ERR(vcamio) || regulator_set_voltage(vcamio, 1800000, 1800000))
		return dev_err_probe(dev, -ENODEV, "VCAMIO unavailable\n");
	node = of_find_node_by_path("/soc/i2c@11d04000/i2c-bus/fan53870@35");
	client = of_find_i2c_device_by_node(node);
	of_node_put(node);
	if (!client) return IMGSENSOR_RETURN_ERROR;
	fan = dev_get_regmap(&client->dev, NULL);
	if (fan && !device_link_add(dev, &client->dev, DL_FLAG_AUTOREMOVE_CONSUMER))
		fan = NULL;
	put_device(&client->dev);
	if (!fan) return dev_err_probe(dev, -ENODEV, "FAN53870 unavailable\n");
	pins = devm_pinctrl_get(dev);
	if (IS_ERR(pins)) return IMGSENSOR_RETURN_ERROR;
	mutex_init(&hw->common.pinctrl_mutex);
	imgsensor_hw_mclk_open(&mclk);
	hw->pdev[IMGSENSOR_HW_ID_MCLK] = mclk;
	if (mclk->init(mclk->pinstance, &hw->common))
		return IMGSENSOR_RETURN_ERROR;
	return ossi_lens_init(dev);
}

enum IMGSENSOR_RETURN imgsensor_hw_release_all(struct IMGSENSOR_HW *hw)
{
	int i;
	mutex_lock(&power_lock);
	for (i = 0; i < ARRAY_SIZE(steps); ++i)
		power_down(i);
	mutex_unlock(&power_lock);
	return IMGSENSOR_RETURN_SUCCESS;
}

enum IMGSENSOR_RETURN imgsensor_hw_dump(struct IMGSENSOR_HW *hw)
{
	pr_info("PEYM00 power steps %u %u %u %u\n", steps[0], steps[1], steps[2], steps[3]);
	return IMGSENSOR_RETURN_SUCCESS;
}
