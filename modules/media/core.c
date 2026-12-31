// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/platform_device.h>

extern struct platform_driver mtk_vcu_driver;
extern struct platform_driver mtk_vcodec_dec_driver;
extern struct platform_driver mtk_vcodec_enc_driver;

/* The stock kernel links these together. DT supplier links order probes. */
static struct platform_driver * const drivers[] = {
	&mtk_vcu_driver, &mtk_vcodec_dec_driver, &mtk_vcodec_enc_driver,
};

static int __init ossi_video_init(void)
{
	return platform_register_drivers(drivers, ARRAY_SIZE(drivers));
}
module_init(ossi_video_init);
MODULE_IMPORT_NS("DMA_BUF");
MODULE_LICENSE("GPL v2");
