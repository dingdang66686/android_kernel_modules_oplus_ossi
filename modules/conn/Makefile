obj-m += connadp/ conninfra/
subdir-ccflags-y += -DCONFIG_MTK_COMBO_CHIP_CONSYS_6893=1 -DCONFIG_MTK_COMBO_MODULE=1
subdir-ccflags-y += -I$(DEVICE_MODULES_PATH)/include -I$(DEVICE_MODULES_PATH)/include/uapi
subdir-ccflags-y += -Wno-error=missing-prototypes
obj-m += emi/
subdir-ccflags-y += -DCONFIG_MTK_EMI_LEGACY_MODULE=1
obj-m += lbat/
subdir-ccflags-y += -Werror=format-insufficient-args -Werror=format-extra-args
