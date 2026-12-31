# SPDX-License-Identifier: GPL-2.0-only
policy_dir := $(src)
include $(policy_dir)/flags.mk
obj-m := ossi-oplus-chg.o
LDFLAGS_ossi-oplus-chg.o := -T $(src)/oplus_chg_module.lds
ccflags-y += -DADAPT_CHARGER_V1
ifeq ($(OSSI_BOARD),1)
KBUILD_EXTRA_SYMBOLS += $(src)/../gauge/Module.symvers
include $(src)/typec/Makefile.typec
include $(src)/charger/Makefile.charger
ccflags-y += -I$(src)/board -I$(src)/typec/inc -I$(src)/typec $(ossi_tcpc_flags)
ccflags-y += -DOSSI_VENDOR_BOARD
$(foreach o,$(ossi_charger_objects),$(eval CFLAGS_charger/$(o) += $(ossi_charger_flags)))
ossi-oplus-chg-y := $(addprefix charger/,$(ossi_charger_objects)) $(addprefix typec/,$(ossi_tcpc_objects))
ossi-oplus-chg-y += inputs.o
else
ccflags-y += -DCONFIG_TCPC_CLASS -DCONFIG_TCPC_MT6360 -DCONFIG_USB_POWER_DELIVERY -DCONFIG_USB_PD_VBUS_STABLE_TOUT=125 -DOPLUS_FEATURE_CHG_BASIC
endif
ossi-oplus-chg-y += oplus_charger.o oplus_gauge.o oplus_vooc.o oplus_short.o oplus_adapter.o oplus_quirks.o
ossi-oplus-chg-y += vooc_ic/oplus_vooc_fw.o oplus_chg_voter.o integration.o
ossi-oplus-chg-y += voocphy/oplus_voocphy.o voocphy/oplus_sc8547.o voocphy/oplus_sc8547_slave.o
ossi-oplus-chg-y += charger_ic/oplus_usbtemp.o charger_ic/oplus_short_ic.o charger_ic/oplus_switching.o
ossi-oplus-chg-y += oplus_chg_ops_manager.o oplus_chg_core.o oplus_chg_comm.o oplus_chg_track.o
ossi-oplus-chg-y += oplus_wireless.o oplus_pps.o oplus_pps_ops_manager.o oplus_debug_info.o oplus_configfs.o
ifeq ($(OSSI_BOARD),1)
OSSI_BOARD_OBJS ?= board.o meter.o mtk_switch_charging.o mtk_switch_charging2.o mtk_pdc_intf.o mtk_pe40_intf.o mtk_intf.o mtk_pe40.o mtk_pdc.o platform.o ossi-auth.o ossi-btb.o Platform/board.o SWI/Optiga_Auth.o SWI/Optiga_Nvm.o SWI/Optiga_Swi.o ECC/Optiga_Ecc.o ECC/Optiga_Math.o
$(foreach o,$(OSSI_BOARD_OBJS),$(eval CFLAGS_board/$(o) += -Wno-unused-variable))
ossi-oplus-chg-y += $(addprefix board/,$(OSSI_BOARD_OBJS)) platform-register.o
endif
