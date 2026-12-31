# SPDX-License-Identifier: GPL-2.0-only
md_objs += eccci/mt6885/ccci_platform.o eccci/mt6885/ap_md_reg_dump.o \
           eccci/mt6885/md_sys1_platform.o eccci/mt6885/md1-power.o
ccflags-y += -I$(src)/eccci/mt6885 -I$(mtk)/include/mt-plat
