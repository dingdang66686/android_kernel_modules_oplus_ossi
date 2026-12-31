obj-m += emi-mpu.o
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/misc/mediatek/include/
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/memory/mediatek/
# MT6893 shares the level-triggered EMI interrupt with Device MPU.
# Match kernel/configs/mt6893_overlay.config in the out-of-tree build.
ccflags-y += -DCONFIG_MTK_DEVMPU_EMI_MODULE=1
