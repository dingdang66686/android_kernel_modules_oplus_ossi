# SPDX-License-Identifier: GPL-2.0
md_objs += eccci/hif/ccci_hif.o eccci/hif/ccci_cldma_plat.o \
    eccci/hif/ccci_hif_cldma.o eccci/hif/ccci_hif_dpmaif.o \
    eccci/hif/dpmaif_drv.o eccci/hif/ccci_debug_info.o \
    eccci/hif/ccci_ringbuf.o eccci/hif/ccci_hif_ccif.o ccmni/ccmni.o
ccflags-y += -I$(src)/eccci/hif
