/*
 * SPDX-License-Identifier: GPL-2.0
 * Generated from MediaTek MT6893 vendor cpufreq sources:
 *   mtk_cpufreq_main.c and mtk_cpufreq_hybrid.c
 * Copyright (C) 2020 MediaTek Inc.
 */
static inline int _search_available_freq_idx(struct mt_cpu_dvfs *p, unsigned int target_khz,
				      unsigned int relation)
{
	int new_opp_idx = -1;
	int i;
	if (relation == CPUFREQ_RELATION_L) {
		for (i = (signed int)(p->nr_opp_tbl - 1); i >= 0; i--) {
			if (cpu_dvfs_get_freq_by_idx(p, i) >= target_khz) {
				new_opp_idx = i;
				break;
			}
		}
	} else {		/* CPUFREQ_RELATION_H */
		for (i = 0; i < (signed int)p->nr_opp_tbl; i++) {
			if (cpu_dvfs_get_freq_by_idx(p, i) <= target_khz) {
				new_opp_idx = i;
				break;
			}
		}
	}
	return new_opp_idx;
}

static inline int cpuhvfs_set_min_max(int cluster_id, int base, int limit)
{
#ifdef PPM_AP_SIDE
	csram_write((OFFS_PPM_LIMIT_S + (cluster_id * 4)),
		(limit << 16 | base));
#endif
	return 0;
}

static inline int cpuhvfs_get_cur_dvfs_freq_idx(int cluster_id)
{
	int idx = 0;
	idx = csram_read(OFFS_CUR_FREQ_S + (cluster_id * 4));
	return idx;
}

static inline int cpuhvfs_set_dvfs(int cluster_id, unsigned int freq)
{
	struct mt_cpu_dvfs *p;
	unsigned int freq_idx = 0;
	p = id_to_cpu_dvfs(cluster_id);
	/* [3:0] freq_idx */
	freq_idx = _search_available_freq_idx(p, freq, 0);
	csram_write((OFFS_WFI_S + (cluster_id * 4)), freq_idx);
	return 0;
}
