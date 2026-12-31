// SPDX-License-Identifier: GPL-2.0-only
#include <linux/bitops.h>
#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/slab.h>
#include <linux/uio.h>
#include <linux/string.h>
#include <sound/core.h>
#include <sound/pcm.h>
#ifdef OSSI_VOICE
#include <sound/control.h>
#include "mt6885-reg.h"
#include "mt6885-interconnection.h"
#include "voice-afe-stock.h"
extern int ossi_voice_amp_set(bool on, bool handsfree);
#endif

#include <linux/pinctrl/consumer.h>
#include <linux/mutex.h>

extern int ossi_speakers_set(bool on);
#ifdef OSSI_DUAL
extern int ossi_haptic_set(bool on);
#define NPORTS 2
#else
#define NPORTS 1
#endif

/* Shared front end, separate I2S clocks and routes for each PCM. */
static const char * const core_ids[] = {
	"aud_infra_clk", "aud_infra_26m_clk", "top_mux_audio",
	"top_mux_audio_int", "top_mux_aud_2", "top_mux_aud_eng2",
};

static const struct {
	const char *mux, *div;
	u32 i2s, left, right, source, width, gates;
} port[] = {
	{ "top_i2s3_m_sel", "top_apll12_div3", 0x40, 0x900, 0x904,
	  BIT(18), GENMASK(1, 0), GENMASK(7, 6) },
	{ "top_i2s1_m_sel", "top_apll12_div1", 0x34, 0x4bc, 0x4c0,
	  BIT(5), GENMASK(29, 28), BIT(4) },
};

static const u32 shared[] = { 0, 4, 0x3f4, 0xdd0, 0x48 };

#ifdef OSSI_FEEDBACK
#define VI_PCM 14
#define VI_DMA 3 /* UL5 = VUL3 on IRQ3, IRQ2 belongs to the MT6359 microphone. */
#endif

struct ossi_afe {
	struct device *dev;
	void __iomem *base;
	int irq;
	raw_spinlock_t lock; /* shared DMA/IRQ registers */
	struct mutex power;
	unsigned int users;
	struct snd_pcm_substream *stream[4];
#ifdef OSSI_FEEDBACK
	struct snd_pcm_ops haptic_ops, vi_ops;
	struct clk_bulk_data rxclk[2];
	unsigned int i2s1_users;
	u32 rx_saved[7];
#endif
#ifdef OSSI_MIC
	struct ossi_mic *mic;
#endif
	struct clk_bulk_data core[ARRAY_SIZE(core_ids)];
	struct clk_bulk_data mclk[2][2];
	struct pinctrl *pins;
	struct pinctrl_state *pin[2];
	u32 saved[ARRAY_SIZE(shared)];
	u32 route[2][3];
#ifdef OSSI_VOICE
	bool media_open, mic_open, mic_hostless;
	bool speech_open, speech_on, speech_mute, handsfree;
	u32 speech_saved[7];
#endif
};

static void afe_update(struct ossi_afe *afe, u32 off, u32 mask, u32 val)
{
	u32 v = readl(afe->base + off);

	v = (v & ~mask) | (val & mask);
	writel(v, afe->base + off);
}

static int afe_amp(unsigned int i, bool on)
{
#ifdef OSSI_DUAL
	if (i)
		return ossi_haptic_set(on);
#endif
	return ossi_speakers_set(on);
}

/* Held under power for both PCM playback and the ASoC capture link. */
static int afe_get(struct ossi_afe *a)
{
	int j, ret;

	if (a->users) {
		a->users++;
		return 0;
	}
	ret = pm_runtime_resume_and_get(a->dev);
	if (ret < 0)
		return ret;
	ret = clk_bulk_prepare_enable(ARRAY_SIZE(a->core), a->core);
	if (ret) {
		pm_runtime_put_sync(a->dev);
		return ret;
	}
	for (j = 0; j < ARRAY_SIZE(shared); j++)
		a->saved[j] = readl(a->base + shared[j]);
	afe_update(a, 0, BIT(2) | BIT(9) | BIT(18), 0);
	afe_update(a, 0x3f4, 0xfff7, 0x375);
	afe_update(a, 0xdd0, BIT(1), BIT(1));
	afe_update(a, 0x10, BIT(0), BIT(0));
	enable_irq(a->irq);
	a->users++;
	return 0;
}

static void afe_put(struct ossi_afe *a)
{
	int j;

	if (--a->users)
		return;
	disable_irq(a->irq);
	afe_update(a, 0x10, BIT(0), 0);
	for (j = ARRAY_SIZE(shared) - 1; j >= 0; j--)
		writel(a->saved[j], a->base + shared[j]);
	clk_bulk_disable_unprepare(ARRAY_SIZE(a->core), a->core);
	pm_runtime_put_sync(a->dev);
}

static int afe_port_on(struct ossi_afe *a, unsigned int i)
{
	struct clk_bulk_data *m = a->mclk[i];
	int ret;

	lockdep_assert_held(&a->power);
	ret = afe_get(a);
	if (ret)
		return ret;
	ret = clk_set_parent(m[0].clk, a->core[4].clk);
	if (ret)
		goto core;
	ret = clk_set_rate(m[1].clk, 12288000);
	if (ret)
		goto core;
	ret = clk_bulk_prepare_enable(2, m);
	if (ret)
		goto core;
	if (clk_get_rate(a->core[4].clk) != 196608000 ||
	    clk_get_rate(m[1].clk) != 12288000) {
		ret = -EINVAL;
		goto clocks;
	}
	if (i) {
		ret = pinctrl_select_state(a->pins, a->pin[1]);
		if (ret)
			goto clocks;
	}
	a->route[i][0] = readl(a->base + port[i].left);
	a->route[i][1] = readl(a->base + port[i].right);
	a->route[i][2] = readl(a->base + port[i].i2s);
	afe_update(a, 4, port[i].gates, 0);
	afe_update(a, 0x48, port[i].width, port[i].width);
#ifdef OSSI_VOICE
	/* MD1 uses the low words of CONN0/1, not DL9 in CONN0_1/1_1. */
	if (!i && a->speech_open) {
		writel(0, a->base + port[i].left);
		writel(0, a->base + port[i].right);
	} else
#endif
	{
		writel(port[i].source, a->base + port[i].left);
		writel(port[i].source << 1, a->base + port[i].right);
	}
	writel(0x1a0b, a->base + port[i].i2s);
	return 0;

clocks:
	clk_bulk_disable_unprepare(2, m);
core:
	afe_put(a);
	return ret;
}

static void afe_port_off(struct ossi_afe *a, unsigned int i)
{
	lockdep_assert_held(&a->power);
	writel(a->route[i][2], a->base + port[i].i2s);
	writel(a->route[i][1], a->base + port[i].right);
	writel(a->route[i][0], a->base + port[i].left);
	afe_update(a, 0x48, port[i].width, a->saved[4]);
	afe_update(a, 4, port[i].gates, a->saved[1]);
	if (i && pinctrl_select_state(a->pins, a->pin[0]))
		dev_warn(a->dev, "I2S1 idle failed\n");
	clk_bulk_disable_unprepare(2, a->mclk[i]);
	afe_put(a);
}

#ifdef OSSI_FEEDBACK
#include "ossi-feedback.h"
#endif

static int afe_open(struct ossi_afe *a, unsigned int i)
{
	guard(mutex)(&a->power);
#ifdef OSSI_VOICE
	if (!i) {
		int ret;

		if (a->speech_open)
			return -EBUSY;
		ret = afe_port_on(a, i);
		if (!ret)
			a->media_open = true;
		return ret;
	}
#endif
#ifdef OSSI_FEEDBACK
	if (i) {
		int ret;

		if (!a->i2s1_users) {
			ret = afe_port_on(a, 1);
			if (ret)
				return ret;
			memset(&vi_tx, 0, sizeof(vi_tx));
			memset(&vi_rx, 0, sizeof(vi_rx));
		}
		if (i == VI_PCM) {
			ret = vi_enable(a);
			if (ret) {
				if (!a->i2s1_users)
					afe_port_off(a, 1);
				return ret;
			}
		}
		a->i2s1_users++;
		return 0;
	}
#endif
	return afe_port_on(a, i);
}

static void afe_close(struct ossi_afe *a, unsigned int i)
{
	guard(mutex)(&a->power);
#ifdef OSSI_VOICE
	if (!i)
		a->media_open = false;
#endif
#ifdef OSSI_FEEDBACK
	if (i) {
		if (i == VI_PCM)
			vi_disable(a);
		if (!--a->i2s1_users) {
			afe_port_off(a, 1);
			vi_publish();
		}
		return;
	}
#endif
	afe_port_off(a, i);
}

#include "ossi-pcm.h"
#ifdef OSSI_VOICE
#include "voice-afe.h"
#endif
#ifdef OSSI_MIC
#include "ossi-mic.h"
#endif

static int ossi_afe_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct ossi_afe *afe;
	struct snd_card *card;
	struct snd_pcm *pcm;
	int ret, i;

	afe = devm_kzalloc(dev, sizeof(*afe), GFP_KERNEL);
	if (!afe)
		return -ENOMEM;
	afe->dev = dev;
	platform_set_drvdata(pdev, afe);

	afe->base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(afe->base))
		return dev_err_probe(dev, PTR_ERR(afe->base), "ioremap resource 0 failed\n");

	afe->irq = platform_get_irq(pdev, 0);
	if (afe->irq < 0)
		return dev_err_probe(dev, afe->irq, "get irq 0 failed\n");

	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(36));
	if (ret)
		return dev_err_probe(dev, ret, "set 36-bit DMA mask failed\n");

	ret = devm_pm_runtime_enable(dev);
	if (ret)
		return dev_err_probe(dev, ret, "enable runtime PM failed\n");

	mutex_init(&afe->power);
	raw_spin_lock_init(&afe->lock);
	for (i = 0; i < ARRAY_SIZE(core_ids); i++)
		afe->core[i].id = core_ids[i];
	ret = devm_clk_bulk_get(dev, ARRAY_SIZE(afe->core), afe->core);
	if (ret)
		return dev_err_probe(dev, ret, "AFE core clocks\n");
	for (i = 0; i < NPORTS; i++) {
		afe->mclk[i][0].id = port[i].mux;
		afe->mclk[i][1].id = port[i].div;
		ret = devm_clk_bulk_get(dev, 2, afe->mclk[i]);
		if (ret)
			return dev_err_probe(dev, ret, "PCM%d clock\n", i);
	}
	if (NPORTS > 1) {
		afe->pins = devm_pinctrl_get(dev);
		if (IS_ERR(afe->pins))
			return dev_err_probe(dev, PTR_ERR(afe->pins), "I2S1 pins\n");
		for (i = 0; i < 2; i++) {
			afe->pin[i] = pinctrl_lookup_state(afe->pins,
					i ? "aud_gpio_i2s1_on" : "aud_gpio_i2s1_off");
			if (IS_ERR(afe->pin[i]))
				return dev_err_probe(dev, PTR_ERR(afe->pin[i]), "I2S1 mux\n");
		}
	}

	ret = snd_devm_card_new(dev, -1, "ossi-afe",
				THIS_MODULE, 0, &card);
	if (ret)
		return dev_err_probe(dev, ret, "create sound card failed\n");

	strscpy(card->driver, "ossi-afe", sizeof(card->driver));
	strscpy(card->shortname, "ossi-afe", sizeof(card->shortname));
	strscpy(card->longname, "OPlus OSSI AFE", sizeof(card->longname));
#ifdef OSSI_VOICE
	ret = speech_register(afe, card);
	if (ret)
		return dev_err_probe(dev, ret, "Hostless Speech\n");
#endif

#ifdef OSSI_FEEDBACK
	afe->rxclk[0].id = "top_i2s2_m_sel";
	afe->rxclk[1].id = "top_apll12_div2";
	ret = devm_clk_bulk_get(dev, 2, afe->rxclk);
	if (ret)
		return dev_err_probe(dev, ret, "I2S2 clock\n");
	ret = snd_pcm_new(card, "ossi-haptic-vi", VI_PCM, 0, 1, &pcm);
	if (ret)
		return ret;
	pcm->private_data = afe;
	afe->vi_ops = ossi_pcm_ops;
	afe->vi_ops.copy = vi_read;
	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_CAPTURE, &afe->vi_ops);
	ret = snd_pcm_set_managed_buffer_all(pcm, SNDRV_DMA_TYPE_DEV, dev, 65536, 65536);
	if (ret)
		return ret;
	afe->haptic_ops = ossi_pcm_ops;
	afe->haptic_ops.copy = haptic_write;
#endif
	for (i = 0; i < NPORTS; i++) {
		const struct snd_pcm_ops *ops = &ossi_pcm_ops;

#ifdef OSSI_FEEDBACK
		if (i)
			ops = &afe->haptic_ops;
#endif
		ret = snd_pcm_new(card, i ? "ossi-haptic" : "ossi-afe-pcm", i, 1, 0, &pcm);
		if (ret)
			return ret;
		pcm->private_data = afe;
		snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, ops);
		ret = snd_pcm_set_managed_buffer_all(pcm, SNDRV_DMA_TYPE_DEV, dev,
						     65536, 65536);
		if (ret)
			return ret;
	}

	ret = devm_request_irq(dev, afe->irq, ossi_pcm_irq, IRQF_NO_AUTOEN,
			       dev_name(dev), afe);
	if (ret)
		return dev_err_probe(dev, ret, "request AFE irq failed\n");

	ret = snd_card_register(card);
	if (ret)
		return dev_err_probe(dev, ret, "register sound card failed\n");

#ifdef OSSI_MIC
	ret = ossi_mic_register(afe);
	if (ret)
		dev_warn(dev, "capture unavailable: %d\n", ret);
#endif
	dev_info(dev, "ossi-afe ready, irq %d\n", afe->irq);
	return 0;
}

static const struct of_device_id ossi_afe_of_match[] = {
	{ .compatible = "oplus,ossi-afe" },
	{ }
};
MODULE_DEVICE_TABLE(of, ossi_afe_of_match);

static struct platform_driver ossi_afe_driver = {
	.probe = ossi_afe_probe,
	.driver = {
		.name = "ossi-afe",
		.of_match_table = ossi_afe_of_match,
	},
};
module_platform_driver(ossi_afe_driver);

MODULE_DESCRIPTION("OPlus OSSI AFE ALSA driver");
MODULE_LICENSE("GPL");
