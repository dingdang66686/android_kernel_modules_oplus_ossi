/* SPDX-License-Identifier: GPL-2.0 */
#ifndef OSSI_MT6893_CPU_H
#define OSSI_MT6893_CPU_H

/* The hybrid driver uses MCUCFG[10:9] = 1 for the cluster's own ARMPLL.
 * Reject other parents and reserved encodings instead of reporting a fake rate.
 * Divisor fields match mtk_cpufreq_platform.c for plat_k6893.
 */
static inline unsigned int mt6893_pll_khz(unsigned int con1, unsigned int div)
{
	unsigned int pcw = con1 & 0x3fffff;
	unsigned int post = (con1 >> 24) & 7;
	unsigned int sel = (div >> 17) & 31;
	unsigned int den = (sel >> 3) + 3;
	unsigned int frac = sel & 7;
	unsigned long long num;
	unsigned int divisor;

	if (((div >> 9) & 3) != 1 || !pcw || post > 4 || sel < 8 || frac >= den)
		return 0;
	num = 26000ULL * pcw * (den - frac);
	divisor = den << (14 + post);
	return (num + divisor / 2) / divisor;
}

static inline int mt6893_level(unsigned int segment, unsigned int fabinfo)
{
	switch (segment & 0xff) {
	case 0x10:
		return 0;
	case 0x40:
		return 1;
	default:
		return (fabinfo >> 13) & 1;
	}
}

static inline int mt6893_checked_level(unsigned int stock, unsigned int dt,
				       unsigned int fabinfo)
{
	int bin = mt6893_level(dt, fabinfo);

	return mt6893_level(stock, fabinfo) == bin ? bin : -EINVAL;
}

/* MT6893 CPUHVFS ABI, cpufreq_v1 and cpufreq_v2. */
#define DVFS_GUARD0		0x55aa55aa
#define DVFS_GUARD1		0xaa55aa55
#define DVFS_TBL		0x010
#define DVFS_TBL_STRIDE		(36 * 4)
#define DVFS_NR_OPPS		16
#define DVFS_DATA		0x2a0
#define DVFS_SCHED_DIS		0x2bc
#define DVFS_PPM		0x320
#define DVFS_VPROC		0x32c
#define DVFS_CUR		0x354
#define DVFS_WFI		0x37c
#define DVFS_LOG		0x3d0
#define DVFS_RECORDS		125
#define DVFS_LOG_STRIDE		24
#define DVFS_CLUSTER		0x1224
#define DVFS_CLUSTER_ON		0x43434f4e
#define DVFS_CLUSTER_OFF	0x43434f46

#endif
