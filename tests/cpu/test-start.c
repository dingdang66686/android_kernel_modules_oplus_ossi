// SPDX-License-Identifier: GPL-2.0-only
/* Cold CPUHVFS handover and the first probe error, using stub MMIO. */
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t u32;
#define __iomem
#define mb() ((void)0)
static unsigned reads, flip_at;
static u32 readl(void *p)
{
	return *(u32 *)p ^ (++reads == flip_at);
}

#define writel(v, p) assert(0)
#include "mt6893-hvfs.h"

static struct {
	struct mt6893_plan plan;
	struct hvfs_control ctrl;
} host;

struct platform_device {
	int result;
};

static int hvfs_attach(struct platform_device *dev)
{
	return dev->result;
}

#define dev_err(...) ((void)0)
#include "start.h"

int main(void)
{
	struct platform_device device = { .result = -ETIMEDOUT };
	struct hvfs_control *ctrl = &host.ctrl;
	const u32 reserved[] = { DVFS_GUARD0, DVFS_GUARD1,
				 DVFS_CLUSTER_ON, DVFS_CLUSTER_OFF };
	u32 sram[DVFS_LEN / sizeof(u32)] = {0};

	ctrl->sram = sram;
	assert(check_cold_sram(ctrl) == -ENODATA);
	memset(sram, 0xff, sizeof(sram));
	assert(check_cold_sram(ctrl) == -ENODATA);
	/* Cold data may contain zeros, repeated values and all-ones words. */
	sram[2] = sram[3] = 0;
	assert(check_cold_sram(ctrl) == 0);
	for (size_t i = 0; i < sizeof(reserved) / sizeof(*reserved); ++i) {
		sram[1] = reserved[i];
		assert(check_cold_sram(ctrl) == -EBUSY);
	}
	sram[1] = 1;
	reads = 0;
	flip_at = DVFS_LEN / sizeof(u32) + 1;
	assert(check_cold_sram(ctrl) == -EBUSY);
	assert(hvfs_probe(&device) == -ETIMEDOUT);
	hvfs_fail(ctrl, -ENODEV);
	assert(ctrl->fault == -ETIMEDOUT && !ctrl->touched);
	puts("CPUHVFS cold ownership and first-error tests passed");
	return 0;
}
