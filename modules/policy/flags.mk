# SPDX-License-Identifier: GPL-2.0-only
ccflags-y += -I$(policy_dir) -I$(policy_dir)/include -I$(policy_dir)/../board -I$(policy_dir)/../typec/inc
ccflags-y += -include $(policy_dir)/compat.h
ccflags-y += -DCONFIG_OPLUS_CHARGER -DCONFIG_OPLUS_CHARGER_MTK -DCONFIG_OPLUS_CHARGER_MTK6893
ccflags-y += -DCONFIG_OPLUS_CHARGER_MTK_CHGIC -DCONFIG_OPLUS_CHARGER_MTKAGING
ccflags-y += -DCONFIG_OPLUS_4400MV_BATTERY_SUPPORT -DCONFIG_OPLUS_SMART_CHARGER_SUPPORT
ccflags-y += -DCONFIG_OPLUS_CHECK_CHARGERID_VOLT -DCONFIG_OPLUS_SHORT_C_BATT_CHECK
ccflags-y += -DCONFIG_OPLUS_SHORT_IC_CHECK -DCONFIG_OPLUS_SHORT_HW_CHECK -DCONFIG_OPLUS_SHORT_USERSPACE
ccflags-y += -DCONFIG_OPLUS_CALL_MODE_SUPPORT -DCONFIG_OPLUS_CHIP_SOC_NODE -DCONFIG_OPLUS_SMOOTH_SOC
ccflags-y += -DCONFIG_OPLUS_RTC_DET_SUPPORT -DCONFIG_OPLUS_HVDCP_SUPPORT
ccflags-y += -Wno-missing-prototypes -Wno-strict-prototypes -Wno-unused-function
ccflags-y += -I$(OSSI_ROOT)/kernel_mtk6893/drivers/misc/mediatek/include -I$(OSSI_ROOT)/kernel_mtk6893/drivers/misc/mediatek/include/mt-plat/v1
