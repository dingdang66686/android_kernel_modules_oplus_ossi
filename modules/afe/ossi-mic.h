// SPDX-License-Identifier: GPL-2.0-only
/* MT6893 ADDA -> UL1. The MT6359 codec owns the analogue path via DAPM. */
#include <linux/delay.h>
#include <linux/mfd/syscon.h>
#include <linux/regulator/consumer.h>
#include <sound/soc.h>
#include "mt6359.h"

struct ossi_mic {
	struct snd_soc_card card;
	struct regmap *top;
	struct regulator *supply;
	u32 delay;
};

/* Select the existing board pin groups in the same order as mt6885-afe-gpio. */
static int mic_pins(struct ossi_afe *a, bool on, bool loop)
{
	static const char * const groups[][2] = {
		{ "aud_clk_mosi_off", "aud_clk_mosi_on" },
		{ "aud_dat_miso0_off", "aud_dat_miso0_on" },
		{ "aud_dat_miso1_off", "aud_dat_miso1_on" },
		{ "aud_dat_mosi_off", "aud_dat_mosi_on" },
	};
	int i, ret = 0;

	for (i = 0; i < (loop ? 4 : 3); i++) {
		struct pinctrl_state *s = pinctrl_lookup_state(a->pins, groups[i][on]);
		int err = IS_ERR(s) ? PTR_ERR(s) : pinctrl_select_state(a->pins, s);

		if (err)
			ret = err;
	}
	return ret;
}

/* MTKAIF protocol 2, P2 clock. Find the last tap before the first cycle
 * transition on each of the two data lines used by AIF1 (mt8192-mt6359).
 */
static int mic_calibrate(struct snd_soc_pcm_runtime *rtd)
{
	struct snd_soc_component *codec = snd_soc_rtd_to_codec(rtd, 0)->component;
	struct ossi_afe *a = snd_soc_card_get_drvdata(rtd->card);
	struct ossi_mic *m = a->mic;
	int i, p, tap[2] = { -1, -1 }, cycle[2] = {}, ret;
	u32 orig, pad, val;

	mt6359_set_mtkaif_protocol(codec, MT6359_MTKAIF_PROTOCOL_2_CLK_P2);
	ret = regmap_read(m->top, 0x32c, &orig);
	if (ret || (orig & 1))
		return ret ?: -EBUSY;
	ret = regulator_enable(m->supply);
	if (ret)
		return ret;
	guard(mutex)(&a->power);
	ret = afe_get(a);
	if (ret)
		goto supply;
	ret = mic_pins(a, true, true);
	if (ret)
		goto pins;
	pad = readl(a->base + 0xe40);
	mt6359_mtkaif_calibration_enable(codec);
	afe_update(a, 0xe40, 0xff, 0x38);
	afe_update(a, 0xe40, 0xff, 0x39);
	for (p = 0; p <= 42; p++) {
		mt6359_set_mtkaif_calibration_phase(codec, p, p, 0);
		ret = regmap_update_bits(m->top, 0x32c, 0xffff, 4);
		if (!ret)
			ret = regmap_update_bits(m->top, 0x32c, 1, 1);
		if (!ret)
			ret = regmap_read_poll_timeout(m->top, 0x330, val,
					(val & GENMASK(29, 28)) == GENMASK(29, 28), 1, 2000);
		regmap_update_bits(m->top, 0x32c, 1, 0);
		if (ret)
			break;
		for (i = 0; i < 2; i++) {
			int v = (val >> (4 * i)) & 15;

			if (!p)
				cycle[i] = v;
			else if (tap[i] < 0 && cycle[i] != v)
				tap[i] = p - 1;
		}
		if (tap[0] >= 0 && tap[1] >= 0)
			break;
	}
	regmap_update_bits(m->top, 0x32c, 0xffff, orig);
	mt6359_set_mtkaif_calibration_phase(codec, max(0, tap[0]), max(0, tap[1]), 0);
	afe_update(a, 0xe40, 0xff, 0x38);
	mt6359_mtkaif_calibration_disable(codec);
	writel(pad, a->base + 0xe40);
	m->delay = (abs(cycle[0] - cycle[1]) << 12) | ((cycle[0] < cycle[1]) << 8);
	dev_info(a->dev, "MTKAIF taps %d/%d cycles %d/%d err %d\n",
		 tap[0], tap[1], cycle[0], cycle[1], ret);
	if (tap[0] < 0 || tap[1] < 0)
		ret = ret ?: -EIO;
pins:
	mic_pins(a, false, true);
	afe_put(a);
supply:
	regulator_disable(m->supply);
	return ret;
}

static int mic_open(struct snd_soc_component *c, struct snd_pcm_substream *s)
{
	struct ossi_afe *a = snd_soc_card_get_drvdata(c->card);
	int ret;

	snd_soc_set_runtime_hwparams(s, &ossi_hw);
	ret = snd_pcm_hw_constraint_step(s->runtime, 0, SNDRV_PCM_HW_PARAM_PERIOD_BYTES, 16);
	if (ret < 0)
		return ret;
	guard(mutex)(&a->power);
#ifdef OSSI_VOICE
	if (a->speech_open && !a->speech_on)
		return -EBUSY;
#endif
	ret = afe_get(a);
	if (ret)
		return ret;
	ret = mic_pins(a, true, false);
	if (ret) {
		mic_pins(a, false, false);
		afe_put(a);
		return ret;
	}
	afe_update(a, 0, BIT(24), 0); /* aud_adc */
	writel(0x38, a->base + 0xe40);
	writel(BIT(31) | BIT(16), a->base + 0xe00);
	afe_update(a, 0xe28, 0xf100, a->mic->delay);
	afe_update(a, 0xe20, BIT(0), 0);
	afe_update(a, 0x120, BIT(0), 0);
	/* MT6885 35 Hz high pass at 48 kHz */
	writel(0, a->base + 0x290);
	writel(0x3fb8, a->base + 0x294);
	writel(0x3fb80000, a->base + 0x298);
	writel(0x3fb80000, a->base + 0x29c);
	writel(0xc048, a->base + 0x2a0);
#ifdef OSSI_VOICE
	a->mic_open = true;
	a->mic_hostless = a->speech_on;
	if (a->mic_hostless)
		speech_uplink(a);
	else
#endif
	{
		writel(BIT(3), a->base + 0x470);
		writel(BIT(4), a->base + 0x474);
	}
	afe_update(a, 0x124, BIT(0), BIT(0));
	writel((3 << 17) | BIT(10), a->base + 0x114);
	return 0;
}

static int mic_close(struct snd_soc_component *c, struct snd_pcm_substream *s)
{
	struct ossi_afe *a = snd_soc_card_get_drvdata(c->card);

	guard(mutex)(&a->power);
#ifdef OSSI_VOICE
	a->mic_open = false;
	a->mic_hostless = false;
	if (a->speech_on)
		speech_uplink(a);
#endif
	afe_update(a, 0x114, BIT(0), 0);
	usleep_range(125, 150);
	afe_update(a, 0x124, BIT(0), 0);
	writel(0, a->base + 0x470);
	writel(0, a->base + 0x474);
	afe_update(a, 0, BIT(24), a->saved[0]);
	mic_pins(a, false, false);
	afe_put(a);
	return 0;
}

static int mic_new(struct snd_soc_component *c, struct snd_soc_pcm_runtime *rtd)
{
	return snd_pcm_set_managed_buffer_all(rtd->pcm, SNDRV_DMA_TYPE_DEV, c->dev, 65536, 65536);
}

static int mic_prepare(struct snd_soc_component *c, struct snd_pcm_substream *s)
{
	struct ossi_afe *a = snd_soc_card_get_drvdata(c->card);

#ifdef OSSI_VOICE
	if (a->mic_hostless)
		return 0;
#endif
	ossi_dma(a, s, 2);
	return 0;
}

static int mic_trigger(struct snd_soc_component *c, struct snd_pcm_substream *s, int cmd)
{
	struct ossi_afe *a = snd_soc_card_get_drvdata(c->card);

	/* Wait for DAPM to power and connect the ADC before enabling the SRC. */
	if (cmd == SNDRV_PCM_TRIGGER_START || cmd == SNDRV_PCM_TRIGGER_RESUME)
		afe_update(a, 0x114, BIT(0), BIT(0));
#ifdef OSSI_VOICE
	/* DAPM owns the microphone. In a call only the modem consumes ADDA. */
	if (a->mic_hostless) {
		if (cmd == SNDRV_PCM_TRIGGER_STOP || cmd == SNDRV_PCM_TRIGGER_SUSPEND)
			afe_update(a, 0x114, BIT(0), 0);
		return 0;
	}
#endif
	return ossi_run(a, s, 2, cmd);
}

static int mic_sync(struct snd_soc_component *c, struct snd_pcm_substream *s)
{
	struct ossi_afe *a = snd_soc_card_get_drvdata(c->card);

	synchronize_irq(a->irq);
	return 0;
}

static snd_pcm_uframes_t mic_pos(struct snd_soc_component *c, struct snd_pcm_substream *s)
{
	struct ossi_afe *a = snd_soc_card_get_drvdata(c->card);

#ifdef OSSI_VOICE
	if (a->mic_hostless)
		return 0;
#endif
	return ossi_pos(a, s, 2);
}

static const struct snd_soc_component_driver mic_component = {
	.name = "ossi-ul1", .pcm_new = mic_new, .open = mic_open, .close = mic_close,
	.prepare = mic_prepare, .trigger = mic_trigger, .pointer = mic_pos, .sync_stop = mic_sync,
};
static struct snd_soc_dai_driver mic_dai = {
	.name = "ossi-ul1",
	.capture = {
		.stream_name = "UL1 Capture", .channels_min = 2, .channels_max = 2,
		.rates = SNDRV_PCM_RATE_48000, .formats = SNDRV_PCM_FMTBIT_S16_LE,
	},
};
SND_SOC_DAILINK_DEFS(ul1, DAILINK_COMP_ARRAY(COMP_CPU("ossi-ul1")),
	DAILINK_COMP_ARRAY(COMP_CODEC("mt6359-sound", "mt6359-snd-codec-aif1")),
	DAILINK_COMP_ARRAY(COMP_PLATFORM(NULL)));
static struct snd_soc_dai_link mic_link = {
	.name = "ossi-mic", .stream_name = "ossi-mic", .capture_only = 1,
	.init = mic_calibrate, SND_SOC_DAILINK_REG(ul1),
};

static int ossi_mic_register(struct ossi_afe *a)
{
	struct device *dev = a->dev;
	struct ossi_mic *m;
	int ret;

	m = devm_kzalloc(dev, sizeof(*m), GFP_KERNEL);
	if (!m)
		return -ENOMEM;
	a->mic = m;
	m->top = syscon_regmap_lookup_by_phandle(dev->of_node, "topckgen");
	if (IS_ERR(m->top))
		return PTR_ERR(m->top);
	m->supply = devm_regulator_get_optional(dev, "vaud18");
	if (IS_ERR(m->supply))
		return PTR_ERR(m->supply);
	ret = devm_snd_soc_register_component(dev, &mic_component, &mic_dai, 1);
	if (ret)
		return ret;
	ul1_platforms[0].name = dev_name(dev);
	m->card.name = "ossi-mic";
	m->card.owner = THIS_MODULE;
	m->card.dev = dev;
	m->card.dai_link = &mic_link;
	m->card.num_links = 1;
	snd_soc_card_set_drvdata(&m->card, a);
	return devm_snd_soc_register_card(dev, &m->card);
}
