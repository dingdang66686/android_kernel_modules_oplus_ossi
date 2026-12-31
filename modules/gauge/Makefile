obj-m := mt6359p_battery.o mtk_battery_manager.o
mtk_battery_manager-y := mtk-battery-manager.o mtk_battery_interface.o
mt6359p_battery-y := mt6359p-gauge.o mtk_battery_coulomb_service.o mtk_battery.o mtk_battery_algo.o mtk_battery_daemon.o mtk_battery_interface.o
ccflags-y += -I$(OSSI_ROOT)/kernel_modules_6.6/kernel/kernel_device_modules-6.6/drivers/misc/mediatek/power_throttling -I$(OSSI_ROOT)/kernel_modules_6.6/kernel/kernel_device_modules-6.6/drivers/misc/mediatek/include -I$(OSSI_ROOT)/kernel_modules_6.6/kernel/kernel_device_modules-6.6/include -Wno-missing-prototypes -DOSSI_SUBBOARD_NTC -ferror-limit=0
