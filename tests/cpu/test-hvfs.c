// SPDX-License-Identifier: GPL-2.0
/* Simulate every setup phase and inject failures at each command. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t u32;
#define __iomem
#define mb() ((void)0)
static u32 image[0x1400 / 4];
static int lost_write, deny, timeout, failed_domain, wrong_limit, fail_init_health, corrupt_after;
static unsigned sends, transitions, writes;
static int suppress_event;

static u32 readl(const volatile void *p)
{
	assert((const volatile u32 *)p >= image && (const volatile u32 *)p < image + 1280);
	return *(const volatile u32 *)p;
}

static void writel(u32 v, volatile void *p)
{
	volatile u32 *word = p;

	assert(word >= image && word < image + 1280);
	assert(word < image + 0x250/4 || word >= image + 0x2a0/4);
	if (sends && word >= image + 0x1224/4 && word < image + 0x1230/4)
		assert(!"unexpected cluster command");
	writes++;
	if (word - image != lost_write)
		*word = v;
}

#include "mt6893-hvfs.h"

static const u32 rails[] = { 650000, 1000000, 750000, 1000000 };
static struct mt6893_plan plan;

static int health(struct hvfs_control *ctrl, bool boot)
{
	assert(ctrl->sram == image);
	if (boot)
		assert(ctrl->phase <= HVFS_STEP);
	if (boot && ctrl->phase == HVFS_INIT && fail_init_health)
		return -ERANGE;
	return deny;
}

static void simulate_event(unsigned n)
{
	u32 *r = image + (DVFS_LOG + n * DVFS_LOG_STRIDE) / 4;

	if (n == (unsigned)suppress_event)
		return;
	r[0] = n + 1;
	for (unsigned c = 0; c < 3; c++) {
		unsigned idx = image[DVFS_WFI/4+c];
		unsigned ppm = image[DVFS_PPM/4+c];

		image[DVFS_CUR/4+c] = idx;
		r[2+c] = 4 | (ppm >> 16) << 4 | (ppm & 15) << 8 | idx << 12 | idx << 21;
	}
	r[5] = 6 << 12;
}

static int send(struct hvfs_control *ctrl, const u32 req[4])
{
	assert(sends == ctrl->completed && sends < 6);
	assert(!memcmp(req, plan.cmd[sends], 16));
	assert(hvfs_intact(ctrl));
	assert(image[0x250/4] == 0x5a5a5a5a && image[0x29c/4] == 0x5a5a5a5a);
	for (unsigned i = 0; i < 3; i++)
		assert(!image[0x1224/4+i]);
	sends++;
	if (sends == (unsigned)wrong_limit)
		image[0x324/4] = 15;
	if (sends == 6)
		simulate_event(0);
	return sends == (unsigned)timeout ? -ETIMEDOUT : 0;
}

static int wait_opp(struct hvfs_control *ctrl, u32 c, u32 idx)
{
	assert(ctrl->completed == 6 && c < 3 && idx < 16);
	assert(!image[0x1224/4+c]);
	assert(image[0x37c/4+c] == idx);
	transitions++;
	if (c == (unsigned)failed_domain)
		return -ETIMEDOUT;
	image[0x354/4+c] = idx;
	if (ctrl->phase == HVFS_STEP) {
		assert(c == 0 && (idx == 2 || idx == 3));
		assert(image[DVFS_PPM/4] == 0x20003);
		simulate_event(transitions - 3);
	}
	if (c == (unsigned)corrupt_after)
		image[DVFS_PPM/4 + (c + 1) % 3] ^= 1;
	return 0;
}

static void reset(struct hvfs_control *ctrl)
{
	*ctrl = (struct hvfs_control){
		.sram = image, .health = health, .send = send, .wait_opp = wait_opp,
	};
	memset(image, 0x5a, sizeof(image));
	sends = transitions = writes = 0;
	failed_domain = lost_write = corrupt_after = suppress_event = -1;
	deny = wrong_limit = timeout = fail_init_health = 0;
}

static void test_init_feedback(void)
{
	struct hvfs_control ctrl;
	u32 khz[6] = { 1724999, 700000, 700000, 700000, 659000, 1181999 };
	u32 uv[4] = { 650000, 931250, 750000, 1000000 };

	reset(&ctrl);
	for (unsigned c = 0; c < 3; c++)
		image[DVFS_CUR/4 + c] = first_opp[c];
	assert(!hvfs_check_initial(&ctrl, khz, uv));
	for (unsigned i = 0; i < 6; i++) {
		khz[i] += 2000;
		assert(hvfs_check_initial(&ctrl, khz, uv) == -EAGAIN);
		khz[i] -= 2000;
	}
	for (unsigned i = 0; i < 4; i++) {
		uv[i] -= 6250;
		assert(hvfs_check_initial(&ctrl, khz, uv) == -ERANGE);
		uv[i] += 6250;
	}
	for (unsigned i = 0; i < 3; i++) {
		image[DVFS_CUR/4 + i] ^= 1;
		assert(hvfs_check_initial(&ctrl, khz, uv) == -EAGAIN);
		image[DVFS_CUR/4 + i] ^= 1;
	}
	image[DVFS_CUR/4] = 3;
	khz[0] = 1625000;
	assert(hvfs_check_point(&ctrl, khz, uv, 3) == -ERANGE);
	uv[1] = 906250;
	assert(!hvfs_check_point(&ctrl, khz, uv, 3));
	assert(hvfs_check_point(&ctrl, khz, uv, 4) == -EINVAL);
	puts("PASS: measured A38 INIT, 6 PLLs, 4 rails and 3 current OPP faults");
}

int main(void)
{
	const unsigned cmd_count[] = { 0, 1, 5, 6, 6, 6, 6 };
	struct hvfs_control ctrl;
	u32 reply[4] = { 0x3d0, 0x3d0 + 24 * 124, 0, 0 };

	assert(!make_plan(&plan, 1, rails));
	test_init_feedback();
	assert(hvfs_log_event(reply));
	reply[1] += 24;
	assert(!hvfs_log_event(reply));
	reply[1] = 0;
	assert(!hvfs_log_event(reply));
	reset(&ctrl);
	assert(hvfs_start(&ctrl, &plan, HVFS_OFF) == -EINVAL && !writes);
	deny = -EBUSY;
	assert(hvfs_start(&ctrl, &plan, HVFS_POLICY) == -EBUSY && !writes);
	for (enum hvfs_phase goal = HVFS_INIT; goal <= HVFS_POLICY; goal++) {
		reset(&ctrl);
		fail_init_health = 1;
		assert(hvfs_start(&ctrl, &plan, goal) == -ERANGE);
		assert(sends == 6 && !transitions && ctrl.fault == -ERANGE);
	}
	for (int i = 0; i < 1280; i++) {
		if (i >= 0x250/4 && i < 0x2a0/4)
			continue;
		reset(&ctrl);
		lost_write = i;
		assert(hvfs_start(&ctrl, &plan, HVFS_POLICY) == -EIO && !sends);
	}
	for (int i = 1; i <= 6; i++) {
		reset(&ctrl);
		timeout = i;
		assert(hvfs_start(&ctrl, &plan, HVFS_POLICY) == -ETIMEDOUT);
		assert(sends == (unsigned)i && !transitions);
		assert(hvfs_start(&ctrl, &plan, HVFS_POLICY) == -EALREADY);
		assert(ctrl.completed == sends-1);
	}
	for (int c = 0; c < 3; c++) {
		reset(&ctrl);
		failed_domain = c;
		assert(hvfs_start(&ctrl, &plan, HVFS_POLICY) == -ETIMEDOUT);
		assert(transitions == (unsigned)c+1 && ctrl.phase == HVFS_INIT);
		reset(&ctrl);
		corrupt_after = c;
		assert(hvfs_start(&ctrl, &plan, HVFS_HOLD) == -EIO);
		assert(transitions == (unsigned)c+1 && ctrl.phase == HVFS_INIT);
	}
	for (int i = 1; i <= 6; ++i) {
		reset(&ctrl);
		wrong_limit = i;
		assert(hvfs_start(&ctrl, &plan, i == 1 ? HVFS_TABLE : HVFS_POLICY) == -EIO);
		assert(!transitions && sends == (unsigned)i && image[0x324/4] == 15);
		assert(ctrl.fault == -EIO);
	}
	for (int i = 0; i < 3; i++) {
		reset(&ctrl);
		suppress_event = i;
		assert(hvfs_start(&ctrl, &plan, HVFS_POLICY) == -ENODATA);
		assert(transitions == (i ? 3U + i : 0U));
	}
	for (int i = 0; i < 3; i++) {
		reset(&ctrl);
		assert(!hvfs_start(&ctrl, &plan, HVFS_INIT));
		u32 *record = image + DVFS_LOG/4 + 2 + i;
		for (unsigned bit = 0; bit < 25; bit++) {
			if (bit >= 16 && bit < 21)
				continue;
			*record ^= 1U << bit;
			assert(hvfs_confirm_log(&ctrl, 2, 2) == -EPROTO);
			*record ^= 1U << bit;
		}
		assert(!hvfs_confirm_log(&ctrl, 2, 2));
		assert(hvfs_confirm_log(&ctrl, 2, 2) == -ENODATA);
	}
	for (enum hvfs_phase goal = HVFS_TABLE; goal <= HVFS_POLICY; goal++) {
		reset(&ctrl);
		assert(!hvfs_start(&ctrl, &plan, goal) && ctrl.phase == goal);
		assert(sends == cmd_count[goal]);
		assert(transitions == (goal < HVFS_HOLD ? 0U : goal >= HVFS_STEP ? 5U : 3U));
		if (goal == HVFS_STEP)
			assert(hvfs_fixed_boot(&ctrl) && ctrl.last_event == 3);
	}
	unsigned int count = writes;
	assert(ctrl.last_event == 3 && hvfs_limits(&ctrl, 3, 2));
	assert(!hvfs_request(&ctrl, 0, 2));
	assert(!hvfs_request(&ctrl, 1, 14));
	assert(!hvfs_request(&ctrl, 2, 15));
	assert(hvfs_request(&ctrl, 0, 1) == -EINVAL);
	assert(hvfs_request(&ctrl, 1, 15) == -EINVAL);
	assert(hvfs_request(&ctrl, 2, 14) == -EINVAL);
	assert(hvfs_request(&ctrl, 3, 1) == -EINVAL);
	for (unsigned i = 4; i < 16; i++)
		assert(hvfs_request(&ctrl, 0, i) == -EINVAL);
	assert(writes == count && transitions == 5);
	assert(!hvfs_request(&ctrl, 0, 3) && hvfs_limits(&ctrl, 3, 3));
	deny = -EBUSY;
	assert(hvfs_request(&ctrl, 0, 2) == -EBUSY && !ctrl.fault);
	assert(hvfs_limits(&ctrl, 3, 3) && writes == count+1);
	deny = 0;
	assert(!hvfs_request(&ctrl, 0, 2) && hvfs_limits(&ctrl, 3, 2));
	deny = -ERANGE;
	assert(hvfs_request(&ctrl, 0, 3) == -ERANGE);
	deny = 0;
	assert(hvfs_request(&ctrl, 0, 3) == -ERANGE && writes == count+2);
	for (unsigned c = 0; c < 3; c++) {
		reset(&ctrl);
		assert(!hvfs_start(&ctrl, &plan, HVFS_POLICY));
		image[DVFS_PPM/4+c] ^= 4;
		count = writes;
		assert(hvfs_request(&ctrl, 0, 3) == -EIO && writes == count);
		assert(ctrl.fault == -EIO);
	}
	reset(&ctrl);
	assert(!hvfs_start(&ctrl, &plan, HVFS_POLICY));
	corrupt_after = 0;
	assert(hvfs_request(&ctrl, 0, 3) == -EIO && ctrl.fault == -EIO);
	reset(&ctrl);
	assert(!hvfs_start(&ctrl, &plan, HVFS_POLICY));
	failed_domain = 0;
	assert(hvfs_request(&ctrl, 0, 3) == -ETIMEDOUT && ctrl.fault == -ETIMEDOUT);
	count = writes;
	assert(hvfs_request(&ctrl, 0, 2) == -ETIMEDOUT && writes == count);
	puts("PASS: SRAM faults, IPI timeouts, bounded LL self-test, two-point policy, no-op and fault paths");
}
