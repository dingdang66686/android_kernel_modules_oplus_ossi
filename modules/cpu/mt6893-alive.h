/* SPDX-License-Identifier: GPL-2.0 */
#ifndef OSSI_MT6893_ALIVE_H
#define OSSI_MT6893_ALIVE_H

/* MT6893 MCUPM channel zero only. The platform ping used in mcupm/v1 is
 * sizeof(struct mcupm_ipi_data_s) == 12 bytes. The response is a separate
 * word at byte 80. Do not touch CH_S_CPU_DVFS, FHCTL or suspend commands.
 */
struct mcupm_platform {
	void __iomem *slot;
	void __iomem *set;
	void __iomem *clr;
	void __iomem *send;
	void __iomem *recv;
};

static int mt6893_mcupm_alive(struct mcupm_platform *io, bool request,
			      u32 *tx, u32 *rx, u32 *reply)
{
	u32 val;

	*reply = 0;
	*tx = readl(io->send);
	*rx = readl(io->recv);
	if (!request)
		return 0;
	if ((*tx | *rx) & 0x1f)
		return -EBUSY;
	writel(0xdead, io->slot);
	writel(0, io->slot + 4);
	writel(0, io->slot + 8);
	mb();
	writel(BIT(0), io->set);
	if (readl_poll_timeout(io->recv, val, val & BIT(0), 50, 200000))
		return -ETIMEDOUT;

	/* Snapshot the response before ACK and clear only our own doorbell. */
	*reply = readl(io->slot + 80);
	writel(BIT(0), io->clr);
	if (readl_poll_timeout(io->recv, val, !(val & BIT(0)), 50, 10000) ||
	    readl_poll_timeout(io->send, val, !(val & BIT(0)), 50, 10000))
		return -ETIMEDOUT;
	return *reply ? 0 : -ENODATA;
}

#endif
