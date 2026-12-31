DEVICE_MODULES_PATH := $(OSSI_ROOT)/kernel_modules_6.6/kernel/kernel_device_modules-6.6
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/misc/mediatek/mmp/
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/staging/android/ion/
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/misc/mediatek/cam_timesync/
ccflags-y += -I$(DEVICE_MODULES_PATH)/include/dt-bindings/memory/
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/iommu/
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/clk/mediatek/
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/misc/mediatek/mtk-interconnect/
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/misc/mediatek/smi/
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/misc/mediatek/cameraisp/src/common/
ccflags-y += -I$(DEVICE_MODULES_PATH)/drivers/misc/mediatek/cameraisp/src/isp_6s/
ccflags-y += -I$(src) -I$(DEVICE_MODULES_PATH)/include -I$(DEVICE_MODULES_PATH)/include/uapi
ccflags-y += -Wno-error=missing-prototypes -ferror-limit=0
obj-m := camera_isp.o cam_qos.o archcounter_timesync.o
