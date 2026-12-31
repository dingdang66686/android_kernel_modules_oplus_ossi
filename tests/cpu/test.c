// SPDX-License-Identifier: GPL-2.0
/* Host tests for exact PLL decoder and MCUPM platform query sequence. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "mt6893-cpu.h"

typedef uint32_t u32;
#define __iomem
#define BIT(n) (1U << (n))
static u32 buf[40], tx, rx, set, clr, writes, step;
static bool no_ack, stuck, no_reply;

static u32 readl(const volatile void *reg)
{
	assert(reg == &tx || reg == &rx || reg == &buf[20]);
	return *(const volatile u32 *)reg;
}

static void writel(u32 val, volatile void *reg)
{
	writes++;
	if (reg == &set) {
		assert(step == 4 && val == BIT(0));
		step++;
		tx = no_ack ? 1 : 0;
		if (!no_ack) {
			buf[20] = no_reply ? 0 : 1;
			rx = BIT(0) | BIT(3);
		}
	} else if (reg == &clr) {
		assert(step == 5 && val == BIT(0));
		step++;
		if (!stuck)
			rx &= ~val;
	} else {
		assert(step < 3 && reg == &buf[step]);
		assert(val == (step == 0 ? 0xdead : 0));
		buf[step++] = val;
	}
}

#define mb() do { assert(step == 3); step++; } while (0)
#define readl_poll_timeout(reg, val, cond, delay, limit) ({ \
	unsigned tries = (limit) / (delay); \
	do { val = readl(reg); } while (!(cond) && --tries); \
	(cond) ? 0 : -ETIMEDOUT; \
})

#include "mt6893-alive.h"

static void exercise(bool ping, unsigned send, unsigned recv, bool timeout,
		     bool bad_reply, bool stuck_ack, int expected, int expected_writes)
{
	struct mcupm_platform io = {
		.slot = buf, .set = &set, .clr = &clr, .send = &tx, .recv = &rx
	};
	u32 tx0, rx0, reply;

	memset(buf, 0, sizeof(buf));
	buf[20] = 7; /* stale content without a new RX edge must not count */
	tx = send;
	rx = recv;
	no_reply = bad_reply;
	no_ack = timeout;
	stuck = stuck_ack;
	writes = step = 0;
	assert(mt6893_mcupm_alive(&io, ping, &tx0, &rx0, &reply) == expected);
	assert(tx0 == send && rx0 == recv);
	assert(writes == (unsigned)expected_writes);
	if (expected_writes == 5)
		assert((rx & BIT(3)) && step == 6);
	if (!ping || expected_writes < 5)
		assert(!reply);
	if (!expected && ping)
		assert(reply == 1 && !tx && rx == BIT(3));
}

#include "mt6893-plan.h"

static void test_plan(void)
{
	const u32 cmds[6][4] = {
		{ 0, 0, 0, 0 },
		{ 10, 0, 100000, 100000 },
		{ 10, 1, 65000, 75000 },
		{ 10, 2, 65000, 75000 },
		{ 10, 3, 100000, 100000 },
		{ 1, 1, 0, 0 },
	};
	u32 uv[] = { 650000, 1000000, 750000, 1000000 };
	struct mt6893_plan p;

	assert(make_plan(&p, 0, uv) == -EINVAL);
	assert(make_plan(&p, 2, uv) == -EINVAL);
	for (unsigned int i = 0; i < 4; i++) {
		uv[i] += 6250;
		assert(make_plan(&p, 1, uv) == -EINVAL);
		uv[i] -= 6250;
	}
	assert(!make_plan(&p, 1, uv));
	assert(!memcmp(p.cmd, cmds, sizeof(cmds)));
	assert(p.data[0] == 0x55aa55aa && p.data[1] == 0xaa55aa55);
	assert(p.data[0x2a0/4] == 0x55aa55aa);
	assert(p.data[0x10/4] == ((160U << 16) | 2000));
	assert(p.data[0x50/4] == 0x10001);
	assert(p.data[0xfa0/4] == 0x04030201);
	assert(p.data[0x119c/4] == 0x0f0e0c0a);
	assert(p.data[0x11a0/4] == 0);
	assert(p.data[0x2b8/4] == 1 && p.data[0x2bc/4] == 1);
	for (unsigned int c = 0; c < 4; c++)
		assert(p.data[0x90/4 + c*36] == 0xffffffff);
	for (unsigned int c = 0; c < 3; c++) {
		assert(p.data[0x320/4 + c] == (0x10001 * first_opp[c]));
		assert(p.data[0x37c/4 + c] == first_opp[c]);
		assert(p.data[0x1224/4 + c] == 0);
		assert(first_opp[c] <= last_opp[c]);
		for (unsigned int cpu = first_cpu[c]; cpu < first_cpu[c+1]; cpu++)
			assert(cpu_to_domain(cpu) == c);
	}
	puts("PASS: bin, rails, PVT, CCI boundaries, fixed limits and 6 firmware requests");
}

int main(void)
{
	test_plan();
	assert(mt6893_pll_khz(0x0011389d, 0x001002ff) == 1790999);
	assert(mt6893_pll_khz(0x021c13b1, 0x001112ff) == 730000);
	assert(mt6893_pll_khz(0x021c13b1, 0x001012ff) == 730000);
	assert(mt6893_pll_khz(0x821ec4ec, 0x80100aff) == 800000);
	assert(!mt6893_pll_khz(0x0011389d, 0x00100000));
	assert(!mt6893_pll_khz(0x07000000, 0x001002ff));
	for (unsigned sel = 0; sel < 32; sel++) {
		unsigned rate = mt6893_pll_khz(0x00100000, (sel << 17) | 0x200);
		unsigned den = 3 + sel / 8, part = sel % 8;
		if (sel < 8 || part >= den)
			assert(!rate);
		else
			assert(rate == (1664000 * (den - part) + den / 2) / den);
	}
	assert(mt6893_level(0x10, BIT(13)) == 0);
	assert(mt6893_level(0x40, 0) == 1);
	assert(mt6893_level(0x1200, BIT(13)) == 1);
	assert(mt6893_level(0x1200, 0) == 0);
	assert(mt6893_checked_level(0x40, 0x1200, BIT(13)) == 1);
	assert(mt6893_checked_level(0x10, 0x1200, 0) == 0);
	assert(mt6893_checked_level(0x10, 0x40, BIT(13)) == -EINVAL);
	assert(mt6893_checked_level(0x40, 0x1200, 0) == -EINVAL);
	exercise(false, 0, 0, false, false, false, 0, 0);
	exercise(false, 1, 1, false, false, false, 0, 0);
	for (unsigned b = 0; b < 5; b++) {
		exercise(true, BIT(b), 0, false, false, false, -EBUSY, 0);
		exercise(true, 0, BIT(b), false, false, false, -EBUSY, 0);
	}
	exercise(true, 0, 0, true, false, false, -ETIMEDOUT, 4);
	exercise(true, 0, 0, false, true, false, -ENODATA, 5);
	exercise(true, 0, 0, false, false, true, -ETIMEDOUT, 5);
	exercise(true, 0, 0, false, false, false, 0, 5);
	puts("PASS: PLL divider, bin, passive, busy, no ACK, stale, invalid reply, stuck, alive");
}
