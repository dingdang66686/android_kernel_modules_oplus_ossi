/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from MediaTek clk-mt6885-pg.c */
#define STA_POWER_DOWN		0
#define STA_POWER_ON		1
#define INFRACFG_REG(offset)		(infracfg_base + offset)
#define SPM_REG(offset)			(spm_base + offset)
#define POWERON_CONFIG_EN	SPM_REG(0x0000)
#define PWR_STATUS		SPM_REG(0x016C)
#define MD1_PWR_CON		SPM_REG(0x300)
#define MD_EXT_BUCK_ISO_CON	SPM_REG(0x398)
#define  SPM_PROJECT_CODE    0xB16
#define PWR_RST_B                        (0x1 << 0)
#define PWR_ON                           (0x1 << 2)
#define MD1_PWR_STA_MASK                 (0x1 << 0)
#define INFRA_TOPAXI_PROTECTEN_SET			INFRACFG_REG(0x02A0)
#define INFRA_TOPAXI_PROTECTEN_CLR			INFRACFG_REG(0x02A4)
#define INFRA_TOPAXI_PROTECTEN_STA1			INFRACFG_REG(0x0228)
#define INFRA_TOPAXI_PROTECTEN_INFRA_VDNR_SET		INFRACFG_REG(0x0B84)
#define INFRA_TOPAXI_PROTECTEN_INFRA_VDNR_CLR		INFRACFG_REG(0x0B88)
#define INFRA_TOPAXI_PROTECTEN_INFRA_VDNR_STA1		INFRACFG_REG(0x0B90)
#define INFRA_TOPAXI_PROTECTEN_SUB_INFRA_VDNR_SET	INFRACFG_REG(0x0BB8)
#define INFRA_TOPAXI_PROTECTEN_SUB_INFRA_VDNR_CLR	INFRACFG_REG(0x0BBC)
#define INFRA_TOPAXI_PROTECTEN_SUB_INFRA_VDNR_STA1	INFRACFG_REG(0x0BC4)
#define MD1_PROT_STEP1_0_MASK            ((0x1 << 7))
#define MD1_PROT_STEP1_0_ACK_MASK        ((0x1 << 7))
#define MD1_PROT_STEP2_0_MASK            ((0x1 << 10) 					  |(0x1 << 21) 					  |(0x1 << 29))
#define MD1_PROT_STEP2_0_ACK_MASK        ((0x1 << 10) 					  |(0x1 << 21) 					  |(0x1 << 29))
#define MD1_PROT_STEP2_1_MASK            ((0x1 << 6) 					  |(0x1 << 7))
#define MD1_PROT_STEP2_1_ACK_MASK        ((0x1 << 6) 					  |(0x1 << 7))

static int spm_mtcmos_ctrl_md1(int state)
{
	ktime_t deadline;

	/* TINFO="enable SPM register control" */
	spm_write(POWERON_CONFIG_EN, (SPM_PROJECT_CODE << 16) | (0x1 << 0));

	if (state == STA_POWER_DOWN) {
		/* TINFO="Start to turn off MD1" */
		/* TINFO="Set bus protect - step1 : 0" */
		spm_write(INFRA_TOPAXI_PROTECTEN_SET, MD1_PROT_STEP1_0_MASK);
		deadline = ktime_add_ms(ktime_get(), 100);
		while ((spm_read(INFRA_TOPAXI_PROTECTEN_STA1) &
					MD1_PROT_STEP1_0_ACK_MASK) !=
					MD1_PROT_STEP1_0_ACK_MASK) {
			if (ktime_after(ktime_get(), deadline)) {
				pr_err("md1: MTCMOS timeout at %d\n", __LINE__);
				return -ETIMEDOUT;
			}
			cpu_relax();
		}
		/* TINFO="Set bus protect - step2 : 0" */
		spm_write(INFRA_TOPAXI_PROTECTEN_INFRA_VDNR_SET,
							MD1_PROT_STEP2_0_MASK);
		deadline = ktime_add_ms(ktime_get(), 100);
		while ((spm_read(INFRA_TOPAXI_PROTECTEN_INFRA_VDNR_STA1) &
					MD1_PROT_STEP2_0_ACK_MASK) !=
					MD1_PROT_STEP2_0_ACK_MASK) {
			if (ktime_after(ktime_get(), deadline)) {
				pr_err("md1: MTCMOS timeout at %d\n", __LINE__);
				return -ETIMEDOUT;
			}
			cpu_relax();
		}
		/* TINFO="Set bus protect - step2 : 1" */
		spm_write(INFRA_TOPAXI_PROTECTEN_SUB_INFRA_VDNR_SET,
							MD1_PROT_STEP2_1_MASK);
		deadline = ktime_add_ms(ktime_get(), 100);
		while ((spm_read(INFRA_TOPAXI_PROTECTEN_SUB_INFRA_VDNR_STA1) &
					MD1_PROT_STEP2_1_ACK_MASK) !=
					MD1_PROT_STEP2_1_ACK_MASK) {
			if (ktime_after(ktime_get(), deadline)) {
				pr_err("md1: MTCMOS timeout at %d\n", __LINE__);
				return -ETIMEDOUT;
			}
			cpu_relax();
		}
		/* TINFO="Set PWR_ON = 0" */
		spm_write(MD1_PWR_CON, spm_read(MD1_PWR_CON) & ~PWR_ON);
		/* TINFO="Wait until MD1_PWR_STA_MASK = 0" */
		deadline = ktime_add_ms(ktime_get(), 100);
		while (spm_read(PWR_STATUS) & MD1_PWR_STA_MASK) {
			if (ktime_after(ktime_get(), deadline)) {
				pr_err("md1: MTCMOS timeout at %d\n", __LINE__);
				return -ETIMEDOUT;
			}
			cpu_relax();
			/* No logic between pwr_on and pwr_ack. */
		}
		/* TINFO="MD_EXT_BUCK_ISO_CON[0]=1"*/
		spm_write(MD_EXT_BUCK_ISO_CON, spm_read(MD_EXT_BUCK_ISO_CON)
								| (0x1 << 0));
		/* TINFO="MD_EXT_BUCK_ISO_CON[1]=1"*/
		spm_write(MD_EXT_BUCK_ISO_CON, spm_read(MD_EXT_BUCK_ISO_CON)
								| (0x1 << 1));
		/* TINFO="Set PWR_RST_B = 0" */
		spm_write(MD1_PWR_CON, spm_read(MD1_PWR_CON) & ~PWR_RST_B);
		/* TINFO="Finish to turn off MD1" */
	} else {    /* STA_POWER_ON */
		/* TINFO="Start to turn on MD1" */
		/* TINFO="MD_EXT_BUCK_ISO_CON[0]=0"*/
		spm_write(MD_EXT_BUCK_ISO_CON, spm_read(MD_EXT_BUCK_ISO_CON)
								& ~(0x1 << 0));
		/* TINFO="MD_EXT_BUCK_ISO_CON[1]=0"*/
		spm_write(MD_EXT_BUCK_ISO_CON, spm_read(MD_EXT_BUCK_ISO_CON)
								& ~(0x1 << 1));
		/* TINFO="Set PWR_RST_B = 1" */
		spm_write(MD1_PWR_CON, spm_read(MD1_PWR_CON) | PWR_RST_B);

		/* TINFO="Set PWR_ON = 1" */
		spm_write(MD1_PWR_CON, spm_read(MD1_PWR_CON) | PWR_ON);
		/* TINFO="Wait until MD1_PWR_STA_MASK = 1" */
		deadline = ktime_add_ms(ktime_get(), 100);
		while ((spm_read(PWR_STATUS) & MD1_PWR_STA_MASK) !=
							MD1_PWR_STA_MASK) {
			if (ktime_after(ktime_get(), deadline)) {
				pr_err("md1: MTCMOS timeout at %d\n", __LINE__);
				return -ETIMEDOUT;
			}
			cpu_relax();
				/* No logic between pwr_on and pwr_ack. */
		}
		/* TINFO="Release bus protect - step2 : 0" */
		spm_write(INFRA_TOPAXI_PROTECTEN_INFRA_VDNR_CLR,
							MD1_PROT_STEP2_0_MASK);
		/* prot ack check after release protect is ignored */
		/* TINFO="Release bus protect - step2 : 1" */
		spm_write(INFRA_TOPAXI_PROTECTEN_SUB_INFRA_VDNR_CLR,
							MD1_PROT_STEP2_1_MASK);
		/* prot ack check after release protect is ignored */
		/* TINFO="Release bus protect - step1 : 0" */
		spm_write(INFRA_TOPAXI_PROTECTEN_CLR, MD1_PROT_STEP1_0_MASK);
		/* prot ack check after release protect is ignored */
		/* TINFO="Finish to turn on MD1" */
	}
	return 0;
}

