/* SPDX-License-Identifier: GPL-2.0 */
#ifndef OSSI_MT6893_PLAN_H
#define OSSI_MT6893_PLAN_H

#include "mt6893-cpu.h"

#define DVFS_LEN		0x1400
#define DVFS_CCI		0xfa0
#define DVFS_TURBO_DIS		0x2b8
#define DVFS_CMD_TABLE		0
#define DVFS_CMD_INIT		1
/* Stock IKCONFIG enables MTK_CPU_MSSV. It adds four IDs before this one. */
#define DVFS_CMD_VOLT		10
#define DVFS_NCMD		6

struct mt6893_pvt {
	unsigned short mhz;
	unsigned char vproc, post, div;
};

#include "mt6893-bin1.h"

struct mt6893_plan {
	u32 data[DVFS_LEN / 4];
	u32 cmd[DVFS_NCMD][4];
};

/* Boot below the measured PLL rates, with a fixed window on each cluster.
 * Neither of the 4.19/6.6 variants agrees on cluster L index 15. Never
 * request it. Keep incoming limits separate from the historical boot state.
 */
static const u32 first_opp[] = { 2, 14, 15 };
/* Only the two LL points measured in the A38 round trip. */
static const u32 last_opp[] = { 3, 14, 15 };
static const u32 first_cpu[] = { 0, 4, 7, 8 };

static inline unsigned int cpu_to_domain(unsigned int cpu)
{
	return cpu < 4 ? 0 : cpu < 7 ? 1 : 2;
}

static inline unsigned int rail_index(unsigned int domain)
{
	return domain == 0 || domain == 3 ? 1 : 0;
}

/* Input is VPROC1, VPROC2, VSRAM1, VSRAM2. MBOX uses 10 uV units.
 * These checks are specific to the boot measurements, never infer rails
 * from an OPP or fill missing measurements with boot defaults.
 */
static inline int make_plan(struct mt6893_plan *p, int bin, const u32 uv[4])
{
	unsigned int c, i;

	if (bin != 1 || uv[0] != 650000 || uv[1] != 1000000 ||
	    uv[2] != 750000 || uv[3] != 1000000)
		return -EINVAL;
	memset(p, 0, sizeof(*p));
	p->data[0] = p->data[2] = p->data[DVFS_DATA / 4] = DVFS_GUARD0;
	p->data[1] = p->data[3] = DVFS_GUARD1;
	p->data[DVFS_SCHED_DIS / 4] = 1;
	p->data[DVFS_TURBO_DIS / 4] = 1;

	p->cmd[0][0] = DVFS_CMD_TABLE;
	for (c = 0; c < 4; c++) {
		u32 *block = p->data + (DVFS_TBL + c * DVFS_TBL_STRIDE) / 4;
		unsigned int rail = rail_index(c);

		for (i = 0; i < DVFS_NR_OPPS; i++) {
			const struct mt6893_pvt *opp = &bin1_pvt[c][i];

			block[i] = (opp->vproc << 16) | opp->mhz;
			block[i + DVFS_NR_OPPS] = (opp->div << 16) | opp->post;
		}
		block[2 * DVFS_NR_OPPS] = 0xffffffff;
		p->cmd[c + 1][0] = DVFS_CMD_VOLT;
		p->cmd[c + 1][1] = c;
		p->cmd[c + 1][2] = uv[rail] / 10;
		p->cmd[c + 1][3] = uv[rail + 2] / 10;
		if (c < 3) {
			i = first_opp[c];
			if (bin1_pvt[c][i].vproc * 6250U > uv[rail])
				return -EINVAL;
			p->data[DVFS_PPM / 4 + c] = (i << 16) | i;
			p->data[DVFS_WFI / 4 + c] = i;
		}
	}
	memcpy(p->data + DVFS_CCI / 4, bin1_cci, sizeof(bin1_cci));
	p->cmd[5][0] = DVFS_CMD_INIT;
	p->cmd[5][1] = bin;
	return 0;
}

#endif
