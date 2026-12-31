#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
#include <assert.h>
#include <errno.h>
#include <string.h>
typedef uint32_t u32;
typedef uint16_t u16;
#include "mt6885-reg.h"
#include "mt6885-interconnection.h"
#include "voice-afe-stock.h"
#define ARRAY_SIZE(x) (sizeof(x)/sizeof(*x))
#define BIT(x) (1U<<(x))
#define GENMASK(x,y) ((2*BIT(x)-1)&~(BIT(y)-1))
#define BUILD_BUG_ON(x) _Static_assert(!(x), "wrong array size")
#define dev_info(...) do {} while (0)
#define guard(m) (void)
#define lockdep_assert_held(m)
#define snd_pcm_substream_chip(s) ((s)->a)
#define snd_kcontrol_chip(k) ((k)->a)
struct ossi_afe {bool media_open, mic_open, mic_hostless, speech_open, speech_on, speech_mute, handsfree;
    char *base; u32 speech_saved[7],saved[5]; unsigned int power;};
struct snd_pcm_runtime { int hw; };
struct snd_pcm_substream {struct ossi_afe *a; struct snd_pcm_runtime *runtime; };
struct snd_kcontrol {struct ossi_afe *a; int private_value;};
struct snd_ctl_elem_value {struct {struct {long value[1];} integer;} value;};
static bool clk, amp, failure, inject;
static int ossi_hw;
static u32 readl(char *p) { return *(u32*)p; }
static void writel(u32 v,char *p) { assert(clk);*(u32*)p=v; }
static int afe_port_on(struct ossi_afe *a,int n) { assert(!n&&!clk&&!amp);clk=true;return 0; }
static void afe_port_off(struct ossi_afe *a,int n) { assert(!n&&clk&&!amp);clk=false; }
static void afe_update(struct ossi_afe *a,u32 off,u32 mask,u32 val) {
    if(inject && off==PCM2_INTF_CON && (val&1))return;
    writel((readl(a->base+off)&~mask) | (val & mask),a->base+off);
}
static int ossi_voice_amp_set(bool on,bool free) {assert(clk); amp=on;return failure&&on?-EIO:0;}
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

int main(void)
{
 u32 reg[16384],orig[16384]; memset(reg,0x60,sizeof(reg)); memcpy(orig,reg,sizeof(reg));
 struct ossi_afe a={.base=(char*)reg,.speech_mute=true};a.saved[4]=reg[AFE_CONN_24BIT/4];
 struct snd_pcm_runtime r;
 struct snd_pcm_substream s={&a,&r};
 struct snd_kcontrol mute={&a,0},spk={&a,1};
 struct snd_ctl_elem_value v={};
 a.mic_open=true;assert(speech_open(&s)==-EBUSY);a.mic_open=false;
 a.media_open=true;assert(speech_open(&s)==-EBUSY);a.media_open=false;
 assert(speech_open(&s)==0);assert(speech_prepare(&s)==0);
 assert(reg[PCM2_INTF_CON/4]==0x5f&&reg[AFE_CONN0/4]==0x4000&&reg[AFE_CONN1/4]==0x4000);
 a.mic_hostless=true;speech_uplink(&a);assert(reg[AFE_CONN17/4]==0 && reg[AFE_CONN18/4]==0);
 assert(speech_put(&mute,&v)==1);assert(reg[AFE_CONN17/4]==8&&reg[AFE_CONN18/4]==8);
 v.value.integer.value[0]=1;assert(speech_put(&mute,&v)==1&&reg[AFE_CONN17/4]==0&&reg[AFE_CONN18/4]==0);
 assert(speech_put(&spk,&v)==1&&a.handsfree&&amp);
 assert(!speech_get(&spk,&v)&&v.value.integer.value[0]==1);
 failure=true;v.value.integer.value[0]=0;assert(speech_put(&spk,&v)==-EIO&&!clk&&!amp);
 a.mic_hostless=false;
 assert(!speech_free(&s)&&!speech_close(&s));assert(!memcmp(orig,reg,sizeof(reg)));
 assert(speech_open(&s)==0);assert(speech_prepare(&s)==-EIO&&!clk&&!amp);
 assert(!memcmp(orig,reg,sizeof(reg)));
 failure=false;inject=true;assert(speech_prepare(&s)==-EIO&&!clk&&!amp);
 assert(!memcmp(orig,reg,sizeof(reg)));
 inject=false;assert(speech_prepare(&s)==0);assert(!speech_prepare(&s));
 assert(!speech_free(&s)&&!speech_close(&s));assert(!memcmp(orig,reg,sizeof(reg)));
 puts("PCM2=0x5f DL=0x4000/0x4000 UL=mute->8/8->mute. Exclusive open, amp/readback errors, free+close restoration passed");
}
