// SPDX-License-Identifier: GPL-2.0-only
/* 48 kHz stereo. The DMA base and end high words precede the lows. */
static const struct {
	u32 con, base, end, cur, period, enable;
} dma_path[] = {
	{ 0xfbc, 0xfc4, 0xdcc, 0xdc4, 0x300, BIT(12) }, /* DL9, IRQ0 */
	{ 0x04c, 0x054, 0x064, 0x05c, 0x3ac, BIT(4) },  /* DL1, IRQ1 */
#ifdef OSSI_MIC
	{ 0x374, 0x37c, 0x38c, 0x384, 0x3b0, BIT(31) }, /* VUL12, IRQ2 */
#endif
#ifdef OSSI_FEEDBACK
	[VI_DMA] = { 0x228, 0x230, 0x240, 0x238, 0x3e4, BIT(20) }, /* UL5 = VUL3, IRQ3 */
#endif
};

static const struct snd_pcm_hardware ossi_hw = {
	.info = SNDRV_PCM_INFO_INTERLEAVED | SNDRV_PCM_INFO_MMAP |
		SNDRV_PCM_INFO_MMAP_VALID,
	.formats = SNDRV_PCM_FMTBIT_S16_LE,
	.rates = SNDRV_PCM_RATE_48000,
	.rate_min = 48000, .rate_max = 48000,
	.channels_min = 2, .channels_max = 2,
	.buffer_bytes_max = 65536,
	.period_bytes_min = 256, .period_bytes_max = 16384,
	.periods_min = 2, .periods_max = 8,
};

static int ossi_pcm_open(struct snd_pcm_substream *s)
{
	struct snd_pcm_runtime *r = s->runtime;
	int ret;

	r->hw = ossi_hw;
#ifdef OSSI_FEEDBACK
	if (s->pcm->device == VI_PCM)
		r->hw.formats = SNDRV_PCM_FMTBIT_S32_LE;
	if (s->pcm->device == 1) {
		r->hw.formats |= SNDRV_PCM_FMTBIT_S32_LE;
		/* All haptic writes must pass through the limiter. */
		r->hw.info &= ~(SNDRV_PCM_INFO_MMAP | SNDRV_PCM_INFO_MMAP_VALID);
	}
#endif
	ret = snd_pcm_hw_constraint_step(r, 0, SNDRV_PCM_HW_PARAM_PERIOD_BYTES, 16);
	if (ret < 0)
		return ret;
	ret = snd_pcm_hw_constraint_step(r, 0, SNDRV_PCM_HW_PARAM_BUFFER_BYTES, 16);
	if (ret < 0)
		return ret;
	return afe_open(snd_pcm_substream_chip(s), s->pcm->device);
}

static void ossi_dma(struct ossi_afe *a, struct snd_pcm_substream *s, unsigned int i)
{
	u64 base = s->runtime->dma_addr;
	u64 end = base + snd_pcm_lib_buffer_bytes(s) - 1;

	writel(upper_32_bits(base), a->base + dma_path[i].base - 4);
	writel(lower_32_bits(base), a->base + dma_path[i].base);
	writel(upper_32_bits(end), a->base + dma_path[i].end - 4);
	writel(lower_32_bits(end), a->base + dma_path[i].end);
	/* MT6885 uses HD_MODE=2 for S32_LE. */
	writel((10 << 24) | (s->runtime->format == SNDRV_PCM_FORMAT_S32_LE ? 2 : 0),
	       a->base + dma_path[i].con);
	writel(s->runtime->period_size, a->base + dma_path[i].period);
	scoped_guard(raw_spinlock_irqsave, &a->lock)
		afe_update(a, 0x2e4, 15 << (4 * i), 10 << (4 * i));
}

static unsigned int ossi_path(struct snd_pcm_substream *s)
{
#ifdef OSSI_FEEDBACK
	if (s->pcm->device == VI_PCM)
		return VI_DMA;
#endif
	return s->pcm->device;
}

static int ossi_prepare(struct snd_pcm_substream *s)
{
	ossi_dma(snd_pcm_substream_chip(s), s, ossi_path(s));
#ifdef OSSI_FEEDBACK
	if (s->pcm->device == VI_PCM)
		return 0; /* feedback alone never starts the amplifier */
	if (s->pcm->device == 1)
		memset(s->runtime->dma_area, 0, snd_pcm_lib_buffer_bytes(s));
#endif
	return afe_amp(s->pcm->device, true);
}

static int ossi_run(struct ossi_afe *a, struct snd_pcm_substream *s, unsigned int i, int cmd)
{
	u32 bit = BIT(i), en = dma_path[i].enable;

	guard(raw_spinlock_irqsave)(&a->lock);
	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
		WRITE_ONCE(a->stream[i], s);
		writel(bit, a->base + 0x3a8);
		afe_update(a, 0x3b4, bit, bit);
		afe_update(a, 0x3a0, bit, bit);
		afe_update(a, 0x10, en, en);
#ifdef OSSI_FEEDBACK
		if (i == 1 && !vi_tx.start_ns)
			vi_tx.start_ns = ktime_get_ns();
		if (i == VI_DMA && !vi_rx.start_ns)
			vi_rx.start_ns = ktime_get_ns();
#endif
		return 0;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		afe_update(a, 0x10, en, 0);
		afe_update(a, 0x3a0, bit, 0);
		afe_update(a, 0x3b4, bit, 0);
		WRITE_ONCE(a->stream[i], NULL);
		return 0;
	default:
		return -EINVAL;
	}
}

static int ossi_trigger(struct snd_pcm_substream *s, int cmd)
{
	return ossi_run(snd_pcm_substream_chip(s), s, ossi_path(s), cmd);
}

static int ossi_sync_stop(struct snd_pcm_substream *s)
{
	struct ossi_afe *a = snd_pcm_substream_chip(s);

	synchronize_irq(a->irq);
	return 0;
}

static int ossi_pcm_close(struct snd_pcm_substream *s)
{
	int ret = s->stream == SNDRV_PCM_STREAM_PLAYBACK ? afe_amp(s->pcm->device, false) : 0;

	ossi_trigger(s, SNDRV_PCM_TRIGGER_STOP);
	ossi_sync_stop(s);
	afe_close(snd_pcm_substream_chip(s), s->pcm->device);
	return ret;
}

static snd_pcm_uframes_t ossi_pos(struct ossi_afe *a, struct snd_pcm_substream *s, unsigned int i)
{
	u32 cur = readl(a->base + dma_path[i].cur);
	u32 frames = bytes_to_frames(s->runtime, cur - lower_32_bits(s->runtime->dma_addr));

	return frames < s->runtime->buffer_size ? frames : 0;
}

static snd_pcm_uframes_t ossi_pointer(struct snd_pcm_substream *s)
{
	return ossi_pos(snd_pcm_substream_chip(s), s, ossi_path(s));
}

static irqreturn_t ossi_pcm_irq(int irq, void *data)
{
	struct ossi_afe *a = data;
	u32 status = readl(a->base + 0x3a4) & GENMASK(ARRAY_SIZE(dma_path) - 1, 0);
	unsigned int i;

	if (!status)
		return IRQ_NONE;
	writel(status, a->base + 0x3a8);
	for (i = 0; i < ARRAY_SIZE(dma_path); i++) {
		struct snd_pcm_substream *s = READ_ONCE(a->stream[i]);

		if ((status & BIT(i)) && s) {
#ifdef OSSI_FEEDBACK
			if (i == VI_DMA)
				vi_periods++;
#endif
			snd_pcm_period_elapsed(s);
		}
	}
	return IRQ_HANDLED;
}

static const struct snd_pcm_ops ossi_pcm_ops = {
	.open = ossi_pcm_open,
	.close = ossi_pcm_close,
	.prepare = ossi_prepare,
	.trigger = ossi_trigger,
	.sync_stop = ossi_sync_stop,
	.pointer = ossi_pointer,
};
