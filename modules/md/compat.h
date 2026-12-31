/* SPDX-License-Identifier: GPL-2.0-only */
#include <linux/module.h>
#include <linux/timekeeping.h>
#include <linux/sched/clock.h>
#include <linux/seq_file.h>
#include <linux/gpio/consumer.h>
#include <linux/rtc.h>
#include <linux/of.h>
#include <linux/compat.h>
static inline void ccci_get_time(struct __kernel_old_timeval *v)
{
	struct timespec64 ts;
	ktime_get_real_ts64(&ts);
	v->tv_sec = ts.tv_sec;
	v->tv_usec = ts.tv_nsec / NSEC_PER_USEC;
}
#include <linux/vmalloc.h>
bool md_reserved(const char *compatible, phys_addr_t addr, size_t size);
