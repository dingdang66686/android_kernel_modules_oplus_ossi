// SPDX-License-Identifier: GPL-2.0-only
/* MT6893 JM glue. Power domains, MFG sequencing and governor thresholds from
 * the PEYM00 ACK Panfrost driver. Job slot accounting remains Arm r49p1's.
 */
#include <linux/devfreq_cooling.h>
#include <linux/mfd/syscon.h>
#include <linux/pm_domain.h>
#include <linux/pm_opp.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/reset.h>
#include <mali_kbase.h>
#include <mali_kbase_config.h>
#include <backend/gpu/mali_kbase_pm_internal.h>

#include "mali_kbase_config_platform.h"
#include "panfrost_devfreq.h"
#include "mt6893-devfreq.h"
#include "ossi_mfg.inc"

static const char *const domain_names[] = { "mfg2", "mfg3", "mfg4", "mfg5", "mfg6" };

struct ossi_gpu {
	struct panfrost_devfreq df;
	struct kbasep_pm_metrics last;
	struct device *pd[ARRAY_SIZE(domain_names)];
	struct device_link *links[ARRAY_SIZE(domain_names)];
	struct reset_control *rst;
	bool suspended;
};

static struct ossi_gpu *ossi_gpu(struct device *dev)
{
	struct kbase_device *kbdev = dev_get_drvdata(dev);

	return kbdev->platform_context;
}

static int gpu_target(struct device *dev, unsigned long *hz, u32 flags)
{
	struct panfrost_devfreq *df = &ossi_gpu(dev)->df;
	struct dev_pm_opp *opp = devfreq_recommended_opp(dev, hz, flags);
	int ret;

	if (IS_ERR(opp))
		return PTR_ERR(opp);
	dev_pm_opp_put(opp);
	ret = ossi_target(dev, df, hz);
	if (!ret)
		df->current_frequency = *hz;
	return ret;
}

static int gpu_status(struct device *dev, struct devfreq_dev_status *st)
{
	struct ossi_gpu *g = ossi_gpu(dev);
	struct kbasep_pm_metrics diff;

	kbase_pm_get_dvfs_metrics(dev_get_drvdata(dev), &g->last, &diff);
	st->busy_time = diff.time_busy;
	st->total_time = st->busy_time + diff.time_idle;
	st->current_frequency = g->df.current_frequency;
	return 0;
}

static struct devfreq_dev_profile gpu_profile = {
	.timer = DEVFREQ_TIMER_DELAYED,
	.polling_ms = 50,
	.initial_freq = OSSI_MFG_BOOT,
	.target = gpu_target,
	.get_dev_status = gpu_status,
};

static void platform_term(struct kbase_device *kbdev)
{
	struct ossi_gpu *g = kbdev->platform_context;
	int i;

	reset_control_assert(g->rst);
	for (i = ARRAY_SIZE(g->pd) - 1; i >= 0; i--) {
		if (g->links[i]) {
			if (!i)
				pm_runtime_put_noidle(g->pd[i]);
			device_link_del(g->links[i]);
		}
		if (!IS_ERR_OR_NULL(g->pd[i]))
			dev_pm_domain_detach(g->pd[i], true);
	}
	kbdev->platform_context = NULL;
}

static int platform_init(struct kbase_device *kbdev)
{
	struct device *dev = kbdev->dev;
	struct ossi_gpu *g;
	int ret, i;

	if (!of_machine_is_compatible("oplus,ossi") ||
	    !of_device_is_compatible(dev->of_node, "arm,mali-valhall") ||
	    of_count_phandle_with_args(dev->of_node, "power-domains",
				       "#power-domain-cells") != ARRAY_SIZE(domain_names))
		return -ENODEV;
	g = devm_kzalloc(dev, sizeof(*g), GFP_KERNEL);
	if (!g)
		return -ENOMEM;
	ret = mt6893_gpu_prepare(dev, &g->df);
	if (ret)
		return dev_err_probe(dev, ret, "MT6893 GPU prepare failed\n");
	ret = mt6893_gpu_unlock_spm(dev);
	if (ret)
		return ret;
	kbdev->platform_context = g;
	for (i = 0; i < ARRAY_SIZE(domain_names); i++) {
		g->pd[i] = dev_pm_domain_attach_by_name(dev, domain_names[i]);
		if (IS_ERR_OR_NULL(g->pd[i])) {
			ret = PTR_ERR(g->pd[i]) ?: -ENODEV;
			goto fail;
		}
		g->links[i] = device_link_add(dev, g->pd[i], DL_FLAG_PM_RUNTIME |
					      DL_FLAG_STATELESS | DL_FLAG_RPM_ACTIVE);
		if (!g->links[i]) {
			ret = -ENODEV;
			goto fail;
		}
		/* Keep the MFG2 parent chain powered, as on Panfrost. */
		if (!i)
			pm_runtime_get_noresume(g->pd[i]);
	}
	ret = mt6893_gpu_enable_mfgcg(dev);
	if (ret)
		goto fail;
	g->rst = devm_reset_control_array_get_optional_exclusive(dev);
	if (IS_ERR(g->rst)) {
		ret = PTR_ERR(g->rst);
		g->rst = NULL;
		goto fail;
	}
	ret = reset_control_deassert(g->rst);
	if (ret)
		goto fail;
	ret = ossi_dvfs_prepare(dev, &g->df);
	if (ret)
		goto fail;
	g->df.current_frequency = OSSI_MFG_BOOT;
	return 0;
fail:
	platform_term(kbdev);
	return dev_err_probe(dev, ret, "MT6893 GPU power/OPP setup failed\n");
}

int ossi_runtime_on(struct kbase_device *kbdev)
{
	struct ossi_gpu *g = kbdev->platform_context;
	struct panfrost_devfreq *df = &g->df;
	struct kbasep_pm_metrics diff;
	int ret;

	ret = mt6893_gpu_enable_mfgcg(kbdev->dev);
	if (ret)
		return ret;
	if (df->devfreq && g->suspended) {
		ossi_limit_refresh(df->ossi);
		kbase_pm_get_dvfs_metrics(kbdev, &g->last, &diff);
		devfreq_resume_device(df->devfreq);
		g->suspended = false;
	}
	return 0;
}

void ossi_runtime_off(struct kbase_device *kbdev)
{
	struct ossi_gpu *g = kbdev->platform_context;
	struct panfrost_devfreq *df = &g->df;

	if (df->devfreq && !g->suspended) {
		ossi_limit_suspend(df->ossi);
		devfreq_suspend_device(df->devfreq);
		g->suspended = true;
	}
}

static int platform_late_init(struct kbase_device *kbdev)
{
	struct device *dev = kbdev->dev;
	struct ossi_gpu *g = kbdev->platform_context;
	struct panfrost_devfreq *df = &g->df;
	struct kbasep_pm_metrics diff;
	struct devfreq *freq;
	int ret;

	/* PM metrics are initialized only in kbase_backend_late_init. */
	ret = pm_runtime_resume_and_get(dev);
	if (ret < 0)
		return ret;
	df->gov_data.upthreshold = 45;
	df->gov_data.downdifferential = 5;
	kbase_pm_get_dvfs_metrics(kbdev, &g->last, &diff);
	freq = devfreq_add_device(dev, &gpu_profile, DEVFREQ_GOV_SIMPLE_ONDEMAND,
				  &df->gov_data);
	if (IS_ERR(freq)) {
		ret = PTR_ERR(freq);
		goto put;
	}
	df->devfreq = freq;
	df->cooling = of_devfreq_cooling_register(dev->of_node, freq);
	if (IS_ERR(df->cooling)) {
		dev_warn(dev, "GPU cooling registration failed %ld\n", PTR_ERR(df->cooling));
		df->cooling = NULL;
	}
	queue_delayed_work(system_freezable_wq, &df->ossi->work, HZ);
	dev_info(dev, "MT6893 kbase JM devfreq %s ready\n", dev_name(&freq->dev));
put:
	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);
	return ret;
}

static void platform_late_term(struct kbase_device *kbdev)
{
	struct ossi_gpu *g = kbdev->platform_context;
	struct panfrost_devfreq *df = &g->df;

	pm_runtime_get_noresume(kbdev->dev);
	pm_runtime_barrier(kbdev->dev);
	if (df->cooling)
		devfreq_cooling_unregister(df->cooling);
	ossi_runtime_off(kbdev);
	devfreq_remove_device(df->devfreq);
	df->devfreq = NULL;
	pm_runtime_put_noidle(kbdev->dev);
}

struct kbase_platform_funcs_conf ossi_platform = {
	.platform_init_func = platform_init,
	.platform_term_func = platform_term,
	.platform_late_init_func = platform_late_init,
	.platform_late_term_func = platform_late_term,
};
