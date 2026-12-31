// SPDX-License-Identifier: GPL-2.0
/* MT6893 clocks from MediaTek 6.6, Copyright (c) 2021 MediaTek Inc. */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/clk-provider.h>
#include "clk-mtk.h"
#include "clk-gate.h"
#include "mt6893-clk.h"
static const struct mtk_gate_regs vde10_cg_regs = {
	.set_ofs = 0x0,
	.clr_ofs = 0x4,
	.sta_ofs = 0x0,
};

static const struct mtk_gate_regs vde11_cg_regs = {
	.set_ofs = 0x200,
	.clr_ofs = 0x204,
	.sta_ofs = 0x200,
};

static const struct mtk_gate_regs vde12_cg_regs = {
	.set_ofs = 0x8,
	.clr_ofs = 0xc,
	.sta_ofs = 0x8,
};

#define GATE_VDE10(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &vde10_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr_inv,	\
	}

#define GATE_VDE11(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &vde11_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr_inv,	\
	}

#define GATE_VDE12(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &vde12_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr_inv,	\
	}

static const struct mtk_gate vde1_clks[] = {
	/* VDE10 */
	GATE_VDE10(CLK_VDE1_VDEC_CKEN, "vde1_vdec_cken",
			"vdec_ck"/* parent */, 0),
	GATE_VDE10(CLK_VDE1_VDEC_ACTIVE, "vde1_vdec_active",
			"vdec_ck"/* parent */, 4),
	GATE_VDE10(CLK_VDE1_VDEC_CKEN_ENG, "vde1_vdec_cken_eng",
			"vdec_ck"/* parent */, 8),
	/* VDE11 */
	GATE_VDE11(CLK_VDE1_LAT_CKEN, "vde1_lat_cken",
			"vdec_ck"/* parent */, 0),
	GATE_VDE11(CLK_VDE1_LAT_ACTIVE, "vde1_lat_active",
			"vdec_ck"/* parent */, 4),
	GATE_VDE11(CLK_VDE1_LAT_CKEN_ENG, "vde1_lat_cken_eng",
			"vdec_ck"/* parent */, 8),
	/* VDE12 */
	GATE_VDE12(CLK_VDE1_LARB1_CKEN, "vde1_larb1_cken",
			"vdec_ck"/* parent */, 0),
};
static_assert(ARRAY_SIZE(vde1_clks) == CLK_VDE1_NR_CLK);
static const struct mtk_clk_desc vde1_desc = {
    .clks = vde1_clks, .num_clks = ARRAY_SIZE(vde1_clks),
};
static const struct mtk_gate_regs vde20_cg_regs = {
	.set_ofs = 0x0,
	.clr_ofs = 0x4,
	.sta_ofs = 0x0,
};

static const struct mtk_gate_regs vde21_cg_regs = {
	.set_ofs = 0x200,
	.clr_ofs = 0x204,
	.sta_ofs = 0x200,
};

static const struct mtk_gate_regs vde22_cg_regs = {
	.set_ofs = 0x8,
	.clr_ofs = 0xc,
	.sta_ofs = 0x8,
};

#define GATE_VDE20(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &vde20_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr_inv,	\
	}

#define GATE_VDE21(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &vde21_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr_inv,	\
	}

#define GATE_VDE22(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &vde22_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr_inv,	\
	}

static const struct mtk_gate vde2_clks[] = {
	/* VDE20 */
	GATE_VDE20(CLK_VDE2_VDEC_CKEN, "vde2_vdec_cken",
			"vdec_ck"/* parent */, 0),
	GATE_VDE20(CLK_VDE2_VDEC_ACTIVE, "vde2_vdec_active",
			"vdec_ck"/* parent */, 4),
	GATE_VDE20(CLK_VDE2_VDEC_CKEN_ENG, "vde2_vdec_cken_eng",
			"vdec_ck"/* parent */, 8),
	/* VDE21 */
	GATE_VDE21(CLK_VDE2_LAT_CKEN, "vde2_lat_cken",
			"vdec_ck"/* parent */, 0),
	GATE_VDE21(CLK_VDE2_LAT_ACTIVE, "vde2_lat_active",
			"vdec_ck"/* parent */, 4),
	GATE_VDE21(CLK_VDE2_LAT_CKEN_ENG, "vde2_lat_cken_eng",
			"vdec_ck"/* parent */, 8),
	/* VDE22 */
	GATE_VDE22(CLK_VDE2_LARB1_CKEN, "vde2_larb1_cken",
			"vdec_ck"/* parent */, 0),
};
static_assert(ARRAY_SIZE(vde2_clks) == CLK_VDE2_NR_CLK);
static const struct mtk_clk_desc vde2_desc = {
    .clks = vde2_clks, .num_clks = ARRAY_SIZE(vde2_clks),
};
static const struct mtk_gate_regs ven1_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_VEN1(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &ven1_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr_inv,	\
	}

static const struct mtk_gate ven1_clks[] = {
	GATE_VEN1(CLK_VEN1_CKE0_LARB, "ven1_cke0_larb",
			"venc_ck"/* parent */, 0),
	GATE_VEN1(CLK_VEN1_CKE1_VENC, "ven1_cke1_venc",
			"venc_ck"/* parent */, 4),
	GATE_VEN1(CLK_VEN1_CKE2_JPGENC, "ven1_cke2_jpgenc",
			"venc_ck"/* parent */, 8),
	GATE_VEN1(CLK_VEN1_CKE3_JPGDEC, "ven1_cke3_jpgdec",
			"venc_ck"/* parent */, 12),
	GATE_VEN1(CLK_VEN1_CKE4_JPGDEC_C1, "ven1_cke4_jpgdec_c1",
			"venc_ck"/* parent */, 16),
	GATE_VEN1(CLK_VEN1_CKE5_GALS, "ven1_cke5_gals",
			"venc_ck"/* parent */, 28),
};
static_assert(ARRAY_SIZE(ven1_clks) == CLK_VEN1_NR_CLK);
static const struct mtk_clk_desc ven1_desc = {
    .clks = ven1_clks, .num_clks = ARRAY_SIZE(ven1_clks),
};
static const struct mtk_gate_regs ven2_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_VEN2(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &ven2_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr_inv,	\
	}

static const struct mtk_gate ven2_clks[] = {
	GATE_VEN2(CLK_VEN2_CKE0_LARB, "ven2_cke0_larb",
			"venc_ck"/* parent */, 0),
	GATE_VEN2(CLK_VEN2_CKE1_VENC, "ven2_cke1_venc",
			"venc_ck"/* parent */, 4),
	GATE_VEN2(CLK_VEN2_CKE2_JPGENC, "ven2_cke2_jpgenc",
			"venc_ck"/* parent */, 8),
	GATE_VEN2(CLK_VEN2_CKE3_JPGDEC, "ven2_cke3_jpgdec",
			"venc_ck"/* parent */, 12),
	GATE_VEN2(CLK_VEN2_CKE4_JPGDEC_C1, "ven2_cke4_jpgdec_c1",
			"venc_ck"/* parent */, 16),
	GATE_VEN2(CLK_VEN2_CKE5_GALS, "ven2_cke5_gals",
			"venc_ck"/* parent */, 28),
};
static_assert(ARRAY_SIZE(ven2_clks) == CLK_VEN2_NR_CLK);
static const struct mtk_clk_desc ven2_desc = {
    .clks = ven2_clks, .num_clks = ARRAY_SIZE(ven2_clks),
};
static const struct mtk_gate_regs mdp0_cg_regs = {
	.set_ofs = 0x104,
	.clr_ofs = 0x108,
	.sta_ofs = 0x100,
};

static const struct mtk_gate_regs mdp1_cg_regs = {
	.set_ofs = 0x114,
	.clr_ofs = 0x118,
	.sta_ofs = 0x110,
};

static const struct mtk_gate_regs mdp2_cg_regs = {
	.set_ofs = 0x124,
	.clr_ofs = 0x128,
	.sta_ofs = 0x120,
};

#define GATE_MDP0(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &mdp0_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_MDP1(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &mdp1_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_MDP2(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &mdp2_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

static const struct mtk_gate mdp_clks[] = {
	/* MDP0 */
	GATE_MDP0(CLK_MDP_RDMA0, "mdp_rdma0",
			"mdp_ck"/* parent */, 0),
	GATE_MDP0(CLK_MDP_FG0, "mdp_fg0",
			"mdp_ck"/* parent */, 1),
	GATE_MDP0(CLK_MDP_HDR0, "mdp_hdr0",
			"mdp_ck"/* parent */, 2),
	GATE_MDP0(CLK_MDP_AAL0, "mdp_aal0",
			"mdp_ck"/* parent */, 3),
	GATE_MDP0(CLK_MDP_RSZ0, "mdp_rsz0",
			"mdp_ck"/* parent */, 4),
	GATE_MDP0(CLK_MDP_TDSHP0, "mdp_tdshp0",
			"mdp_ck"/* parent */, 5),
	GATE_MDP0(CLK_MDP_TCC0, "mdp_tcc0",
			"mdp_ck"/* parent */, 6),
	GATE_MDP0(CLK_MDP_WROT0, "mdp_wrot0",
			"mdp_ck"/* parent */, 7),
	GATE_MDP0(CLK_MDP_RDMA2, "mdp_rdma2",
			"mdp_ck"/* parent */, 8),
	GATE_MDP0(CLK_MDP_AAL2, "mdp_aal2",
			"mdp_ck"/* parent */, 9),
	GATE_MDP0(CLK_MDP_RSZ2, "mdp_rsz2",
			"mdp_ck"/* parent */, 10),
	GATE_MDP0(CLK_MDP_COLOR0, "mdp_color0",
			"mdp_ck"/* parent */, 11),
	GATE_MDP0(CLK_MDP_TDSHP2, "mdp_tdshp2",
			"mdp_ck"/* parent */, 12),
	GATE_MDP0(CLK_MDP_TCC2, "mdp_tcc2",
			"mdp_ck"/* parent */, 13),
	GATE_MDP0(CLK_MDP_WROT2, "mdp_wrot2",
			"mdp_ck"/* parent */, 14),
	GATE_MDP0(CLK_MDP_MUTEX0, "mdp_mutex0",
			"mdp_ck"/* parent */, 15),
	GATE_MDP0(CLK_MDP_RDMA1, "mdp_rdma1",
			"mdp_ck"/* parent */, 16),
	GATE_MDP0(CLK_MDP_FG1, "mdp_fg1",
			"mdp_ck"/* parent */, 17),
	GATE_MDP0(CLK_MDP_HDR1, "mdp_hdr1",
			"mdp_ck"/* parent */, 18),
	GATE_MDP0(CLK_MDP_AAL1, "mdp_aal1",
			"mdp_ck"/* parent */, 19),
	GATE_MDP0(CLK_MDP_RSZ1, "mdp_rsz1",
			"mdp_ck"/* parent */, 20),
	GATE_MDP0(CLK_MDP_TDSHP1, "mdp_tdshp1",
			"mdp_ck"/* parent */, 21),
	GATE_MDP0(CLK_MDP_TCC1, "mdp_tcc1",
			"mdp_ck"/* parent */, 22),
	GATE_MDP0(CLK_MDP_WROT1, "mdp_wrot1",
			"mdp_ck"/* parent */, 23),
	GATE_MDP0(CLK_MDP_RDMA3, "mdp_rdma3",
			"mdp_ck"/* parent */, 24),
	GATE_MDP0(CLK_MDP_AAL3, "mdp_aal3",
			"mdp_ck"/* parent */, 25),
	GATE_MDP0(CLK_MDP_RSZ3, "mdp_rsz3",
			"mdp_ck"/* parent */, 26),
	GATE_MDP0(CLK_MDP_COLOR1, "mdp_color1",
			"mdp_ck"/* parent */, 27),
	GATE_MDP0(CLK_MDP_TDSHP3, "mdp_tdshp3",
			"mdp_ck"/* parent */, 28),
	GATE_MDP0(CLK_MDP_TCC3, "mdp_tcc3",
			"mdp_ck"/* parent */, 29),
	GATE_MDP0(CLK_MDP_WROT3, "mdp_wrot3",
			"mdp_ck"/* parent */, 30),
	GATE_MDP0(CLK_MDP_APB_BUS, "mdp_apb_bus",
			"mdp_ck"/* parent */, 31),
	/* MDP1 */
	GATE_MDP1(CLK_MDP_MMSYSRAM, "mdp_mmsysram",
			"mdp_ck"/* parent */, 0),
	GATE_MDP1(CLK_MDP_APMCU_GALS, "mdp_apmcu_gals",
			"mdp_ck"/* parent */, 1),
	GATE_MDP1(CLK_MDP_FAKE_ENG0, "mdp_fake_eng0",
			"mdp_ck"/* parent */, 2),
	GATE_MDP1(CLK_MDP_FAKE_ENG1, "mdp_fake_eng1",
			"mdp_ck"/* parent */, 3),
	GATE_MDP1(CLK_MDP_SMI0, "mdp_smi0",
			"mdp_ck"/* parent */, 4),
	GATE_MDP1(CLK_MDP_IMG_DL_ASYNC0, "mdp_img_dl_async0",
			"mdp_ck"/* parent */, 5),
	GATE_MDP1(CLK_MDP_IMG_DL_ASYNC1, "mdp_img_dl_async1",
			"mdp_ck"/* parent */, 6),
	GATE_MDP1(CLK_MDP_IMG_DL_ASYNC2, "mdp_img_dl_async2",
			"mdp_ck"/* parent */, 7),
	GATE_MDP1(CLK_MDP_SMI1, "mdp_smi1",
			"mdp_ck"/* parent */, 8),
	GATE_MDP1(CLK_MDP_IMG_DL_ASYNC3, "mdp_img_dl_async3",
			"mdp_ck"/* parent */, 9),
	GATE_MDP1(CLK_MDP_RESERVED42, "mdp_reserved42",
			"mdp_ck"/* parent */, 10),
	GATE_MDP1(CLK_MDP_RESERVED43, "mdp_reserved43",
			"mdp_ck"/* parent */, 11),
	GATE_MDP1(CLK_MDP_SMI2, "mdp_smi2",
			"mdp_ck"/* parent */, 12),
	GATE_MDP1(CLK_MDP_RESERVED45, "mdp_reserved45",
			"mdp_ck"/* parent */, 13),
	GATE_MDP1(CLK_MDP_RESERVED46, "mdp_reserved46",
			"mdp_ck"/* parent */, 14),
	GATE_MDP1(CLK_MDP_RESERVED47, "mdp_reserved47",
			"mdp_ck"/* parent */, 15),
	/* MDP2 */
	GATE_MDP2(CLK_MDP_IMG0_IMG_DL_ASYNC0, "mdp_img0_dl_as0",
			"img1_ck"/* parent */, 0),
	GATE_MDP2(CLK_MDP_IMG0_IMG_DL_ASYNC1, "mdp_img0_dl_as1",
			"img1_ck"/* parent */, 1),
	GATE_MDP2(CLK_MDP_IMG1_IMG_DL_ASYNC2, "mdp_img1_dl_as2",
			"img2_ck"/* parent */, 8),
	GATE_MDP2(CLK_MDP_IMG1_IMG_DL_ASYNC3, "mdp_img1_dl_as3",
			"img2_ck"/* parent */, 9),
};
static_assert(ARRAY_SIZE(mdp_clks) == CLK_MDP_NR_CLK);
static const struct mtk_clk_desc mdp_desc = {
    .clks = mdp_clks, .num_clks = ARRAY_SIZE(mdp_clks),
};
static const struct mtk_gate_regs cam_m_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_CAM_M(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &cam_m_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

static const struct mtk_gate cam_m_clks[] = {
	GATE_CAM_M(CLK_CAM_M_LARB13, "cam_m_larb13",
			"cam_ck"/* parent */, 0),
	GATE_CAM_M(CLK_CAM_M_DFP_VAD, "cam_m_dfp_vad",
			"cam_ck"/* parent */, 1),
	GATE_CAM_M(CLK_CAM_M_LARB14, "cam_m_larb14",
			"cam_ck"/* parent */, 2),
	GATE_CAM_M(CLK_CAM_M_LARB15, "cam_m_larb15",
			"cam_ck"/* parent */, 3),
	GATE_CAM_M(CLK_CAM_M_CAM, "cam_m_cam",
			"cam_ck"/* parent */, 6),
	GATE_CAM_M(CLK_CAM_M_CAMTG, "cam_m_camtg",
			"cam_ck"/* parent */, 7),
	GATE_CAM_M(CLK_CAM_M_SENINF, "cam_m_seninf",
			"cam_ck"/* parent */, 8),
	GATE_CAM_M(CLK_CAM_M_CAMSV0, "cam_m_camsv0",
			"cam_ck"/* parent */, 9),
	GATE_CAM_M(CLK_CAM_M_CAMSV1, "cam_m_camsv1",
			"cam_ck"/* parent */, 10),
	GATE_CAM_M(CLK_CAM_M_CAMSV2, "cam_m_camsv2",
			"cam_ck"/* parent */, 11),
	GATE_CAM_M(CLK_CAM_M_CAMSV3, "cam_m_camsv3",
			"cam_ck"/* parent */, 12),
	GATE_CAM_M(CLK_CAM_M_CCU0, "cam_m_ccu0",
			"cam_ck"/* parent */, 13),
	GATE_CAM_M(CLK_CAM_M_CCU1, "cam_m_ccu1",
			"cam_ck"/* parent */, 14),
	GATE_CAM_M(CLK_CAM_M_MRAW0, "cam_m_mraw0",
			"cam_ck"/* parent */, 15),
	GATE_CAM_M(CLK_CAM_M_MRAW1, "cam_m_mraw1",
			"cam_ck"/* parent */, 16),
	GATE_CAM_M(CLK_CAM_M_FAKE_ENG, "cam_m_fake_eng",
			"cam_ck"/* parent */, 17),
};
static_assert(ARRAY_SIZE(cam_m_clks) == CLK_CAM_M_NR_CLK);
static const struct mtk_clk_desc cam_m_desc = {
    .clks = cam_m_clks, .num_clks = ARRAY_SIZE(cam_m_clks),
};
static const struct mtk_gate_regs cam_ra_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_CAM_RA(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &cam_ra_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

static const struct mtk_gate cam_ra_clks[] = {
	GATE_CAM_RA(CLK_CAM_RA_LARBX, "cam_ra_larbx",
			"cam_ck"/* parent */, 0),
	GATE_CAM_RA(CLK_CAM_RA_CAM, "cam_ra_cam",
			"cam_ck"/* parent */, 1),
	GATE_CAM_RA(CLK_CAM_RA_CAMTG, "cam_ra_camtg",
			"cam_ck"/* parent */, 2),
};
static_assert(ARRAY_SIZE(cam_ra_clks) == CLK_CAM_RA_NR_CLK);
static const struct mtk_clk_desc cam_ra_desc = {
    .clks = cam_ra_clks, .num_clks = ARRAY_SIZE(cam_ra_clks),
};
static const struct mtk_gate_regs cam_rb_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_CAM_RB(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &cam_rb_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

static const struct mtk_gate cam_rb_clks[] = {
	GATE_CAM_RB(CLK_CAM_RB_LARBX, "cam_rb_larbx",
			"cam_ck"/* parent */, 0),
	GATE_CAM_RB(CLK_CAM_RB_CAM, "cam_rb_cam",
			"cam_ck"/* parent */, 1),
	GATE_CAM_RB(CLK_CAM_RB_CAMTG, "cam_rb_camtg",
			"cam_ck"/* parent */, 2),
};
static_assert(ARRAY_SIZE(cam_rb_clks) == CLK_CAM_RB_NR_CLK);
static const struct mtk_clk_desc cam_rb_desc = {
    .clks = cam_rb_clks, .num_clks = ARRAY_SIZE(cam_rb_clks),
};
static const struct mtk_gate_regs cam_rc_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_CAM_RC(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &cam_rc_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

static const struct mtk_gate cam_rc_clks[] = {
	GATE_CAM_RC(CLK_CAM_RC_LARBX, "cam_rc_larbx",
			"cam_ck"/* parent */, 0),
	GATE_CAM_RC(CLK_CAM_RC_CAM, "cam_rc_cam",
			"cam_ck"/* parent */, 1),
	GATE_CAM_RC(CLK_CAM_RC_CAMTG, "cam_rc_camtg",
			"cam_ck"/* parent */, 2),
};
static_assert(ARRAY_SIZE(cam_rc_clks) == CLK_CAM_RC_NR_CLK);
static const struct mtk_clk_desc cam_rc_desc = {
    .clks = cam_rc_clks, .num_clks = ARRAY_SIZE(cam_rc_clks),
};
static const struct mtk_gate_regs imgsys1_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_IMGSYS1(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &imgsys1_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

static const struct mtk_gate imgsys1_clks[] = {
	GATE_IMGSYS1(CLK_IMGSYS1_LARB9, "imgsys1_larb9",
			"img1_ck"/* parent */, 0),
	GATE_IMGSYS1(CLK_IMGSYS1_LARB10, "imgsys1_larb10",
			"img1_ck"/* parent */, 1),
	GATE_IMGSYS1(CLK_IMGSYS1_DIP, "imgsys1_dip",
			"img1_ck"/* parent */, 2),
	GATE_IMGSYS1(CLK_IMGSYS1_MFB, "imgsys1_mfb",
			"img1_ck"/* parent */, 6),
	GATE_IMGSYS1(CLK_IMGSYS1_WPE, "imgsys1_wpe",
			"img1_ck"/* parent */, 7),
	GATE_IMGSYS1(CLK_IMGSYS1_MSS, "imgsys1_mss",
			"img1_ck"/* parent */, 8),
};
static_assert(ARRAY_SIZE(imgsys1_clks) == CLK_IMGSYS1_NR_CLK);
static const struct mtk_clk_desc imgsys1_desc = {
    .clks = imgsys1_clks, .num_clks = ARRAY_SIZE(imgsys1_clks),
};
static const struct mtk_gate_regs imgsys2_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_IMGSYS2(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &imgsys2_cg_regs,			\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

static const struct mtk_gate imgsys2_clks[] = {
	GATE_IMGSYS2(CLK_IMGSYS2_LARB9, "imgsys2_larb9",
			"img2_ck"/* parent */, 0),
	GATE_IMGSYS2(CLK_IMGSYS2_LARB10, "imgsys2_larb10",
			"img2_ck"/* parent */, 1),
	GATE_IMGSYS2(CLK_IMGSYS2_DIP, "imgsys2_dip",
			"img2_ck"/* parent */, 2),
	GATE_IMGSYS2(CLK_IMGSYS2_WPE, "imgsys2_wpe",
			"img2_ck"/* parent */, 7),
};
static_assert(ARRAY_SIZE(imgsys2_clks) == CLK_IMGSYS2_NR_CLK);
static const struct mtk_clk_desc imgsys2_desc = {
    .clks = imgsys2_clks, .num_clks = ARRAY_SIZE(imgsys2_clks),
};
static const struct of_device_id ids[] = {
    { .compatible = "mediatek,mt6893-vdecsys_soc", .data = &vde1_desc },
    { .compatible = "mediatek,mt6893-vdecsys", .data = &vde2_desc },
    { .compatible = "mediatek,mt6893-vencsys", .data = &ven1_desc },
    { .compatible = "mediatek,mt6893-vencsys_c1", .data = &ven2_desc },
    { .compatible = "mediatek,mt6893-mdpsys_config", .data = &mdp_desc },
    { .compatible = "mediatek,mt6893-camsys_main", .data = &cam_m_desc },
    { .compatible = "mediatek,mt6893-camsys_rawa", .data = &cam_ra_desc },
    { .compatible = "mediatek,mt6893-camsys_rawb", .data = &cam_rb_desc },
    { .compatible = "mediatek,mt6893-camsys_rawc", .data = &cam_rc_desc },
    { .compatible = "mediatek,mt6893-imgsys1", .data = &imgsys1_desc },
    { .compatible = "mediatek,mt6893-imgsys2", .data = &imgsys2_desc },
    {}
};
MODULE_DEVICE_TABLE(of, ids);
static struct platform_driver media_clk = {
    .probe = mtk_clk_simple_probe,
    .driver = { .name = "clk-mt6893-video", .of_match_table = ids,
                .suppress_bind_attrs = true },
};
builtin_platform_driver(media_clk);
MODULE_DESCRIPTION("MT6893 codec and MDP clocks");
MODULE_LICENSE("GPL");
