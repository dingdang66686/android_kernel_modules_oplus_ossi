/* SPDX-License-Identifier: GPL-2.0 */
#ifndef OSSI_MT6893_CHANNEL1_H
#define OSSI_MT6893_CHANNEL1_H

#include "mt6893-alive.h"
#include "mt6893-hvfs.h"

static inline bool mt6893_read_ch1(struct mcupm_platform *io, void __iomem *slot, u32 reply[4])
{
	unsigned int i;

	for (i = 0; i < 4; i++)
		reply[i] = readl(slot + 80 + i * 4);
	writel(BIT(1), io->clr);
	return !(readl(io->recv) & BIT(1));
}

/* A freshly queued second event is permissible. Bound consecutive
 * uncleared interrupts on this dedicated level-triggered line. */
static inline bool mt6893_irq_stuck(bool cleared, u32 *pending)
{
	if (cleared) {
		*pending = 0;
		return false;
	}
	return ++*pending >= 8;
}

/* In the controller only a pointer into the checked, static startup plan
 * reaches this helper. Keep the command allowlist small and explicit.
 */
static inline int mt6893_transfer_ch1(struct mcupm_platform *io, void __iomem *slot,
				      const u32 req[4], u32 reply[4], bool *init_posted)
{
	u32 val, i;

	*init_posted = false;
	if (req[0] != DVFS_CMD_TABLE && req[0] != DVFS_CMD_VOLT && req[0] != DVFS_CMD_INIT)
		return -EPERM;
	if ((readl(io->send) | readl(io->recv)) & 0x1f)
		return -EBUSY;
	for (i = 0; i < 4; i++)
		writel(req[i], slot + i * 4);
	mb();
	writel(BIT(1), io->set);
	/* The MCU may start generating events even if its ACK is lost.
	 * Do not retry or leave the level-triggered line without a consumer. */
	*init_posted = req[0] == DVFS_CMD_INIT;
	if (readl_poll_timeout(io->recv, val, val & BIT(1), 50, 2000000))
		return -ETIMEDOUT;
	mt6893_read_ch1(io, slot, reply);
	if (readl_poll_timeout(io->recv, val, !(val & BIT(1)), 50, 10000) ||
	    readl_poll_timeout(io->send, val, !(val & BIT(1)), 50, 10000))
		return -ETIMEDOUT;
	if (hvfs_log_event(reply))
		return -EPROTO;
	/* On this board the initial-voltage ACK echoes the command and
	 * first two arguments after a zero word. Require the exact domain
	 * and VPROC of this transaction, including for the shared rail.
	 * VSRAM is outside the four-word reply. Check it separately in
	 * check_health(). INIT must match the bin and the zero argument.
	 */
	if (req[0] == DVFS_CMD_VOLT || req[0] == DVFS_CMD_INIT) {
		if (reply[0] || reply[1] != req[0] ||
		    reply[2] != req[1] || reply[3] != req[2])
			return -ENOMSG;
		return 0;
	}
	if (reply[0] || reply[1] || reply[2] || reply[3])
		return -ENOMSG;
	return 0;
}

#endif
