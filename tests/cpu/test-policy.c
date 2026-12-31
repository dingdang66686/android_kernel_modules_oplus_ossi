// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
typedef uint32_t u32;
#define __iomem
#define mb() ((void)0)
#define CPUFREQ_RELATION_L 0
#define readl(addr) (*(const u32 *)(addr))
#define writel(v, addr) (*(u32 *)(addr) = (v))
#include "mt6893-hvfs.h"
static struct { struct hvfs_control ctrl; } host;
static bool close_khz(u32 a, u32 b) { return a+1000 >= b && a <= b+1000; }
#include "mt6893-policy.h"

#ifdef OSSI_UPOWER
static void check_upower(void)
{
	const unsigned long peak_uw[] = {102413, 905920, 1273390};
	unsigned long khz, uw, prev, exact;
	unsigned int cpu, c, i;

	for (cpu = 0; cpu < 8; cpu++) {
		c = cpu_to_domain(cpu);
		khz = prev = 0;
		for (i = slowest[c] + 1; i-- > fastest[c];) {
			assert(!policy_power(cpu, &uw, &khz));
			assert(khz == bin1_pvt[c][i].mhz * 1000UL);
			assert(uw > prev && uw == bin1_dynamic_uw[c][i]);
			prev = uw;
			exact = khz;
			assert(!policy_power(cpu, &uw, &khz));
			assert(khz == exact && uw == prev);
			khz++;
		}
		assert(uw == peak_uw[c]);
		assert(policy_power(cpu, &uw, &khz) == -ERANGE);
	}
	assert(policy_power(8, &uw, &khz) == -EINVAL);
	puts("MT6893 UPower: EM ceilings, exact requests and limits passed on 8 CPUs");
}
#endif

int main(void)
{
	const u32 boot_uv[] = {650000,1000000,750000,1000000};
	struct mt6893_plan plan;
	u32 *ram = plan.data, khz[6], uv[4];
	unsigned int c, i, count = 0;

#ifdef OSSI_UPOWER
	check_upower();
#endif
	assert(!make_plan(&plan, 1, boot_uv));
	limit_shared_rail(&plan);
	for (i = 0; i < sizeof(bin1_cci); ++i) {
		unsigned int idx = ((unsigned char *)(ram + DVFS_CCI / 4))[i];
		unsigned int orig = bin1_cci[i/16][i%16];
		assert(idx == (orig < 4 ? 4 : orig));
		assert(bin1_pvt[3][idx].vproc <= 152);
	}
	assert(bin1_pvt[0][fastest[0]].vproc == 152);
	host.ctrl.sram = ram;
	host.ctrl.last_event = 1;
	host.ctrl.phase = HVFS_POLICY;
	for (c = 0; c < 3; ++c)
		ram[DVFS_CUR/4+c] = first_opp[c];
	ram[DVFS_PPM/4] = (2U<<16)|3;
	assert(!policy_enable());
	assert(policy_write(0,0) == -EINVAL);
	assert(policy_write(1,15) && policy_write(3,0));
	for (c = 0; c < 3; c++) {
		assert(domains[c].nr_opp_tbl == slowest[c]+1);
		for (i = fastest[c]; i <= slowest[c]; ++i) {
			assert(!policy_write(c,i));
			assert(ram[DVFS_WFI/4+c] == i);
		}
	}
	for (u32 ll=fastest[0]; ll<=15; ll++)
	for (u32 l=0; l<=14; l++)
	for (u32 b=0; b<=15; b++)
	for (u32 cci=0; cci<=15; cci++) {
		u32 ids[] = {ll,l,b,cci};
		uv[0] = uv[1] = 0;
		for (c = 0; c < 4; c++) {
			u32 rail = rail_index(c), v = bin1_pvt[c][ids[c]].vproc*6250U;
			if (uv[rail] < v) uv[rail] = v;
			if (c < 3)
				ram[DVFS_CUR/4+c] = ram[DVFS_WFI/4+c] = ids[c];
		}
		for (i=0; i<2; ++i)
			uv[2+i] = uv[i] < 1000000 ? uv[i]+100000 : uv[i];
		khz[0] = bin1_pvt[0][ll].mhz*1000U;
		khz[1] = khz[2] = khz[3] = bin1_pvt[1][l].mhz*1000U;
		khz[4] = bin1_pvt[2][b].mhz*1000U;
		khz[5] = bin1_pvt[3][cci].mhz*1000U;
		assert(!policy_point(khz,uv));
		uv[0] -= 6250;
		assert(policy_point(khz,uv) == -ERANGE);
		uv[0] += 6250;
		uv[1] -= 6250;
		assert(policy_point(khz,uv) == -ERANGE);
		uv[1] += 6250;
		khz[count%6] = 0;
		assert(policy_point(khz,uv) == -EAGAIN);
		++count;
	}
	ram[DVFS_PPM/4+1]++;
	assert(policy_write(0,1) == -EIO);
	printf("MT6893: 46 vendor OPPs, %u CPU/CCI combinations and rail/PLL faults passed\n",count);
}
