// SPDX-License-Identifier: GPL-2.0-only
/* MT6893 LVTS V4. Sensor IDs are local to the combined AP + MCU DT node. */
#ifndef MT6893_LVTS_CAL_H
#define MT6893_LVTS_CAL_H

#define MT6893_NTCS	7
#define MT6893_NTS	17
#define MT6893_NWORDS	22
#define MT6893_TRIP_MC	113500
#define MT6893_FACTOR	(-252500)

static const struct {
	u8 first;	/* Thermal OF ID 0 is the maximum of all 17 sensors. */
	u8 count;
	u8 dominant;
} mt6893_map[MT6893_NTCS] = {
	{  1, 2, 1 }, {  3, 2, 0 }, {  5, 4, 1 },	/* MCU */
	{  9, 2, 1 }, { 11, 2, 1 }, { 13, 2, 0 }, { 15, 3, 0 }, /* AP */
};

static u32 mt6893_count_rc(const u32 *words, unsigned int tc)
{
	unsigned int start;

	if (!tc)
		return words[21] & GENMASK(23, 0);

	start = 3 * tc - 2;
	return ((words[start] >> 24) << 16) |
	       ((words[start + 1] >> 24) << 8) | (words[start + 2] >> 24);
}

static bool mt6893_cal_valid(const u32 *words)
{
	unsigned int i;
	u32 value;

	/* Never substitute default calibrations for a wrong or empty tag. */
	value = words[0] >> 24;
	if (!value || value >= LVTS_GOLDEN_TEMP_MAX)
		return false;
	for (i = 1; i <= MT6893_NTS; i++) {
		value = words[i] & GENMASK(23, 0);
		/* Bring-up bounds around MT6893's nominal R=35000 and RC=2750. */
		if (value < 25000 || value > 45000)
			return false;
	}
	for (i = 0; i < MT6893_NTCS; i++) {
		value = mt6893_count_rc(words, i);
		if (value < 2000 || value > 3500)
			return false;
	}
	return true;
}

/* The vendor compares the integer ratio in permille, not an absolute delta. */
static bool mt6893_rck_valid(u32 measured, u32 reference)
{
	if (!measured || !reference || measured > GENMASK(23, 0))
		return false;

	return div_u64((u64)max(measured, reference) * 1000,
		       min(measured, reference)) <= 1061;
}

static u32 mt6893_edata(u32 rc, u32 r)
{
	return ((u64)rc * r) >> 14;
}

#endif
