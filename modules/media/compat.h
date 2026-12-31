/* SPDX-License-Identifier: GPL-2.0 */
#include <media/v4l2-mem2mem.h>
#include "controls.h"
/* The PEYM00 Codec2 HAL and vpud both use the original MTK AV10 code. */
#undef V4L2_PIX_FMT_AV1
#define V4L2_PIX_FMT_AV1 v4l2_fourcc('A', 'V', '1', '0')
#define ossi_time_ns(t) ((u64)(t).tv_sec * NSEC_PER_SEC + (u64)(t).tv_usec * NSEC_PER_USEC)
static inline void ossi_gettime(struct __kernel_old_timeval *t)
{
	struct timespec64 ts;

	ktime_get_ts64(&ts);
	t->tv_sec = ts.tv_sec;
	t->tv_usec = ts.tv_nsec / NSEC_PER_USEC;
}
static inline struct vb2_buffer *ossi_vb(struct vb2_v4l2_buffer *buf)
{
	return buf ? &buf->vb2_buf : NULL;
}
