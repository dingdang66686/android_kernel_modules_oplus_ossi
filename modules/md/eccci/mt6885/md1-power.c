// SPDX-License-Identifier: GPL-2.0-only
/*
 * PEYM00. The original PG_MD1 has no parent clock and is owned solely by
 * mddriver. Keep the MT6885 protection and power sequence in the same module
 * as CCCI. No access to other SPM domains or to SPM request masks.
 */
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/interrupt.h>
#include <linux/mfd/mt6359/registers.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/regulator/mt6315-regulator.h>
#include <linux/spmi.h>
#include <mt-plat/sync_write.h>
#include "md1-power.h"

static void __iomem *spm_base, *infracfg_base;
static DEFINE_MUTEX(md1_lock);
static int md1_fault;

#define spm_read(addr) readl(addr)
#define spm_write(addr, val) mt_reg_sync_writel(val, addr)
#include "md1-pg.h"

/*
 * Port of drivers/regulator/mt6315-misc.c:mt6315_S3_default_vosel()
 * and pmic/mt6359p/v1/pmic.c:record_md_vosel(), vmd1_pmic_setting_on().
 * Only SID 3 belongs to MD. The separate MT6359P VPU selector feeds VRFDIG.
 * These DA values are sampled once before the first domain transition.
 */
static const struct {
	u16 da, sel;
} s3[] = {
	{ MT6315_VBUCK1_DBG0, MT6315_BUCK_TOP_ELR0 }, /* VMODEM */
	{ MT6315_VBUCK3_DBG0, MT6315_BUCK_TOP_ELR4 }, /* VNR */
	{ MT6315_VBUCK4_DBG0, MT6315_BUCK_TOP_ELR6 }, /* VSRAM_MD */
};
static u8 boot_sel[ARRAY_SIZE(s3)];
static unsigned int vrfdig;
extern struct regmap *pwrap_node_to_regmap(struct device_node *);

static int md1_rails(bool restore)
{
	struct spmi_device *buck;
	struct device_node *np;
	struct regmap *pmic;
	unsigned int i, value;
	int ret = -ENODEV;

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6885-pwrap");
	if (!np)
		return -ENODEV;
	pmic = pwrap_node_to_regmap(np);
	of_node_put(np);
	if (IS_ERR_OR_NULL(pmic))
		return pmic ? PTR_ERR(pmic) : -ENODEV;

	np = of_find_node_by_path("/soc/spmi@10027000/mt6315@3");
	if (!np)
		return -ENODEV;
	buck = spmi_find_device_by_of_node(np);
	of_node_put(np);
	if (!buck)
		return -EPROBE_DEFER;
	if (buck->usid != 3)
		goto out;
	for (i = 0; i < ARRAY_SIZE(s3); i++) {
		u8 v;

		if (restore) {
			ret = spmi_ext_register_writel(buck, s3[i].sel, &boot_sel[i], 1);
			if (ret)
				goto out;
		}
		ret = spmi_ext_register_readl(buck, restore ? s3[i].sel : s3[i].da, &v, 1);
		if (ret)
			goto out;
		if (!v || v == 0xff || (restore && v != boot_sel[i])) {
			ret = -EIO;
			goto out;
		}
		if (!restore)
			boot_sel[i] = v;
	}
	if (restore) {
		ret = regmap_update_bits(pmic, MT6359_RG_BUCK_VPU_VOSEL_ADDR,
					 MT6359_RG_BUCK_VPU_VOSEL_MASK, vrfdig);
		if (ret)
			goto out;
	}
	ret = regmap_read(pmic, MT6359_RG_BUCK_VPU_VOSEL_ADDR, &value);
	if (ret)
		goto out;
	value &= MT6359_RG_BUCK_VPU_VOSEL_MASK;
	if (!value || value == MT6359_RG_BUCK_VPU_VOSEL_MASK ||
	    (restore && value != vrfdig)) {
		ret = -EIO;
		goto out;
	}
	if (!restore)
		vrfdig = value;
	pr_info("md1: %s VMODEM/VNR/VSRAM_MD/VRFDIG %02x/%02x/%02x/%02x\n",
		restore ? "restore" : "LK", boot_sel[0], boot_sel[1], boot_sel[2], vrfdig);
out:
	spmi_device_put(buck);
	return ret;
}

int md1_attach(void __iomem *spm, void __iomem *infra)
{
	int ret;

	guard(mutex)(&md1_lock);
	if (!spm || !infra || spm_base)
		return -EINVAL;
	/* Only adopt the powered LK state. Never release a reset here. */
	if (!(readl(spm + 0x16c) & MD1_PWR_STA_MASK) ||
	    (readl(spm + 0x300) & (PWR_ON | PWR_RST_B)) != (PWR_ON | PWR_RST_B) ||
	    (readl(spm + 0x398) & 3))
		return -ENODEV;
	ret = md1_rails(false);
	if (ret)
		return ret;
	spm_base = spm;
	infracfg_base = infra;
	return 0;
}

int md1_restore_rails(void)
{
	guard(mutex)(&md1_lock);
	if (!spm_base)
		return -ENODEV;
	if (!md1_fault)
		md1_fault = md1_rails(true);
	return md1_fault;
}

int md1_gate(bool on)
{
	guard(mutex)(&md1_lock);
	if (!spm_base)
		return -ENODEV;
	if (md1_fault)
		return md1_fault;
	/* As with CHECK_PWR_ST in the original PG provider. */
	if (!!(spm_read(PWR_STATUS) & MD1_PWR_STA_MASK) != on)
		md1_fault = spm_mtcmos_ctrl_md1(on ? STA_POWER_ON : STA_POWER_DOWN);
	pr_info("md1: on=%d power=%x iso=%x req0=%08x rc=%d\n", on,
		spm_read(MD1_PWR_CON), spm_read(MD_EXT_BUCK_ISO_CON),
		readl(spm_base + 0x114), md1_fault);
	return md1_fault;
}

/* mt6885_lpm_trace_event.c. The logger covers two six-bit request sets,
 * while modem_sys1 pre-stop checks only MD1's own six requests. */
bool spm_is_md1_sleep(void)
{
	return spm_base && !(readl(spm_base + 0x114) & 0x3f);
}

/* The modem WDT's Linux IRQ is a virtual IRQ. Query the interrupt
 * controller instead of reimplementing the GIC distributor register walk. */
u32 mt_irq_get_pending(unsigned int irq)
{
	bool pending;
	int ret = irq_get_irqchip_state(irq, IRQCHIP_STATE_PENDING, &pending);

	if (ret) {
		pr_err("md1: IRQ %u pending state unavailable (%d)\n", irq, ret);
		return 0;
	}
	return pending;
}
