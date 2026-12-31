ccflags-y += -include linux/pinctrl/consumer.h -I$(src) -I$(OSSI_ROOT)/kernel_mtk6893/drivers/misc/mediatek/imgsensor/inc -I$(OSSI_ROOT)/kernel_mtk6893/drivers/misc/mediatek/imgsensor/src/common/v1_1 -I$(OSSI_ROOT)/kernel_mtk6893/drivers/misc/mediatek/imgsensor/src/common/v1_1/camera_hw
ccflags-y += -DNO_I2C_MTK -DOPLUS_FEATURE_CAMERA_COMMON -DSENSOR_PLATFORM_5G_H
ccflags-y += -DOV64B_MIPI_RAW -DIMX471_MIPI_RAW -DIMX355_MIPI_RAW -DOV02B10_MIPI_RAW
ccflags-y += -Wno-error=missing-prototypes -ferror-limit=0
obj-m += board-sensors.o
CFLAGS_imgsensor.o += -DCONFIG_MTK_CCU -I$(OSSI_ROOT)/kernel_modules_6.6/kernel/kernel_device_modules-6.6/drivers/misc/mediatek/ccu/inc
KBUILD_EXTRA_SYMBOLS += $(OSSI_MODULES)/camera/Module.symvers
ccflags-y += -I$(OSSI_ROOT)/kernel_mtk6893/drivers/misc/mediatek/cam_cal/inc -I$(OSSI_ROOT)/kernel_mtk6893/drivers/misc/mediatek/cam_cal/src/common/v2
obj-m += ossi-cam-cal.o
obj-m += ossi-project.o
ossi-project-y := project.o
ossi-cam-cal-y := eeprom_driver.o eeprom_i2c_common_driver.o
board-sensors-y := ak7375.o mclk.o imgsensor.o board.o eeprom.o imgsensor_i2c.o imgsensor_legacy.o ov64bmipiraw_Sensor.o imx471mipiraw_Sensor.o imx355mipiraw_Sensor.o ov02b10mipiraw_Sensor.o
