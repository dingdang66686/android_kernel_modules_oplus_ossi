// SPDX-License-Identifier: GPL-2.0-only
/* MT6885 I2S2 -> UL5. CLK gates, interconnect and slots follow mt6885-dai-i2s.c,
 * mt6885-afe-pcm.c and PEYM00's tfavib_platform.config. BCK/LRCK are shared
 * with I2S1. Only the playback stream controls the TFA9873 amplifier.
 */
static unsigned int vi_periods, haptic_clipped, vi_peaks[2], haptic_frames_32;
static unsigned int vi_live_periods;
module_param(vi_live_periods, uint, 0444);
module_param_array(vi_peaks, uint, NULL, 0444);
module_param(haptic_frames_32, uint, 0444);
module_param(vi_periods, uint, 0444);
module_param(haptic_clipped, uint, 0444);

/* One S32 playback/capture pair. Each stream has one writer and only
 * touches its own counters. Publish after both PCMs have closed. */
#define VI_BIN 128
#define VI_BINS 24
struct vi_onset {
	s64 start_ns;
	unsigned int frames;
	unsigned int first[2]; /* one-based, zero if not seen */
	unsigned int peak[VI_BINS][2];
};
static struct vi_onset vi_tx, vi_rx;
static char vi_onset[1024];
module_param_string(vi_onset, vi_onset, sizeof(vi_onset), 0400);

static void vi_note(struct vi_onset *stream, unsigned int slot, unsigned int value)
{
	unsigned int bin = stream->frames / VI_BIN;

	if (bin < VI_BINS && value) {
		if (!stream->first[slot])
			stream->first[slot] = stream->frames + 1;
		stream->peak[bin][slot] = max(stream->peak[bin][slot], value);
	}
}

static void vi_publish(void)
{
	static unsigned int seq;
	int i, n;

	if (!vi_tx.frames)
		return;
	kernel_param_lock(THIS_MODULE);
	n = scnprintf(vi_onset, sizeof(vi_onset),
		      "seq=%u tx_us=%lld rx_us=%lld frames=%u,%u first_1based=%u,%u,%u,%u\n"
		      "frame input output V I",
		      ++seq, vi_tx.start_ns / 1000LL, vi_rx.start_ns / 1000LL,
		      vi_tx.frames, vi_rx.frames, vi_tx.first[0], vi_tx.first[1],
		      vi_rx.first[0], vi_rx.first[1]);
	for (i = 0; i < VI_BINS && i * VI_BIN < max(vi_tx.frames, vi_rx.frames); i++)
		n += scnprintf(vi_onset + n, sizeof(vi_onset) - n, "\n%d %u %u %u %u",
			       i * VI_BIN, vi_tx.peak[i][0], vi_tx.peak[i][1],
			       vi_rx.peak[i][0], vi_rx.peak[i][1]);
	kernel_param_unlock(THIS_MODULE);
}

static const u16 vi_regs[] = {
	0xd70, 0xd74, 0xd80, 0xd84, /* CONN44/45 + high words */
	0x994, 0x8cc, 0x38, /* CONN_24BIT_1, MEMIF_CON0, I2S_CON2 */
};

static int vi_enable(struct ossi_afe *a)
{
	struct clk_bulk_data *m = a->rxclk;
	unsigned int i;
	int ret;

	lockdep_assert_held(&a->power);
	BUILD_BUG_ON(ARRAY_SIZE(vi_regs) != ARRAY_SIZE(a->rx_saved));
	ret = clk_set_parent(m[0].clk, a->core[4].clk);
	if (ret)
		return ret;
	ret = clk_set_rate(m[1].clk, 12288000);
	if (ret)
		return ret;
	ret = clk_bulk_prepare_enable(2, m);
	if (ret)
		return ret;
	if (clk_get_rate(m[1].clk) != 12288000) {
		clk_bulk_disable_unprepare(2, m);
		return -EINVAL;
	}
	for (i = 0; i < ARRAY_SIZE(vi_regs); i++)
		a->rx_saved[i] = readl(a->base + vi_regs[i]);

	afe_update(a, 4, BIT(5), 0); /* aud_i2s2_bclk */
	afe_update(a, 0x994, GENMASK(13, 12), GENMASK(13, 12));
	afe_update(a, 0x8cc, BIT(1), 0);
	writel(0, a->base + 0xd80);
	writel(0, a->base + 0xd84);
	writel(BIT(25), a->base + 0xd70); /* I_I2S2_CH1 -> O44 */
	writel(BIT(26), a->base + 0xd74); /* I_I2S2_CH2 -> O45 */
	/* 8 update words, low-jitter, 48 kHz, I2S, two 32-bit slots. */
	writel((8 << 24) | 0x1a0b, a->base + 0x38);
	return 0;
}

static void vi_disable(struct ossi_afe *a)
{
	int i;

	lockdep_assert_held(&a->power);
	for (i = ARRAY_SIZE(vi_regs) - 1; i >= 0; i--)
		writel(a->rx_saved[i], a->base + vi_regs[i]);
	afe_update(a, 4, BIT(5), a->saved[1]);
	clk_bulk_disable_unprepare(2, a->rxclk);
}

/* Diagnostic maxima of the actual interleaved return slots. Pass all
 * samples to the original consumer unchanged, without touching calibration. */
static int vi_read(struct snd_pcm_substream *s, int channel,
		   unsigned long pos, struct iov_iter *iter, unsigned long bytes)
{
	struct snd_pcm_runtime *r = s->runtime;
	const s32 *src;
	unsigned long i;
	unsigned int peak[2] = {};

	if (channel || !IS_ALIGNED(pos | bytes, 8) ||
	    pos > r->dma_bytes || bytes > r->dma_bytes - pos)
		return -EINVAL;
	src = (const s32 *)(r->dma_area + pos);
	if (copy_to_iter(src, bytes, iter) != bytes)
		return -EFAULT;
	for (i = 0; i < bytes / sizeof(s32); i++) {
		unsigned int v = abs(src[i] >> 16);

		peak[i & 1] = max(peak[i & 1], v);
		vi_note(&vi_rx, i & 1, v);
		vi_rx.frames += i & 1;
	}
	if (peak[0] && peak[1])
		vi_live_periods++;
	for (i = 0; i < 2; i++)
		vi_peaks[i] = max(vi_peaks[i], peak[i]);
	return 0;
}

/* The stock player writes S32_LE, the existing one S16_LE. Clamp *before*
 * placing data in the DMA ring so that underrun cannot expose a full-scale
 * sample. The limit is the same as the A95 TfaPlayer PCM ceiling.
 */
static int haptic_write(struct snd_pcm_substream *s, int channel,
			unsigned long pos, struct iov_iter *iter, unsigned long bytes)
{
	struct snd_pcm_runtime *r = s->runtime;
	bool wide = r->format == SNDRV_PCM_FORMAT_S32_LE;
	union {
		s32 wide[128];
		s16 narrow[256];
	} buf;
	u32 clipped = 0;
	unsigned long start = pos, n, i;

	if (channel || !IS_ALIGNED(pos | bytes, wide ? 8 : 4) ||
	    pos > r->dma_bytes || bytes > r->dma_bytes - pos)
		return -EINVAL;
	while (bytes) {
		n = min_t(unsigned long, bytes, sizeof(buf));
		if (!copy_from_iter_full(&buf, n, iter))
			return -EFAULT;
		if (wide) {
			for (i = 0; i < n / sizeof(s32); i++) {
				/* Keep the stock envelope, rather than hard-clipping it. */
				s32 v = ((s64)buf.wide[i] * 3900) >> 15;

				vi_note(&vi_tx, 0, abs(buf.wide[i] >> 16));
				buf.wide[i] = clamp(v, -(3900 << 16), 3900 << 16);
				vi_note(&vi_tx, 1, abs(buf.wide[i] >> 16));
				vi_tx.frames += i & 1;
				clipped += v != buf.wide[i];
			}
		} else {
			for (i = 0; i < n / sizeof(s16); i++) {
				s16 v = buf.narrow[i];

				buf.narrow[i] = clamp_t(s16, v, -3900, 3900);
				clipped += v != buf.narrow[i];
			}
		}
		memcpy(r->dma_area + pos, &buf, n);
		pos += n;
		bytes -= n;
	}
	if (wide)
		haptic_frames_32 += (pos - start) / 8;
	haptic_clipped += clipped;
	return 0;
}
