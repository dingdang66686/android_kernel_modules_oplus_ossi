// SPDX-License-Identifier: GPL-2.0-only
/* Host replay of the speaker driver's register sequences, without hardware. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
typedef uint8_t u8;
typedef uint16_t u16;
struct regmap { u16 reg[0x77]; };
struct work_struct;
#define BIT(n) (1U << (n))
#define GENMASK(h,l) (((1U << ((h) + 1)) - 1) & ~((1U << (l)) - 1))
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define DEFINE_MUTEX(lock) int lock
#define mutex_lock(m) assert(!(*(m))++)
#define mutex_unlock(m) assert((*(m))-- == 1)
#define DECLARE_DELAYED_WORK(var, fn) bool var
#define schedule_delayed_work(p,t) (*(p) = true)
#define cancel_delayed_work_sync(p) (*(p) = false)
#define msleep(ms) ((void)0)
#define EXPORT_SYMBOL_GPL(sym)
#define dev_err(...) ((void)0)
#define dev_info(...) ((void)0)
#define dev_info_ratelimited(...) ((void)0)

static unsigned int count, fail_at;
static int regmap_update_bits(struct regmap *r, u8 reg, u16 mask, u16 val)
{
	if (++count == fail_at)
		return -EIO;
	if (reg > 1)
		assert((r->reg[0] & 0x19) == 1);
	r->reg[reg] = (r->reg[reg] & ~mask) | (val & mask);
	return 0;
}
static int regmap_read(struct regmap *r, u8 reg, unsigned int *val)
{
	if (++count == fail_at)
		return -EIO;
	*val = r->reg[reg];
	return 0;
}
#include "amp-replay.inc"

static struct regmap map[2];
static struct ossi_spk chips[2];
static void quiet(void)
{
	for (int i = 0; i < 2; ++i)
		assert((map[i].reg[0] & 0x19) == 1);
}
int main(void)
{
	for (int i = 0; i < 2; ++i) {
		chips[i].regmap = &map[i];
		chips[i].addr = 0x34 + i;
		ossi_spk_devs[i] = &chips[i];
		map[i].reg[0x10] = 0x56;
		map[i].reg[0x11] = 0x40;
		map[i].reg[0x13] = 0x10f;
	}
	assert(!ossi_speakers_set(true));
	assert(ossi_voice_amp_set(true, false) == -EBUSY);
	assert(!ossi_voice_amp_set(false, false));
	assert(ossi_spk_monitor && map[0].reg[0] == 0x18 && map[1].reg[0] == 0x18);
	assert(!ossi_speakers_set(false));
	quiet();
	assert(!ossi_voice_amp_set(true, true));
	assert(!ossi_voice_amp_set(true, false));
	assert(map[0].reg[0] == 8 && map[1].reg[0] == 1);
	assert(map[0].reg[2] == 0x18 && map[0].reg[0x62] == 0xc000);
	assert(map[0].reg[0x5f] == 0x3c0 && map[0].reg[0x76] == 0x4c00);
	assert(ossi_speakers_set(true) == -EBUSY);
	assert(!ossi_speakers_set(false));
	assert(ossi_spk_monitor);
	map[1].reg[0x10] = 0;
	ossi_spk_monitor_work(NULL);
	assert(!ossi_spk_fault && map[0].reg[0] == 8);
	map[0].reg[0x10] = 0;
	ossi_spk_monitor_work(NULL);
	assert(ossi_spk_fault && ossi_voice_amp_set(true, true) == -EIO);
	quiet();
	map[1].reg[0x10] = map[0].reg[0x10] = 0x56;
	assert(!ossi_voice_amp_set(false, false));
	unsigned int failures = 0;
	for (int speaker = 0; speaker < 2; speaker++) {
		/* Both directions of live switching, one I2C error at every step. */
		for (unsigned int i = 1; ; ++i) {
			assert(!ossi_voice_amp_set(true, !speaker));
			count = 0;
			fail_at = i;
			int rc = ossi_voice_amp_set(true, speaker);
			fail_at = 0;
			if (rc) {
				assert(rc == -EIO && ossi_spk_fault);
				quiet();
				assert(ossi_voice_amp_set(true, speaker) == -EIO);
				failures++;
			} else {
				assert(count < i);
				assert(map[0].reg[0] == (speaker ? 0x18 : 8));
				assert(map[1].reg[0] == (speaker ? 0x18 : 1));
			}
			assert(!ossi_voice_amp_set(false, false));
			assert(!ossi_spk_monitor);
			quiet();
			if (!rc)
				break;
		}
	}
	assert(!ossi_speakers_set(true));
	assert(map[0].reg[2] == 8 && map[0].reg[0x62] == 0);
	assert(map[0].reg[0x5f] == 0x180 && map[0].reg[0x76] == 0x5e00);
	assert(!ossi_speakers_set(false));
	printf("TFA9873: owner, profile, monitoring and %u switch faults passed\n", failures);
}
