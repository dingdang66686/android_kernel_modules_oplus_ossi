/* SPDX-License-Identifier: GPL-2.0 */
#ifndef OSSI_MT6893_HVFS_H
#define OSSI_MT6893_HVFS_H

#include "mt6893-plan.h"

/* The firmware shares channel 1 between synchronous setup and log events.
 * Do not count a log event as a command response.
 */
static inline bool hvfs_log_event(const u32 reply[4])
{
	unsigned int i;

	for (i = 0; i < 2; i++) {
		if (reply[i] < DVFS_LOG || reply[i] >= DVFS_LOG + DVFS_RECORDS * DVFS_LOG_STRIDE ||
		    (reply[i] - DVFS_LOG) % DVFS_LOG_STRIDE)
			return false;
	}
	return true;
}

enum hvfs_phase {
	HVFS_OFF,
	HVFS_TABLE,
	HVFS_RAILS,
	HVFS_INIT,
	HVFS_HOLD,
	HVFS_STEP,
	HVFS_POLICY,
};

/* All writes are gated by hardware preflight in the platform adapter.
 * Record stage and completed commands even on timeout. Never auto-retry a
 * possibly consumed CPUHVFS command. This persists until the next boot.
 */
struct hvfs_control {
	void __iomem *sram;
	int (*health)(struct hvfs_control *ctrl, bool boot);
	int (*send)(struct hvfs_control *ctrl, const u32 req[4]);
	int (*wait_opp)(struct hvfs_control *ctrl, u32 cluster, u32 index);
	bool touched;
	unsigned long long last_event;
	enum hvfs_phase phase;
	unsigned int completed;
	int fault;
};

static inline bool hvfs_reserved(u32 offset)
{
	/* Outside both init_cpuhvfs_debug_repo and cpuhvfs_pvt_tbl_create. */
	return offset >= DVFS_TBL + 4 * DVFS_TBL_STRIDE && offset < DVFS_DATA;
}

static inline u32 hvfs_read(struct hvfs_control *ctrl, u32 reg)
{
	return readl(ctrl->sram + reg);
}

static inline int hvfs_store(struct hvfs_control *ctrl, u32 reg, u32 value)
{
	writel(value, ctrl->sram + reg);
	return hvfs_read(ctrl, reg) == value ? 0 : -EIO;
}

static inline bool hvfs_intact(struct hvfs_control *ctrl)
{
	return hvfs_read(ctrl, 0) == DVFS_GUARD0 &&
	       hvfs_read(ctrl, 4) == DVFS_GUARD1 &&
	       hvfs_read(ctrl, 8) == DVFS_GUARD0 &&
	       hvfs_read(ctrl, 12) == DVFS_GUARD1 &&
	       hvfs_read(ctrl, DVFS_DATA) == DVFS_GUARD0 &&
	       hvfs_read(ctrl, DVFS_SCHED_DIS) == 1 &&
	       hvfs_read(ctrl, DVFS_TURBO_DIS) == 1;
}

static inline int hvfs_fail(struct hvfs_control *ctrl, int err)
{
	if (err && !ctrl->fault)
		ctrl->fault = err;
	return err;
}

/* CLUSTER is a consumed command, not a persistent enable state. */
static inline bool hvfs_limits(struct hvfs_control *ctrl, u32 base, u32 ll)
{
	unsigned int c;

	if (!hvfs_intact(ctrl))
		return false;
	for (c = 0; c < 3; c++) {
		u32 idx = first_opp[c];
		if (hvfs_read(ctrl, DVFS_PPM + 4*c) != (idx << 16 | (c ? idx : base)) ||
		    hvfs_read(ctrl, DVFS_WFI + 4*c) != (c ? idx : ll) ||
		    hvfs_read(ctrl, DVFS_CLUSTER + 4*c) != 0)
			return false;
	}
	return true;
}

static inline bool hvfs_fixed_boot(struct hvfs_control *ctrl)
{
	return hvfs_limits(ctrl, first_opp[0], first_opp[0]);
}

/* INIT starts the three domains itself. Validate a fresh, stable event in
 * the firmware's timestamped ring. A mailbox notification may batch several
 * events. Never substitute a count of interrupts for cluster_en. */
static inline int hvfs_confirm_log(struct hvfs_control *ctrl, u32 ll, u32 base)
{
	unsigned long long newest = 0;
	u32 words[6], offset = 0, i;

	for (i = 0; i < DVFS_RECORDS; i++) {
		u32 addr = DVFS_LOG + i * DVFS_LOG_STRIDE;
		unsigned long long ts = hvfs_read(ctrl, addr);

		ts |= (unsigned long long)hvfs_read(ctrl, addr + 4) << 32;
		if (ts > newest) {
			newest = ts;
			offset = addr;
		}
	}
	if (newest <= ctrl->last_event)
		return -ENODATA;
	for (i = 0; i < 6; i++)
		words[i] = hvfs_read(ctrl, offset + 4*i);
	for (i = 0; i < 6; i++)
		if (hvfs_read(ctrl, offset + 4*i) != words[i])
			return -EAGAIN;
	if (words[0] != (u32)newest || words[1] != (u32)(newest >> 32))
		return -EAGAIN;
	for (i = 0; i < 3; i++) {
		u32 w = words[2+i], opp = i ? first_opp[i] : ll;

		if ((w & 0xf) != 4 || ((w >> 4) & 15) != first_opp[i] ||
		    ((w >> 8) & 15) != (i ? first_opp[i] : base) ||
		    ((w >> 12) & 15) != opp || ((w >> 21) & 15) != opp ||
		    hvfs_read(ctrl, DVFS_CUR + 4*i) != opp)
			return -EPROTO;
	}
	ctrl->last_event = newest;
	return 0;
}

/* A38 measured INIT applying the initial requests before any cluster ON.
 * CCI picked OPP 6 on this bin. Check this one fixed setup exactly, not
 * as a general rule for a running DVFS policy. */
static inline int hvfs_check_point(struct hvfs_control *ctrl, const u32 khz[6],
				   const u32 uv[4], u32 ll)
{
	unsigned int c, pll;
	u32 rate;

	if (ll != 2 && ll != 3)
		return -EINVAL;
	for (c = 0; c < 3; c++) {
		unsigned int i = c ? first_opp[c] : ll;

		if (hvfs_read(ctrl, DVFS_CUR + 4*c) != i)
			return -EAGAIN;
		if (uv[rail_index(c)] != bin1_pvt[c][i].vproc * 6250U)
			return -ERANGE;
	}
	if (uv[2] != 750000 || uv[3] != 1000000 || uv[1] < bin1_pvt[3][6].vproc * 6250U)
		return -ERANGE;
	for (pll = 0; pll < 6; pll++) {
		c = pll == 0 ? 0 : pll < 4 ? 1 : pll == 4 ? 2 : 3;
		rate = bin1_pvt[c][c == 3 ? 6 : c ? first_opp[c] : ll].mhz * 1000U;
		if (khz[pll] < rate - 1000 || khz[pll] > rate + 1000)
			return -EAGAIN;
	}
	return 0;
}

static inline int hvfs_check_initial(struct hvfs_control *ctrl, const u32 khz[6],
				      const u32 uv[4])
{
	return hvfs_check_point(ctrl, khz, uv, first_opp[0]);
}

/* A transition is accepted only if it falls within the locally qualified
 * range AND the current PPM limits, then the PLL and FW index agree.
 */
static inline int hvfs_request(struct hvfs_control *ctrl, u32 c, u32 idx)
{
	u32 ll;
	int ret;

	if (ctrl->fault)
		return ctrl->fault;
	if ((ctrl->phase != HVFS_POLICY && ctrl->phase != HVFS_STEP) || c > 2 ||
	    idx < first_opp[c] || idx > last_opp[c])
		return -EINVAL;
	if (ctrl->phase == HVFS_STEP && c)
		return -EINVAL;
	ll = hvfs_read(ctrl, DVFS_CUR);
	if (!ctrl->last_event || (ll != 2 && ll != 3) ||
	    !hvfs_limits(ctrl, 3, ll) ||
	    hvfs_read(ctrl, DVFS_CUR + 4) != first_opp[1] ||
	    hvfs_read(ctrl, DVFS_CUR + 8) != first_opp[2])
		return hvfs_fail(ctrl, -EIO);
	/* Fixed domains can only be acknowledged. Never write their WFI. */
	if (c || idx == ll)
		return 0;
	ret = ctrl->health(ctrl, false);
	if (ctrl->phase == HVFS_POLICY && ret == -EBUSY)
		return ret;
	if (!ret)
		ret = hvfs_store(ctrl, DVFS_WFI, idx);
	if (!ret)
		ret = ctrl->wait_opp(ctrl, c, idx);
	if (!ret && !hvfs_limits(ctrl, 3, idx))
		ret = -EIO;
	return hvfs_fail(ctrl, ret);
}

/* This isolated round trip never registers a governor. The two OPPs have
 * the same dividers. Keep the shared L/B rail fixed throughout. */
static inline int hvfs_step(struct hvfs_control *ctrl)
{
	const u32 top = first_opp[0], next = top + 1;
	u32 i;
	int ret;

	if (!hvfs_fixed_boot(ctrl) || ctrl->phase != HVFS_HOLD)
		return hvfs_fail(ctrl, -EIO);
	ret = hvfs_store(ctrl, DVFS_PPM, top << 16 | next);
	if (ret)
		return hvfs_fail(ctrl, ret);
	ctrl->phase = HVFS_STEP;
	for (i = 0; i < 2; i++) {
		u32 target = i ? top : next;

		if (!hvfs_limits(ctrl, next, i ? next : top))
			return hvfs_fail(ctrl, -EIO);
		ret = hvfs_request(ctrl, 0, target);
		if (!ret && !hvfs_limits(ctrl, next, target))
			ret = -EIO;
		if (!ret)
			ret = hvfs_confirm_log(ctrl, target, next);
		if (ret)
			return hvfs_fail(ctrl, ret);
	}
	ret = ctrl->health(ctrl, true);
	if (!ret)
		ret = hvfs_store(ctrl, DVFS_PPM, top << 16 | top);
	if (!ret && !hvfs_fixed_boot(ctrl))
		ret = -EIO;
	return hvfs_fail(ctrl, ret);
}

static inline int hvfs_start(struct hvfs_control *ctrl, const struct mt6893_plan *p,
			     enum hvfs_phase goal)
{
	u32 off, c, i;
	int ret;

	if (ctrl->touched)
		return -EALREADY;
	if (goal < HVFS_TABLE || goal > HVFS_POLICY)
		return -EINVAL;
	ret = ctrl->health(ctrl, true);
	if (ret)
		return ret;

	ctrl->touched = true;
	/* Check the first SRAM write before proceeding, publish no command
	 * until every owned word has survived a separate readback pass.
	 */
	ret = hvfs_store(ctrl, 0, p->data[0]);
	if (ret)
		return hvfs_fail(ctrl, ret);
	for (off = 4; off < DVFS_LEN; off += 4)
		if (!hvfs_reserved(off))
			writel(p->data[off/4], ctrl->sram + off);
	mb();
	for (off = 0; off < DVFS_LEN; off += 4)
		if (!hvfs_reserved(off) && hvfs_read(ctrl, off) != p->data[off/4])
			return hvfs_fail(ctrl, -EIO);

	for (i = 0; i < DVFS_NCMD; i++) {
		if (!hvfs_fixed_boot(ctrl))
			return hvfs_fail(ctrl, -EIO);
		ret = ctrl->health(ctrl, true);
		if (!ret)
			ret = ctrl->send(ctrl, p->cmd[i]);
		if (ret)
			return hvfs_fail(ctrl, ret);
		ctrl->completed++;
		if (i == 0)
			ctrl->phase = HVFS_TABLE;
		if (i == 4)
			ctrl->phase = HVFS_RAILS;
		if (i == 5)
			ctrl->phase = HVFS_INIT;
		if (!hvfs_fixed_boot(ctrl))
			return hvfs_fail(ctrl, -EIO);
		ret = ctrl->health(ctrl, true);
		if (ret)
			return hvfs_fail(ctrl, ret);
		if (ctrl->phase == goal)
			return 0;
	}

	ret = hvfs_confirm_log(ctrl, first_opp[0], first_opp[0]);
	if (ret)
		return hvfs_fail(ctrl, ret);
	for (c = 0; c < 3; c++) {
		i = first_opp[c];
		if (!hvfs_fixed_boot(ctrl))
			return hvfs_fail(ctrl, -EIO);
		ret = ctrl->health(ctrl, true);
		if (!ret)
			ret = ctrl->wait_opp(ctrl, c, i);
		if (!ret && !hvfs_fixed_boot(ctrl))
			ret = -EIO;
		if (!ret)
			ret = ctrl->health(ctrl, true);
		if (ret)
			return hvfs_fail(ctrl, ret);
	}
	ctrl->phase = HVFS_HOLD;
	if (goal == HVFS_HOLD)
		return 0;
	ret = hvfs_step(ctrl);
	if (ret || goal == HVFS_STEP)
		return ret;

	/* Only the LL domain may move, and only downwards from 1725 MHz.
	 * The shared L/B rail remains at its minimum qualified OPP pair.
	 */
	if (first_opp[0] != 2 || last_opp[0] != 3 ||
	    first_opp[1] != last_opp[1] || first_opp[2] != last_opp[2] ||
	    !hvfs_fixed_boot(ctrl))
		return hvfs_fail(ctrl, -ERANGE);
	ret = ctrl->health(ctrl, false);
	if (!ret)
		ret = hvfs_store(ctrl, DVFS_PPM, first_opp[0] << 16 | last_opp[0]);
	if (!ret && !hvfs_limits(ctrl, last_opp[0], first_opp[0]))
		ret = -EIO;
	if (ret)
		return hvfs_fail(ctrl, ret);
	ctrl->phase = HVFS_POLICY;
	return 0;
}

#endif
