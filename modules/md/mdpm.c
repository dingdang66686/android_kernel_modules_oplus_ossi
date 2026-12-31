// SPDX-License-Identifier: GPL-2.0-only
/* MT6893 MDPM v2. Reuse PEYM00's DBM handshake and power model without
 * importing a second CPU/GPU power allocator or a periodic wakeup.
 */
#include <linux/module.h>
#include <linux/mutex.h>
#include <mtk_ccci_common.h>
#include "ccci_fsm.h"
#include "mtk_mdpm_platform.inc"

int mt_mdpm_debug;
static DEFINE_MUTEX(mdpm_lock);
static bool powered, programmed;

static u32 __iomem *mdpm_dbm(void)
{
	int size = 0;
	u32 __iomem *p = get_smem_start_addr(MD_SYS1, SMEM_USER_RAW_DBM, &size);

	static_assert(DBM_RESERVE_OFFSET == 86);
	static_assert(SHARE_MEM_SIZE == 40);
	static_assert((DBM_RESERVE_OFFSET + SHARE_MEM_SIZE) * sizeof(u32) <= 512);
	if (!p || size != 512)
		return NULL;
	return p + DBM_RESERVE_OFFSET;
}

/* Overrides md_sys1_platform.c's weak hook. Only mark the power state. */
void kicker_pbm_by_md(enum pbm_kicker kicker, bool status)
{
	if (kicker != KR_MD1)
		return;
	mutex_lock(&mdpm_lock);
	powered = status;
	programmed = false;
	mutex_unlock(&mdpm_lock);
}

/* Called before CCIF H2D_SRAM, never on an already running modem. */
void init_md_section_level(enum pbm_kicker kicker)
{
	u32 table[SHARE_MEM_SIZE] = {};
	u32 __iomem *dbm;
	int i;

	if (kicker != KR_MD1)
		return;
	mutex_lock(&mdpm_lock);
	programmed = false;
	dbm = mdpm_dbm();
	if (!powered || !dbm) {
		pr_warn("MDPM unavailable at handshake\n");
		goto out;
	}
	memset(cnted_share_mem, 0, sizeof(cnted_share_mem));
	rfhw_sel = 0;
	for (i = 0; i < TX_DBM_NUM; i++)
		mdpm_tx_pwr[i].rfhw = &rfhw0[i];
	init_md1_section_level(table);
	init_version_check(table);
	/* Only 20 AP section words, including the version, as on 4.19. */
	for (i = SECTION_LEVEL_START; i <= SECTION_LEVEL_END; i++)
		writel_relaxed(table[i], dbm + i);
	wmb();
	programmed = readl(dbm + M_VERSION_CHECK) == AP_MD_MDPM_VERSION;
	if (!programmed)
		pr_warn("MDPM version readback failed\n");
out:
	mutex_unlock(&mdpm_lock);
}

static int mdpm_show(char *buf, const struct kernel_param *kp)
{
	struct md_power_status sta = {};
	u32 sample[SHARE_MEM_SIZE];
	u32 __iomem *dbm;
	u32 version, rf, rf_state;
	int i, scenario, base, tx, n;

	mutex_lock(&mdpm_lock);
	if (!powered || !programmed || ccci_fsm_get_md_state(MD_SYS1) != READY ||
	    !(dbm = mdpm_dbm())) {
		n = sysfs_emit(buf, "powered=%d programmed=%d ready=0\n", powered, programmed);
		goto out;
	}
	for (i = 0; i < SHARE_MEM_SIZE; i++)
		sample[i] = readl_relaxed(dbm + i);
	version = sample[M_VERSION_CHECK];
	rf = sample[M_RF_HW];
	rf_state = (rf >> RF_HW_VALID_SHIFT) & RF_HW_VALID_MASK;
	/* 4.19 get_rfhw() retains the last table (initially rfhw0) while
	 * the selection is pending. Distinguish it from a validated ID.
	 */
	if ((version & VERSION_CHECK_VERSION_MASK) != AP_MD_MDPM_VERSION ||
	    ((version >> VERSION_CHECK_VALID_SHIFT) & VERSION_CHECK_VALID_MASK) != VERSION_VALID ||
	    (rf_state != RF_HW_VALID && rf_state != RF_HW_INIT) ||
	    (rf & RF_HW_VERSION_MASK) >= RF_HW_NUM) {
		n = sysfs_emit(buf, "programmed=1 ready=0 version=%x rf=%x\n",
			       version & 0x3ffff, rf & 0xf);
		goto out;
	}

	/* Same MAX_POWER policy as hpf_get_power_md1(). TX is based on
	 * changed power-bin counters since the previous read, not energy.
	 */
	scenario = get_md1_scenario_by_shm(sample);
	base = get_md1_scenario_power(scenario, MAX_POWER, &sta);
	tx = get_md1_tx_power(scenario, sample, MAX_POWER, &sta);
	n = sysfs_emit(buf, "programmed=1 ready=%d rf=%u source=%s scenario=%s base_mw=%d tx_mw=%d max_mw=%d\n",
		       rf_state == RF_HW_VALID, rfhw_sel,
		       rf_state == RF_HW_VALID ? "firmware" : "fallback",
		       sta.scenario_name, base, tx, base + tx);
out:
	mutex_unlock(&mdpm_lock);
	return n;
}

static const struct kernel_param_ops mdpm_ops = { .get = mdpm_show };
module_param_cb(mdpm, &mdpm_ops, NULL, 0400);
