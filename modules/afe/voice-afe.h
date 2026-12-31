// SPDX-License-Identifier: GPL-2.0-only
/* PEYM00: both slots share MD1. Mirror MT6885 Hostless Speech without
 * running DL9/VUL12 DMA or copying call audio into AP memory.
 */
static const u16 speech_regs[] = {
	PCM2_INTF_CON, AFE_CONN0, AFE_CONN1,
	AFE_CONN17, AFE_CONN18, AFE_CONN17_1, AFE_CONN18_1,
};

static void speech_uplink(struct ossi_afe *a)
{
	u32 mic = (a->mic_hostless && !a->speech_mute) ? BIT(I_ADDA_UL_CH1) : 0;

	lockdep_assert_held(&a->power);
	writel(mic, a->base + AFE_CONN17);
	writel(mic, a->base + AFE_CONN18);
	dev_info(a->dev, "Hostless Speech UL %x/%x\n",
		 readl(a->base + AFE_CONN17), readl(a->base + AFE_CONN18));
}

static int speech_open(struct snd_pcm_substream *s)
{
	struct ossi_afe *a = snd_pcm_substream_chip(s);

	guard(mutex)(&a->power);
	if (a->media_open || a->mic_open)
		return -EBUSY;
	a->speech_open = true;
	s->runtime->hw = ossi_hw;
	return 0;
}

static int speech_off(struct ossi_afe *a)
{
	int i, ret;

	lockdep_assert_held(&a->power);
	if (!a->speech_on)
		return 0;
	a->speech_on = false;
	writel(0, a->base + AFE_CONN17);
	writel(0, a->base + AFE_CONN18);
	ret = ossi_voice_amp_set(false, false);
	afe_update(a, PCM2_INTF_CON, PCM2_EN_MASK_SFT, 0);
	for (i = ARRAY_SIZE(speech_regs) - 1; i >= 0; i--)
		writel(a->speech_saved[i], a->base + speech_regs[i]);
	afe_update(a, AFE_CONN_24BIT, GENMASK(18, 17), a->saved[4]);
	afe_port_off(a, 0);
	dev_info(a->dev, "Hostless Speech off amp=%d\n", ret);
	return ret;
}

/* Set up the whole route in PREPARE, while sleeping is permitted. */
static int speech_prepare(struct snd_pcm_substream *s)
{
	struct ossi_afe *a = snd_pcm_substream_chip(s);
	u32 cfg = speech_pcm2_config();
	int i, ret;

	guard(mutex)(&a->power);
	if (a->speech_on)
		return 0;
	if (a->mic_open)
		return -EBUSY;
	ret = afe_port_on(a, 0);
	if (ret)
		return ret;
	BUILD_BUG_ON(ARRAY_SIZE(speech_regs) != ARRAY_SIZE(a->speech_saved));
	for (i = 0; i < ARRAY_SIZE(speech_regs); i++)
		a->speech_saved[i] = readl(a->base + speech_regs[i]);
	if (a->speech_saved[0] & PCM2_EN_MASK_SFT) {
		afe_port_off(a, 0);
		return -EBUSY;
	}

	/* mt6885-dai-pcm.c hw_params, then the PCM_2_EN DAPM supply.
	 * Only set the two 24-bit output flags used by PCM 2.
	 */
	afe_update(a, PCM2_INTF_CON, 0xfffffffe, cfg);
	afe_update(a, AFE_CONN_24BIT, GENMASK(18, 17), GENMASK(18, 17));
	writel(0, a->base + AFE_CONN17_1);
	writel(0, a->base + AFE_CONN18_1);
	speech_uplink(a);
	writel(BIT(I_PCM_2_CAP_CH1), a->base + AFE_CONN0);
	writel(BIT(I_PCM_2_CAP_CH1), a->base + AFE_CONN1);
	afe_update(a, PCM2_INTF_CON, PCM2_EN_MASK_SFT, PCM2_EN_MASK_SFT);
	a->speech_on = true;
	dev_info(a->dev, "Hostless Speech PCM2=%x DL=%x/%x handsfree=%d\n",
		 readl(a->base + PCM2_INTF_CON), readl(a->base + AFE_CONN0),
		 readl(a->base + AFE_CONN1), a->handsfree);
	if ((readl(a->base + PCM2_INTF_CON) & GENMASK(7, 0)) != (cfg | PCM2_EN_MASK_SFT) ||
	    readl(a->base + AFE_CONN0) != BIT(I_PCM_2_CAP_CH1) ||
	    readl(a->base + AFE_CONN1) != BIT(I_PCM_2_CAP_CH1))
		ret = -EIO;
	else
		ret = ossi_voice_amp_set(true, a->handsfree);
	if (ret)
		speech_off(a);
	return ret;
}

static int speech_free(struct snd_pcm_substream *s)
{
	struct ossi_afe *a = snd_pcm_substream_chip(s);

	guard(mutex)(&a->power);
	return speech_off(a);
}

static int speech_close(struct snd_pcm_substream *s)
{
	struct ossi_afe *a = snd_pcm_substream_chip(s);

	guard(mutex)(&a->power);
	a->speech_open = false;
	a->speech_mute = true;
	a->handsfree = false;
	return speech_off(a);
}

static int speech_trigger(struct snd_pcm_substream *s, int cmd)
{
	/* No AP data stream. Only PREPARE and HW_FREE control this link. */
	return -EOPNOTSUPP;
}

static snd_pcm_uframes_t speech_pointer(struct snd_pcm_substream *s)
{
	return 0;
}

static const struct snd_pcm_ops speech_ops = {
	.open = speech_open, .close = speech_close, .prepare = speech_prepare,
	.hw_free = speech_free, .trigger = speech_trigger, .pointer = speech_pointer,
};

static int speech_get(struct snd_kcontrol *k, struct snd_ctl_elem_value *v)
{
	struct ossi_afe *a = snd_kcontrol_chip(k);

	guard(mutex)(&a->power);
	v->value.integer.value[0] = k->private_value ? a->handsfree : a->speech_mute;
	return 0;
}

static int speech_put(struct snd_kcontrol *k, struct snd_ctl_elem_value *v)
{
	struct ossi_afe *a = snd_kcontrol_chip(k);
	long val = v->value.integer.value[0];
	int ret;

	guard(mutex)(&a->power);
	if (val != 0 && val != 1)
		return -EINVAL;
	if (k->private_value) {
		if (a->handsfree == val)
			return 0;
		if (a->speech_on) {
			ret = ossi_voice_amp_set(true, val);
			if (ret) {
				speech_off(a);
				return ret;
			}
		}
		a->handsfree = val;
	} else {
		if (a->speech_mute == val)
			return 0;
		a->speech_mute = val;
		if (a->speech_on)
			speech_uplink(a);
	}
	return 1;
}

static int speech_register(struct ossi_afe *a, struct snd_card *card)
{
	static const struct snd_kcontrol_new controls[] = {
		{ .iface = SNDRV_CTL_ELEM_IFACE_MIXER, .name = "Speech Mic Mute",
		  .info = snd_ctl_boolean_mono_info, .get = speech_get, .put = speech_put },
		{ .iface = SNDRV_CTL_ELEM_IFACE_MIXER, .name = "Speech Handsfree",
		  .info = snd_ctl_boolean_mono_info, .get = speech_get, .put = speech_put,
		  .private_value = 1 },
	};
	struct snd_pcm *pcm;
	int i, ret;

	a->speech_mute = true;
	for (i = 0; i < ARRAY_SIZE(controls); i++) {
		ret = snd_ctl_add(card, snd_ctl_new1(&controls[i], a));
		if (ret)
			return ret;
	}
	ret = snd_pcm_new(card, "Hostless Speech", 2, 1, 0, &pcm);
	if (ret)
		return ret;
	pcm->private_data = a;
	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &speech_ops);
	return snd_pcm_set_managed_buffer_all(pcm, SNDRV_DMA_TYPE_VMALLOC, NULL, 0, 65536);
}
