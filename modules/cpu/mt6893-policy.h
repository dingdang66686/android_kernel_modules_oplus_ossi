// SPDX-License-Identifier: GPL-2.0
/* PEYM00 adapter for the MT6893 hybrid driver. The single MCUPM owner is
 * serialized by policy_lock, including the shared L/B and LL/CCI rails.
 */
#ifndef OSSI_MT6893_POLICY_H
#define OSSI_MT6893_POLICY_H

/* OPP 15 on L differs between the shipping kernel and the ACK DT. */
static const u32 fastest[] = { 1, 0, 0 };
static const u32 slowest[] = { 15, 14, 15 };

#ifdef OSSI_UPOWER
/* EM asks for the lowest supported frequency >= *khz. The firmware
 * table has the reverse order. Expose only CPUFreq's supported subset.
 */
static inline int policy_power(unsigned int cpu, unsigned long *uw,
			       unsigned long *khz)
{
	unsigned int c = cpu_to_domain(cpu);
	unsigned int i;

	if (cpu >= first_cpu[3])
		return -EINVAL;
	for (i = slowest[c] + 1; i-- > fastest[c];) {
		unsigned long freq = bin1_pvt[c][i].mhz * 1000UL;

		if (freq < *khz)
			continue;
		*uw = bin1_dynamic_uw[c][i];
		*khz = freq;
		return 0;
	}
	return -ERANGE;
}
#endif

/* On this board the 1 V vote on VPROC2 is not reached reliably.
 * Bound both vendor CCI maps before INIT. Keep the PVT voltages intact.
 * LL index 1 and CCI index 4 are the highest points at 950 mV. */
static inline void limit_shared_rail(struct mt6893_plan *plan)
{
	unsigned char *map = (unsigned char *)(plan->data + DVFS_CCI / 4);
	unsigned int i;

	for (i = 0; i < sizeof(bin1_cci); i++)
		if (map[i] < 4)
			map[i] = 4;
}

struct mt_cpu_dvfs {
	unsigned int id, nr_opp_tbl;
};

static struct mt_cpu_dvfs domains[] = { {0, 16}, {1, 15}, {2, 16} };

static inline struct mt_cpu_dvfs *id_to_cpu_dvfs(unsigned int id)
{
	return &domains[id];
}

static inline unsigned int cpu_dvfs_get_freq_by_idx(struct mt_cpu_dvfs *p, int i)
{
	return bin1_pvt[p->id][i].mhz * 1000U;
}

#define PPM_AP_SIDE 1
#define OFFS_PPM_LIMIT_S DVFS_PPM
#define OFFS_CUR_FREQ_S DVFS_CUR
#define OFFS_WFI_S DVFS_WFI
#define csram_read(off) hvfs_read(&host.ctrl, (off))
#define csram_write(off, val) writel((val), host.ctrl.sram + (off))
#include "mt6893-vendor.h"
#undef csram_read
#undef csram_write

static inline bool policy_intact(void)
{
	struct hvfs_control *ctrl = &host.ctrl;
	unsigned int c;

	if (!hvfs_intact(ctrl) || !ctrl->last_event || ctrl->phase != HVFS_POLICY)
		return false;
	for (c = 0; c < 3; c++)
		if (hvfs_read(ctrl, DVFS_PPM + 4*c) != (fastest[c] << 16 | slowest[c]) ||
		    hvfs_read(ctrl, DVFS_CLUSTER + 4*c) ||
		    hvfs_read(ctrl, DVFS_WFI + 4*c) < fastest[c] ||
		    hvfs_read(ctrl, DVFS_WFI + 4*c) > slowest[c])
			return false;
	return true;
}

static inline int policy_enable(void)
{
	struct hvfs_control *ctrl = &host.ctrl;
	unsigned int c;

	if (!hvfs_limits(ctrl, 3, first_opp[0]) || ctrl->phase != HVFS_POLICY ||
	    ctrl->fault || !ctrl->last_event)
		return -EIO;
	for (c = 0; c < 3; c++) {
		if ((u32)cpuhvfs_get_cur_dvfs_freq_idx(c) != first_opp[c])
			return -EIO;
		cpuhvfs_set_min_max(c, slowest[c], fastest[c]);
		if (hvfs_read(ctrl, DVFS_PPM + 4*c) != (fastest[c] << 16 | slowest[c]))
			return -EIO;
	}
	return policy_intact() ? 0 : -EIO;
}

/* Firmware selects CCI independently. Check its actual frequency and
 * supply, and the maximum voltage vote on each shared rail. */
static inline int policy_point(const u32 khz[6], const u32 uv[4])
{
	unsigned int c, i, j;
	u32 need[2] = {};

	for (c = 0; c < 4; c++) {
		unsigned int rail = rail_index(c);
		u32 rate, vote;

		if (c == 3) {
			for (i = 0; i < DVFS_NR_OPPS; i++)
				if (close_khz(khz[5], bin1_pvt[3][i].mhz * 1000U))
					break;
			if (i == DVFS_NR_OPPS)
				return -EAGAIN;
		} else {
			i = cpuhvfs_get_cur_dvfs_freq_idx(c);
			if (i < fastest[c] || i > slowest[c] || i != hvfs_read(&host.ctrl, DVFS_WFI + 4*c))
				return -EAGAIN;
			rate = bin1_pvt[c][i].mhz * 1000U;
			for (j = 0; j < 5; j++)
				if ((j == 0 ? 0U : j == 4 ? 2U : 1U) == c && !close_khz(khz[j], rate))
					return -EAGAIN;
		}
		vote = bin1_pvt[c][i].vproc * 6250U;
		if (vote > need[rail])
			need[rail] = vote;
	}
	for (i = 0; i < 2; i++)
		if (uv[i] < need[i] || uv[i] > (i ? 1000000U : 1050000U) ||
		    uv[i+2] < uv[i] || uv[i+2] > uv[i] + 250000U ||
		    uv[i+2] < 750000U || uv[i+2] > 1120000U)
			return -ERANGE;
	return 0;
}

static inline int policy_write(unsigned int c, unsigned int i)
{
	if (c >= 3 || i < fastest[c] || i > slowest[c])
		return -EINVAL;
	if (host.ctrl.fault || !policy_intact())
		return -EIO;
	cpuhvfs_set_dvfs(c, cpu_dvfs_get_freq_by_idx(&domains[c], i));
	return hvfs_read(&host.ctrl, DVFS_WFI + 4*c) == i ? 0 : -EIO;
}
#endif
