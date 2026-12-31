/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OSSI_KBASE_PLATFORM_H
#define OSSI_KBASE_PLATFORM_H
#define PLATFORM_FUNCS (&ossi_platform)
#define POWER_MANAGEMENT_CALLBACKS (&pm_callbacks)
#define AUTO_SUSPEND_DELAY 100
#define GPU_FREQ_KHZ_MAX 886000
#define CLK_RATE_TRACE_OPS NULL

struct kbase_device;
extern struct kbase_platform_funcs_conf ossi_platform;
extern struct kbase_pm_callback_conf pm_callbacks;
int ossi_runtime_on(struct kbase_device *kbdev);
void ossi_runtime_off(struct kbase_device *kbdev);
#endif
