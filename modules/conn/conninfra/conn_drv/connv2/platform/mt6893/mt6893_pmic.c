// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#define pr_fmt(fmt) KBUILD_MODNAME "@(%s:%d) " fmt, __func__, __LINE__

#include <connectivity_build_in_adapter.h>
#include <linux/memblock.h>
#include <linux/platform_device.h>
#include <linux/of_reserved_mem.h>

#include "pmic_mng.h"
#if (COMMON_KERNEL_PMIC_SUPPORT)
#include <linux/regmap.h>
#include "mt6893_pmic.h"
#else
#include <pmic_api_buck.h>
#include <linux/mfd/mt6359p/registers.h>
#endif
#include <linux/regulator/consumer.h>
#include <linux/pwrseq/consumer.h>
#include <linux/notifier.h>

#include "consys_hw.h"
#include "consys_reg_util.h"
#include "osal.h"
#include "mt6893.h"
#include "mt6893_pos.h"
#include "mt6893_consys_reg.h"
#include "mt6893_consys_reg_offset.h"

/*******************************************************************************
*                         C O M P I L E R   F L A G S
********************************************************************************
*/

/*******************************************************************************
*                                 M A C R O S
********************************************************************************
*/


/*******************************************************************************
*                    E X T E R N A L   R E F E R E N C E S
********************************************************************************
*/

/*******************************************************************************
*                              C O N S T A N T S
********************************************************************************
*/

/*******************************************************************************
*                             D A T A   T Y P E S
********************************************************************************
*/

/*******************************************************************************
*                  F U N C T I O N   D E C L A R A T I O N S
********************************************************************************
*/

static int consys_plt_pmic_get_from_dts(struct platform_device *pdev, struct conninfra_dev_cb* dev_cb);

static int consys_plt_pmic_common_power_ctrl(unsigned int enable, unsigned int curr_status, unsigned int next_status);
static int consys_plt_pmic_wifi_power_ctrl(unsigned int enable);
static int consys_plt_pmic_bt_power_ctrl(unsigned int enable);
static int consys_plt_pmic_gps_power_ctrl(unsigned int enable);
static int consys_plt_pmic_fm_power_ctrl(unsigned int enable);
static int consys_plt_pmic_event_notifier(unsigned int id, unsigned int event);

/*******************************************************************************
*                            P U B L I C   D A T A
********************************************************************************
*/

static struct pwrseq_desc *bt_boost;

static int consys_plt_pmic_raise_voltage(unsigned int drv_type, bool raise, bool onoff)
{
	/* A forced shutdown drops every active radio, including the BT vote. */
	if (!onoff || (drv_type != CONNDRV_TYPE_BT &&
		       (raise || drv_type != CONNDRV_TYPE_CONNINFRA)))
		return 0;
	return raise ? pwrseq_enable(bt_boost) : pwrseq_disable(bt_boost);
}

struct consys_platform_pmic_ops g_consys_platform_pmic_ops_mt6893 = {
	.consys_pmic_raise_voltage = consys_plt_pmic_raise_voltage,
	.consys_pmic_get_from_dts = consys_plt_pmic_get_from_dts,
	/* vcn 18 */
	.consys_pmic_common_power_ctrl = consys_plt_pmic_common_power_ctrl,
	.consys_pmic_wifi_power_ctrl = consys_plt_pmic_wifi_power_ctrl,
	.consys_pmic_bt_power_ctrl = consys_plt_pmic_bt_power_ctrl,
	.consys_pmic_gps_power_ctrl = consys_plt_pmic_gps_power_ctrl,
	.consys_pmic_fm_power_ctrl = consys_plt_pmic_fm_power_ctrl,
	.consys_pmic_event_notifier = consys_plt_pmic_event_notifier,
};

static struct pwrseq_desc *conn_common, *wifi_rf, *bt_rf;
static struct notifier_block vcn13_nb;

static struct conninfra_dev_cb* g_dev_cb;


/*******************************************************************************
*                           P R I V A T E   D A T A
********************************************************************************
*/

/*******************************************************************************
*                              F U N C T I O N S
********************************************************************************
*/

static int consys_vcn13_oc_notify(struct notifier_block *nb, unsigned long event,
				  void *unused)
{
	static int oc_counter = 0;
	static int oc_dump = 0;

	if (event != REGULATOR_EVENT_OVER_CURRENT)
		return NOTIFY_OK;

	oc_counter++;
	pr_info("[%s] VCN13 OC times: %d\n", __func__, oc_counter);

	if (oc_counter <= 30)
		oc_dump = 1;
	else if (oc_counter == (oc_dump * 100))
		oc_dump++;
	else
		return NOTIFY_OK;

	if (g_dev_cb != NULL && g_dev_cb->conninfra_pmic_event_notifier != NULL)
		g_dev_cb->conninfra_pmic_event_notifier(0, 0);
	return NOTIFY_OK;
}

static int consys_plt_pmic_event_notifier(unsigned int id, unsigned int event)
{
#define ATOP_DUMP_NUM 10
#define LOG_TMP_BUF_SZ 256
	int ret;
	unsigned int adie_value = 0;
	unsigned int value1 = 0, value2 = 0, value3 = 0;
	const unsigned int adie_cr_list[ATOP_DUMP_NUM] = {
		0xa10, 0x90, 0x94, 0xa0,
		0xa18, 0xa1c, 0xc8, 0x3c,
		0x0b4, 0x34c
	};
	int index;
	char tmp[LOG_TMP_BUF_SZ] = {'\0'};
	char tmp_buf[LOG_TMP_BUF_SZ] = {'\0'};

	consys_hw_is_bus_hang();
	ret = consys_hw_force_conninfra_wakeup();
	if (ret) {
		pr_err("[%s] force conninfra wakeup fail\n", __func__);
		return NOTIFY_OK;
	}

	value1 = CONSYS_REG_READ(CON_REG_INFRA_CFG_ADDR + CONN_INFRA_CFG_ADIE_CTL);
	value2 = CONSYS_REG_READ(CON_REG_WT_SPL_CTL_ADDR + 0xa8);
	if (consys_sema_acquire_timeout_mt6893(CONN_SEMA_CONN_INFRA_COMMON_SYSRAM_INDEX, CONN_SEMA_TIMEOUT) == CONN_SEMA_GET_SUCCESS) {
		value3 = CONSYS_REG_READ(CONN_INFRA_SYSRAM_BASE_ADDR + CONN_INFRA_SYSRAM_SW_CR_A_DIE_TOP_CK_EN_CTRL);
		consys_sema_release_mt6893(CONN_SEMA_CONN_INFRA_COMMON_SYSRAM_INDEX);
		pr_info("[VCN13] D-die: 0x1800_1900:0x%08x 0x1800_50A8:0x%08x 0x1805_2830:0x%08x\n", value1, value2, value3);
	} else {
		pr_info("[VCN13] D-die: 0x1800_1900:0x%08x 0x1800_50A8:0x%08x\n", value1, value2);
	}

	for (index = 0; index < ATOP_DUMP_NUM; index++) {
		consys_spi_read_mt6893(SYS_SPI_TOP, adie_cr_list[index], &adie_value);
		if (snprintf(tmp, LOG_TMP_BUF_SZ, " [0x%04x: 0x%08x]", adie_cr_list[index], adie_value) > 0)
			strncat(tmp_buf, tmp, strlen(tmp));
		else
			pr_notice("%s snprintf failed\n", __func__);
	}
	pr_info("[VCN13] ATOP:%s\n", tmp_buf);
	consys_hw_force_conninfra_sleep();

	return NOTIFY_OK;
}

int consys_plt_pmic_get_from_dts(struct platform_device *pdev, struct conninfra_dev_cb *cb)
{
	struct device *dev = &pdev->dev;
	struct regulator *vcn13;

	conn_common = devm_pwrseq_get(dev, "common");
	if (IS_ERR(conn_common))
		return dev_err_probe(dev, PTR_ERR(conn_common), "common power sequencer\n");
	wifi_rf = devm_pwrseq_get(dev, "wifi");
	if (IS_ERR(wifi_rf))
		return dev_err_probe(dev, PTR_ERR(wifi_rf), "Wi-Fi RF sequencer\n");
	bt_rf = devm_pwrseq_get(dev, "bt");
	if (IS_ERR(bt_rf))
		return dev_err_probe(dev, PTR_ERR(bt_rf), "BT RF sequencer\n");

	bt_boost = devm_pwrseq_get(dev, "bt-boost");
	if (IS_ERR(bt_boost))
		return dev_err_probe(dev, PTR_ERR(bt_boost), "BT VS2 sequencer\n");

	/* Only the sequencer owns the voltage and enable requests. */
	vcn13 = devm_regulator_get_optional(dev, "vcn13");
	if (IS_ERR(vcn13))
		return dev_err_probe(dev, PTR_ERR(vcn13), "VCN13 overcurrent notifier\n");
	g_dev_cb = cb;
	vcn13_nb.notifier_call = consys_vcn13_oc_notify;
	return devm_regulator_register_notifier(vcn13, &vcn13_nb);
}

int consys_plt_pmic_common_power_ctrl(unsigned int enable, unsigned int curr_status,
				     unsigned int next_status)
{
	if (enable)
		return curr_status ? 0 : pwrseq_enable(conn_common);
	return next_status ? 0 : pwrseq_disable(conn_common);
}

int consys_plt_pmic_wifi_power_ctrl(unsigned int enable)
{
	return enable ? pwrseq_enable(wifi_rf) : pwrseq_disable(wifi_rf);
}

int consys_plt_pmic_bt_power_ctrl(unsigned int enable)
{
	return enable ? pwrseq_enable(bt_rf) : pwrseq_disable(bt_rf);
}

int consys_plt_pmic_gps_power_ctrl(unsigned int enable)
{
	return 0;
}

int consys_plt_pmic_fm_power_ctrl(unsigned int enable)
{
	return 0;
}
