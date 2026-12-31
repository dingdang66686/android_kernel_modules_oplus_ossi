// SPDX-License-Identifier: GPL-2.0
/* Exercise the actual channel 1 send/receive helpers, with fake MMIO. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t u32;
#include "mt6893-plan.h"
#define __iomem
#define BIT(i) (1U << (i))
static u32 slot[40], tx, rx, set, clear, step;
static enum { OK, NO_ACK, TX_STUCK, RX_STUCK, LOG, BAD, ZERO, ECHO,
	      ERR_STATUS, ERR_CMD, ERR_DOMAIN, ERR_VPROC } mode;

static u32 readl(const volatile void *p)
{
	if (p == &tx || p == &rx)
		return *(const volatile u32 *)p;
	assert(step >= 6 && step < 10);
	assert(p == &slot[20 + step - 6]);
	step++;
	return *(const volatile u32 *)p;
}

static void writel(u32 val, volatile void *p)
{
	if (p == &set) {
		assert(step == 5 && val == BIT(1));
		step++;
		tx = mode == NO_ACK || mode == TX_STUCK ? BIT(1) : 0;
		rx = mode == NO_ACK ? 0 : BIT(1) | BIT(2);
		if (mode == LOG) {
			slot[20] = 0x3d0;
			slot[21] = 0x3e8;
		}
		if (mode == BAD)
			slot[22] = 1;
		if ((mode == OK && slot[0] != DVFS_CMD_TABLE) || mode >= ECHO) {
			memcpy(slot + 21, slot, 3 * sizeof(*slot));
			if (mode >= ERR_STATUS)
				slot[20 + mode - ERR_STATUS] ^= 1;
		}
	} else if (p == &clear) {
		assert(step == 10 && val == BIT(1));
		step++;
		if (mode != RX_STUCK)
			rx &= ~BIT(1);
	} else {
		assert(step < 4 && p == &slot[step]);
		slot[step++] = val;
	}
}

#define mb() do { assert(step == 4); step++; } while (0)
#define readl_poll_timeout(reg, val, cond, delay, limit) ({ \
	unsigned tries = (limit) / (delay); \
	do { val = readl(reg); } while (!(cond) && --tries); \
	(cond) ? 0 : -ETIMEDOUT; \
})

#include "mt6893-channel1.h"

static struct mcupm_platform io = { .send = &tx, .recv = &rx, .set = &set, .clr = &clear };

static void run(const u32 req[4], u32 send, u32 receive, int hw, int expected, u32 steps)
{
	u32 reply[4] = {};
	bool init_posted = true;

	tx = send;
	rx = receive;
	step = 0;
	mode = hw;
	memset(slot, 0, sizeof(slot));
	assert(mt6893_transfer_ch1(&io, slot, req, reply, &init_posted) == expected);
	assert(init_posted == (steps >= 6 && req[0] == DVFS_CMD_INIT));
	assert(step == steps);
	if (steps)
		assert(!memcmp(req, slot, 16));
	if (steps == 11)
		assert(rx & BIT(2));
}

int main(void)
{
	u32 uv[] = { 650000, 1000000, 750000, 1000000 };
	u32 bad[] = { 6, 1, 65000, 75000 };
	u32 tx0, rx0, reply, pending = 0;
	struct mt6893_plan p;

	assert(!mt6893_mcupm_alive(&io, false, &tx0, &rx0, &reply));
	assert(!make_plan(&p, 1, uv));
	for (unsigned i = 0; i < 7; i++)
		assert(!mt6893_irq_stuck(false, &pending));
	assert(!mt6893_irq_stuck(true, &pending) && !pending);
	for (unsigned i = 0; i < 7; i++)
		assert(!mt6893_irq_stuck(false, &pending));
	assert(mt6893_irq_stuck(false, &pending));
	run(bad, 0, 0, OK, -EPERM, 0);
	for (unsigned i = 0; i < 5; i++) {
		run(p.cmd[0], BIT(i), 0, OK, -EBUSY, 0);
		run(p.cmd[0], 0, BIT(i), OK, -EBUSY, 0);
		run(p.cmd[5], BIT(i), 0, OK, -EBUSY, 0);
		run(p.cmd[5], 0, BIT(i), OK, -EBUSY, 0);
	}
	for (unsigned i = 0; i < 6; i++) {
		run(p.cmd[i], 0, 0, NO_ACK, -ETIMEDOUT, 6);
		run(p.cmd[i], 0, 0, TX_STUCK, -ETIMEDOUT, 11);
		run(p.cmd[i], 0, 0, RX_STUCK, -ETIMEDOUT, 11);
		run(p.cmd[i], 0, 0, LOG, -EPROTO, 11);
		run(p.cmd[i], 0, 0, BAD, -ENOMSG, 11);
		if (p.cmd[i][0] != DVFS_CMD_TABLE) {
			run(p.cmd[i], 0, 0, ZERO, -ENOMSG, 11);
			for (int fault = ERR_STATUS; fault <= ERR_VPROC; fault++)
				run(p.cmd[i], 0, 0, fault, -ENOMSG, 11);
		}
		run(p.cmd[i], 0, 0, OK, 0, 11);
	}
	puts("PASS: channel 1 timeout, busy, log, voltage and INIT echoes, IRQ handoff after INIT only");
}
