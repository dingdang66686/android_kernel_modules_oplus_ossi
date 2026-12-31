obj-m := ossi-fp-id.o gf_tee.o
gf_tee-y := goodix_optical_fp/gf_spi_tee.o ossi-platform.o goodix_optical_fp/gf_netlink.o oplus_fp_common/fingerprint_event.o
ccflags-y += -DCONFIG_OPLUS_FINGERPRINT_GKI_ENABLE -DMTK_PLATFORM -DUSE_PROC_OPS -I$(VENDOR)/touchpanel/oplus_touchscreen_v2/touchpanel_notify
ifeq ($(OSSI_FP_TP_RELAY),1)
ccflags-y += -DOSSI_FP_TP_RELAY
endif
