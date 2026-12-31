ccflags-y += -I$(src) -I$(src)/mtk-vcu -I$(src)/mtk-vcodec -I$(src)/mtk-vcodec/mt6885
ccflags-y += -I$(srctree)/drivers/clk/mediatek/ossi
ccflags-y += -DCONFIG_VIDEO_MEDIATEK_VCU=1 -DCONFIG_VIDEO_MEDIATEK_VCU_WO_FUSE=1
ccflags-y += -Wno-error=missing-prototypes -Wno-error=unused-function -ferror-limit=0
obj-m := clk-mt6893-video.o mtk-video-6893.o
mtk-vcu-ossi-y := mtk-vcu/mtk_vcu.o mtk-vcu/mtk_vcodec_mem.o
mtk-vcodec-common-y := mtk-vcodec/mt6885/mtk_vcodec_intr.o mtk-vcodec/mtk_vcodec_util.o
mtk-vcodec-dec-y := $(addprefix mtk-vcodec/,mtk_vcodec_dec_drv.o vdec_drv_if.o mtk_vcodec_dec.o mt6885/mtk_vcodec_dec_pm.o vdec/vdec_common_if.o vdec/vdec_log_if.o vdec_vcu_if.o)
mtk-vcodec-enc-y := $(addprefix mtk-vcodec/,mtk_vcodec_enc_drv.o venc_drv_if.o mtk_vcodec_enc.o mt6885/mtk_vcodec_enc_pm.o venc/venc_common_if.o venc/venc_log_if.o venc_vcu_if.o)
ccflags-y += -include $(src)/compat.h
mtk-video-6893-y := core.o $(mtk-vcu-ossi-y) $(mtk-vcodec-common-y) $(mtk-vcodec-dec-y) $(mtk-vcodec-enc-y)
obj-m += mt6893-video-pd.o
CFLAGS_mt6893-video-pd.o += -I$(srctree)/drivers/pmdomain/mediatek -I$(srctree)/drivers/gpu/drm/panfrost
obj-m += mt6893-video-ion.o
obj-m += mt6893-mdp.o
mt6893-mdp-y := mdp/bridge.o
CFLAGS_REMOVE_mdp/bridge.o += -include $(src)/compat.h
