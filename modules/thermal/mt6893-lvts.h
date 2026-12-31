/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * MT6893 RCK and legacy dual-domain binding for lvts_thermal.c.
 * The SSPM/LK on this board leaves all seven controllers powered down.
 * Register sequence from MediaTek mt6893/src/mtk_lvts_tc.c (4.19)
 * and drivers/thermal/mediatek/soc_temp_lvts.c (6.6).
 */
#include <linux/mutex.h>
#include <linux/timekeeping.h>
#include <linux/unaligned.h>
#include "mt6893-lvts-cal.h"

#define MT6893_RDATA0(base)	((base) + 0xb0)
#define MT6893_ACCESS		BIT(24)
#define MT6893_SENSING		BIT(25)
#define MT6893_READ(reg)	(0x81020000 | ((reg) << 8))
#define MT6893_WRITE(reg, val)	(MT6893_READ(reg) | BIT(16) | (val))
#define MT6893_ID_READ		(MT6893_READ(0xfc) | BIT(26) | 0x55)

static bool arm_hw_protection;
module_param(arm_hw_protection, bool, 0400);
MODULE_PARM_DESC(arm_hw_protection, "Enable MT6893 stage 3 after board validation");

static const struct lvts_platform_ops mt6893_ops = {
	.lvts_raw_to_temp = lvts_raw_to_temp_mt7988,
	.lvts_temp_to_raw = lvts_temp_to_raw_mt7988,
};

static const struct lvts_data mt6893_data = {
	.temp_factor = MT6893_FACTOR,
	.temp_offset = -MT6893_FACTOR,
	.gt_calib_bit_offset = 24,
	.num_cal_offsets = 3,
	.ops = &mt6893_ops,
};

struct mt6893_channel {
	struct mt6893_lvts *lv;
	unsigned int id;
	void __iomem *msr;
};

struct mt6893_lvts {
	struct mutex lock;
	struct mt6893_channel channel[MT6893_NTS + 1];
	int samples[MT6893_NTS + 1];
	u64 expires;
	u32 valid;
	struct device *dev;
	struct reset_control *rst[2];
	struct lvts_ctrl tc[MT6893_NTCS];
	u32 words[MT6893_NWORDS];
	struct thermal_zone_device *maximum;
	bool owned;
	bool armed;
	bool arm_failed;
};

static bool is_mt6893_lvts(struct device *dev)
{
	return of_device_is_compatible(dev_of_node(dev), "mediatek,mt6893-lvts");
}

/*
 * On this board mediatek,devinfo cells index words in the LK tag, NOT a
 * physical fuse bank. Bound each read by the DT cell, tag size and word count.
 * Do not map or export the devinfo window.
 */
static int mt6893_read_calibration(struct mt6893_lvts *lv)
{
	static const struct {
		const char *name;
		u32 offset;
		u32 size;
	} parts[] = {
		{ "e_data1", 0x1d0, 16 },
		{ "e_data2", 0x2f8, 72 },
	};
	struct device_node *np = dev_of_node(lv->dev);
	struct device_node *chosen __free(device_node) = of_find_node_by_path("/chosen");
	const u8 *tag;
	int len, i, j, index = 0;
	u32 count;

	if (!chosen)
		return -ENODEV;
	tag = of_get_property(chosen, "atag,devinfo", &len);
	if (!tag || len < sizeof(u32))
		return -ENODATA;
	count = get_unaligned_le32(tag);
	if (count > len / sizeof(u32) - 1)
		return -EINVAL;
	tag += sizeof(u32);
	for (i = 0; i < ARRAY_SIZE(parts); i++) {
		struct device_node *cell __free(device_node) =
			of_parse_phandle(np, "nvmem-cells", i);
		u32 reg[2];

		if (!cell || !of_device_is_compatible(cell->parent, "mediatek,devinfo") ||
		    of_property_match_string(np, "nvmem-cell-names", parts[i].name) != i ||
		    of_property_read_u32_array(cell, "reg", reg, 2) ||
		    reg[0] != parts[i].offset || reg[1] != parts[i].size ||
		    (reg[0] + reg[1]) / sizeof(u32) > count)
			return -EINVAL;
		for (j = 0; j < reg[1]; j += sizeof(u32))
			lv->words[index++] = get_unaligned_le32(tag + reg[0] + j);
	}
	if (index != MT6893_NWORDS || !mt6893_cal_valid(lv->words))
		return -ENODATA;
	return lvts_golden_temp_init(lv->dev, (u8 *)lv->words, &mt6893_data);
}

static int mt6893_cmd(void __iomem *base, u32 cmd)
{
	u32 status;

	writel(cmd, LVTS_CONFIG(base));
	udelay(5);
	return readl_poll_timeout(LVTS_CONFIG(base), status, !(status & MT6893_ACCESS),
				  2, 200);
}

static int mt6893_sequence(void __iomem *base, const u32 *cmds, size_t n)
{
	int ret;

	while (n--) {
		ret = mt6893_cmd(base, *cmds++);
		if (ret)
			return ret;
	}
	return 0;
}

static int mt6893_read_rck(void __iomem *base, int slot, u32 *measured)
{
	const u32 rc_setup[] = {
		MT6893_WRITE(0x0d, slot), MT6893_WRITE(0x06, 0x78),
		MT6893_WRITE(0x07, 0xa6), MT6893_WRITE(0x08, 0xf5),
		MT6893_WRITE(0x08, 0xfc), MT6893_WRITE(0x08, 0xf5),
	};
	u32 status;
	int ret;

	ret = mt6893_sequence(base, rc_setup, ARRAY_SIZE(rc_setup));
	if (ret)
		return ret;
	udelay(10);
	ret = mt6893_cmd(base, MT6893_WRITE(0x03, 0x02));
	if (ret)
		return ret;
	udelay(30);
	ret = readl_poll_timeout(LVTS_CONFIG(base), status,
				 !(status & MT6893_SENSING), 2, 200);
	if (ret)
		return ret;
	ret = mt6893_cmd(base, MT6893_READ(0));
	if (ret)
		return ret;
	udelay(5);
	*measured = readl(MT6893_RDATA0(base)) & GENMASK(23, 0);
	return mt6893_cmd(base, MT6893_WRITE(0x08, 0xf1));
}

static int mt6893_calibrate(struct mt6893_lvts *lv, int i)
{
	struct lvts_ctrl *tc = &lv->tc[i];
	void __iomem *base = tc->base;
	u32 ref = mt6893_count_rc(lv->words, i);
	u32 measured;
	int j, ret, refined = 0;

	ret = mt6893_cmd(base, MT6893_WRITE(0x0e, 0x00));
	if (ret)
		return ret;

	lvts_for_each_valid_sensor(j, tc) {
		int id = tc->sensors[j].dt_id;
		u32 r = lv->words[id] & GENMASK(23, 0);

		ret = mt6893_read_rck(base, j, &measured);
		if (ret)
			return ret;
		if (!mt6893_rck_valid(measured, ref)) {
			/* Factory RC is the vendor fallback for isolated outliers. */
			measured = ref;
			refined++;
		}
		tc->calibration[j] = mt6893_edata(measured, r);
	}
	ret = mt6893_cmd(base, MT6893_WRITE(0x0d, 0x10));
	if (ret)
		return ret;

	if (refined)
		dev_warn(lv->dev, "TC%d used factory RCK on %d sensors\n", i + 1, refined);
	/* No evidence that the front end ran if the entire controller failed. */
	if (refined == mt6893_map[i].count)
		return -ENODATA;

	return lvts_ctrl_calibrate(lv->dev, tc);
}

static int mt6893_connect(struct mt6893_lvts *lv, int i)
{
	struct lvts_ctrl *tc = &lv->tc[i];
	void __iomem *base = tc->base;
	int ret;
	u32 id;

	lvts_ctrl_set_enable(tc, true);
	if (!(readl(LVTS_CLKEN(base)) & BIT(0)))
		return -EIO;
	ret = mt6893_cmd(base, MT6893_WRITE(0xff, 0xff));
	if (ret)
		return ret;
	ret = mt6893_cmd(base, MT6893_ID_READ);
	if (ret)
		return ret;
	id = readl(LVTS_ID(base)) & 0xff;
	if (id != 0x81 + i) {
		dev_err(lv->dev, "unexpected TC%d ID %#x\n", i + 1, id);
		return -ENODEV;
	}
	return 0;
}

static int mt6893_configure(struct lvts_ctrl *tc)
{
	void __iomem *base = tc->base;
	int ret, j;

	lvts_for_each_valid_sensor(j, tc) {
		u32 readback = readl(LVTS_EDATA00(base) + 4 * j);

		if ((readback & GENMASK(20, 0)) != tc->calibration[j])
			return -EIO;
	}
	writel(0, LVTS_MONCTL0(base));
	writel(LVTS_TSSEL_CONF, LVTS_TSSEL(base));
	writel(LVTS_CALSCALE_CONF, LVTS_CALSCALE(base));
	ret = mt6893_cmd(base, MT6893_WRITE(0x06, 0xb8));
	if (ret)
		return ret;
	/* 12 * 256 clocks per unit, group/filter/sensor delays of one unit. */
	writel(BIT(20) | 12, LVTS_MONCTL1(base));
	writel(BIT(16) | 1, LVTS_MONCTL2(base));
	/* Drop the min/max of four samples, average the middle two. */
	writel(2 << 9 | 2 << 6 | 2 << 3 | 2, LVTS_MSRCTL0(base));

	return 0;
}

/* A31: clocks gated, no owner and no threshold programmed on either domain.
 * Never reset, mask or disable a controller left active by firmware.
 */
static bool mt6893_cold(void __iomem *base)
{
	return !readl(LVTS_CLKEN(base)) && !readl(LVTS_MONCTL0(base)) &&
	       !readl(LVTS_MONINT(base)) && !readl(LVTS_PROTCTL(base)) &&
	       !readl(LVTS_PROTTC(base)) && !readl(LVTS_MSRCTL1(base)) &&
	       !readl(LVTS_CONFIG(base)) && (readl(LVTS_ID(base)) & 0xff) == 0x98;
}

static void mt6893_stop(void *arg)
{
	struct mt6893_lvts *lv = arg;
	int i;

	guard(mutex)(&lv->lock);
	if (!lv->owned || lv->armed)
		return;

	for (i = 0; i < MT6893_NTCS; i++) {
		void __iomem *base = lv->tc[i].base;

		if (readl(LVTS_CLKEN(base)) & BIT(0))
			writel(0, LVTS_MONCTL0(base));
	}
	usleep_range(2000, 2200);
	for (i = 0; i < MT6893_NTCS; i++) {
		void __iomem *base = lv->tc[i].base;

		if (readl(LVTS_CLKEN(base)) & BIT(0)) {
			mt6893_cmd(base, MT6893_WRITE(0xff, 0xff));
			lvts_ctrl_set_enable(&lv->tc[i], false);
		}
	}
	/* Restore the original reset state for a later, calibrated probe. */
	for (i = 0; i < ARRAY_SIZE(lv->rst); i++)
		if (lvts_domain_reset(lv->dev, lv->rst[i]))
			dev_warn(lv->dev, "domain %d cleanup reset failed\n", i);
	lv->owned = false;
	lv->expires = 0;
	lv->valid = 0;
}

static void mt6893_lvts_shutdown(struct platform_device *pdev)
{
	if (is_mt6893_lvts(&pdev->dev))
		mt6893_stop(platform_get_drvdata(pdev));
}

static int mt6893_start(struct mt6893_lvts *lv)
{
	static const u32 analog[] = {
		MT6893_WRITE(0x03, 0x00), /* stop counting */
		MT6893_WRITE(0x04, 0x20), MT6893_WRITE(0x05, 0x00), /* 20 us */
		MT6893_WRITE(0x0a, 0xc4), MT6893_WRITE(0x0c, 0x7c),
		MT6893_WRITE(0x09, 0x8d), MT6893_WRITE(0x08, 0xf5),
		MT6893_WRITE(0x08, 0xfc), MT6893_WRITE(0x08, 0xf5),
		MT6893_WRITE(0x07, 0xa6),
	};
	struct device *dev = lv->dev;
	int i, j, ret;

	for (i = 0; i < MT6893_NTCS; i++) {
		if (!mt6893_cold(lv->tc[i].base))
			return dev_err_probe(dev, -EBUSY, "TC%d not cold\n", i + 1);
	}
	lv->owned = true;
	for (i = 0; i < ARRAY_SIZE(lv->rst); i++) {
		ret = lvts_domain_reset(dev, lv->rst[i]);
		if (ret)
			return dev_err_probe(dev, ret, "domain %d reset\n", i);
	}
	for (i = 0; i < MT6893_NTCS; i++) {
		ret = mt6893_connect(lv, i);
		if (ret)
			return dev_err_probe(dev, ret, "TC%d identification\n", i + 1);
	}
	for (i = 0; i < MT6893_NTCS; i++) {
		ret = mt6893_sequence(lv->tc[i].base, analog, ARRAY_SIZE(analog));
		if (ret)
			return dev_err_probe(dev, ret, "TC%d analog setup\n", i + 1);
	}
	for (i = 0; i < MT6893_NTCS; i++) {
		ret = mt6893_calibrate(lv, i);
		if (ret)
			return dev_err_probe(dev, ret, "TC%d RCK\n", i + 1);
	}
	for (i = 0; i < MT6893_NTCS; i++) {
		ret = mt6893_configure(&lv->tc[i]);
		if (ret)
			return dev_err_probe(dev, ret, "TC%d configuration\n", i + 1);
	}
	for (i = 0; i < MT6893_NTCS; i++) {
		struct lvts_ctrl *tc = &lv->tc[i];

		lvts_ctrl_monitor_enable(dev, tc, true);
	}
	for (i = 0; i < MT6893_NTCS; i++) {
		struct lvts_ctrl *tc = &lv->tc[i];

		lvts_for_each_valid_sensor(j, tc) {
			u32 raw;

			ret = readl_poll_timeout(tc->sensors[j].msr, raw,
						 (raw & BIT(16)) && (raw & 0xffff),
						 100, 100000);
			if (ret)
				return dev_err_probe(dev, ret, "TC%d/%d no sample (%#x)\n",
						     i + 1, j, raw);
		}
	}
	return 0;
}

/*
 * A successful MSR read can consume VALID until the next filtered sample.
 * The four-slot controllers take up to a few ms to complete a scan. Wait
 * for all seven controllers in parallel, with one deadline for the batch.
 * A completed batch belongs to all eighteen zones, including lvts-max.
 */
static void mt6893_refresh(struct mt6893_lvts *lv)
{
	u64 deadline = ktime_get_boottime_ns() + 10 * NSEC_PER_MSEC;
	u32 pending = GENMASK(MT6893_NTS, 1);
	int i, peak = INT_MIN;

	lv->valid = 0;
	lv->expires = 0;
	do {
		for (i = 1; i <= MT6893_NTS; i++) {
			u32 raw;
			int t;

			if (!(pending & BIT(i)))
				continue;
			raw = readl(lv->channel[i].msr);
			if (!(raw & BIT(16)) || !(raw & 0xffff))
				continue;
			t = lvts_raw_to_temp(raw, &mt6893_data);
			if (t < -40000)
				continue;
			lv->samples[i] = t;
			lv->valid |= BIT(i);
			pending &= ~BIT(i);
			peak = max(peak, t);
		}
		if (!pending || ktime_get_boottime_ns() >= deadline)
			break;
		usleep_range(100, 200);
	} while (pending);

	/* Never reuse a partial batch or conceal a real critical reading. */
	if (!pending)
		lv->expires = ktime_get_boottime_ns() + 4 * NSEC_PER_MSEC;
	else
		dev_warn_ratelimited(lv->dev, "missing LVTS channels %#x\n", pending);
	if (!pending || peak >= MT6893_TRIP_MC) {
		lv->samples[0] = peak;
		lv->valid |= BIT(0);
	}
}

static int mt6893_get_temp(struct thermal_zone_device *tz, int *temp)
{
	struct mt6893_channel *channel = thermal_zone_device_priv(tz);
	struct mt6893_lvts *lv = channel->lv;

	guard(mutex)(&lv->lock);
	if (!lv->owned)
		return -ENODEV;
	if (ktime_get_boottime_ns() >= lv->expires)
		mt6893_refresh(lv);
	if (!(lv->valid & BIT(channel->id)))
		return -EAGAIN;
	*temp = lv->samples[channel->id];
	return 0;
}

static const struct thermal_zone_device_ops mt6893_sensor_ops = {
	.get_temp = mt6893_get_temp,
};

static int mt6893_register_zones(struct mt6893_lvts *lv)
{
	struct device *dev = lv->dev;
	int i, j;

	lv->maximum = devm_thermal_of_zone_register(dev, 0, &lv->channel[0],
						    &mt6893_sensor_ops);
	if (IS_ERR(lv->maximum))
		return PTR_ERR(lv->maximum);
	for (i = 0; i < MT6893_NTCS; i++) {
		struct lvts_ctrl *tc = &lv->tc[i];

		lvts_for_each_valid_sensor(j, tc) {
			struct lvts_sensor *sensor = &tc->sensors[j];
			struct mt6893_channel *channel = &lv->channel[sensor->dt_id];

			sensor->tz = devm_thermal_of_zone_register(dev, sensor->dt_id,
								  channel, &mt6893_sensor_ops);
			if (IS_ERR(sensor->tz))
				return PTR_ERR(sensor->tz);
		}
	}
	return 0;
}

static irqreturn_t mt6893_irq(int irq, void *data)
{
	struct mt6893_lvts *lv = data;
	int i;
	bool hot = false;

	for (i = 0; i < MT6893_NTCS; i++) {
		void __iomem *base = lv->tc[i].base;

		if (readl(LVTS_MONINTSTS(base)) & BIT(31)) {
			writel(BIT(31), LVTS_MONINTSTS(base));
			hot = true;
		}
	}
	if (!hot)
		return IRQ_NONE;
	mutex_lock(&lv->lock);
	lv->expires = 0;
	mutex_unlock(&lv->lock);
	thermal_zone_device_update(lv->maximum, THERMAL_TRIP_VIOLATED);
	return IRQ_HANDLED;
}

/*
 * Explicit opt-in after a measurement-only boot. Nothing on this path
 * disables the RGU route or biases the raw value to mask a hot interrupt.
 * The cold-state check above requires no existing interrupt or trip.
 */
static int mt6893_arm(struct platform_device *pdev, struct mt6893_lvts *lv)
{
	struct device *dev = lv->dev;
	int i, ret, trip, peak;
	u32 raw;

	ret = thermal_zone_get_crit_temp(lv->maximum, &trip);
	if (ret || trip != MT6893_TRIP_MC)
		return -EINVAL;
	raw = lvts_temp_to_raw(trip, &mt6893_data);
	if (!raw || raw >= BIT(15))
		return -ERANGE;

	for (i = 0; i < ARRAY_SIZE(lv->rst); i++) {
		int irq = platform_get_irq(pdev, i);

		if (irq < 0)
			return irq;
		ret = devm_request_threaded_irq(dev, irq, NULL, mt6893_irq,
						IRQF_ONESHOT, dev_name(dev), lv);
		if (ret)
			return ret;
	}
	ret = mt6893_get_temp(lv->maximum, &peak);
	if (ret || peak >= trip)
		return -EBUSY;
	for (i = 0; i < MT6893_NTCS; i++) {
		void __iomem *base = lv->tc[i].base;

		if (readl(LVTS_PROTCTL(base)) || readl(LVTS_PROTTC(base)) ||
		    readl(LVTS_MONINT(base)) || (readl(LVTS_MONINTSTS(base)) & BIT(31)))
			return -EBUSY;
	}
	/* Keep the driver resident once stage-3 protection is programmed. */
	__module_get(THIS_MODULE);
	lv->armed = true;
	for (i = 0; i < MT6893_NTCS; i++) {
		void __iomem *base = lv->tc[i].base;
		u32 config = ((mt6893_map[i].dominant << 2) | 2) << 16;

		writel(config, LVTS_PROTCTL(base));
		writel(raw, LVTS_PROTTC(base));
		writel(BIT(31), LVTS_MONINT(base));
		if (readl(LVTS_PROTTC(base)) != raw ||
		    readl(LVTS_PROTCTL(base)) != config ||
		    readl(LVTS_MONINT(base)) != BIT(31)) {
			/* Do not unwind and gate clocks on an armed controller. */
			dev_crit(dev, "TC%d stage 3 readback error\n", i + 1);
			lv->arm_failed = true;
		}
	}
	if (!lv->arm_failed)
		dev_info(dev, "stage 3 verified on %d controllers at %d mC\n",
			 MT6893_NTCS, trip);
	return 0;
}

static int mt6893_lvts_probe(struct platform_device *pdev)
{
	static const resource_size_t phys[] = { 0x1100b000, 0x11278000 };
	struct device *dev = &pdev->dev;
	struct mt6893_lvts *lv;
	void __iomem *base[2];
	struct clk *clk;
	int i, j, ret, peak;

	if (!of_machine_is_compatible("oplus,ossi"))
		return -ENODEV;
	lv = devm_kzalloc(dev, sizeof(*lv), GFP_KERNEL);
	if (!lv)
		return -ENOMEM;
	lv->dev = dev;
	mutex_init(&lv->lock);
	lv->channel[0].lv = lv;
	ret = mt6893_read_calibration(lv);
	if (ret)
		return dev_err_probe(dev, ret, "invalid MT6893 thermal calibration\n");

	for (i = 0; i < ARRAY_SIZE(phys); i++) {
		struct resource *res = platform_get_resource(pdev, IORESOURCE_MEM, i);
		struct resource window;

		if (!res || res->start != phys[i] || resource_size(res) != SZ_4K)
			return -EINVAL;
		/* AP controllers occupy +0x000..0x3ff. EEMG owns +0xc00..0xfff.
		 * Keep the platform resource and the other LVTS bank intact.
		 */
		window = *res;
		if (!i)
			window.end = window.start + 0xbff;
		base[i] = devm_ioremap_resource(dev, &window);
		if (IS_ERR(base[i]))
			return PTR_ERR(base[i]);
		lv->rst[i] = devm_reset_control_get_exclusive_by_index(dev, i);
		if (IS_ERR(lv->rst[i]))
			return dev_err_probe(dev, PTR_ERR(lv->rst[i]), "reset %d\n", i);
	}
	for (i = 0; i < MT6893_NTCS; i++) {
		struct lvts_ctrl_data data = {
			.mode = LVTS_MSR_FILTERED_MODE,
			.valid_sensor_mask = GENMASK(mt6893_map[i].count - 1, 0),
		};
		struct lvts_ctrl *tc = &lv->tc[i];

		tc->base = i < 3 ? base[1] + 0x100 * i : base[0] + 0x100 * (i - 3);
		tc->mode = data.mode;
		tc->lvts_data = &mt6893_data;
		for (j = 0; j < mt6893_map[i].count; j++)
			data.lvts_sensor[j].dt_id = mt6893_map[i].first + j;

		ret = lvts_sensor_init(dev, tc, &data);
		if (ret)
			return ret;
		lvts_for_each_valid_sensor(j, tc) {
			unsigned int id = tc->sensors[j].dt_id;

			lv->channel[id].lv = lv;
			lv->channel[id].id = id;
			lv->channel[id].msr = tc->sensors[j].msr;
		}
	}

	clk = devm_clk_get_enabled(dev, "lvts_clk");
	if (IS_ERR(clk))
		return dev_err_probe(dev, PTR_ERR(clk), "LVTS gate\n");
	if (!__clk_is_enabled(clk))
		return -EIO;
	usleep_range(1000, 1500);

	platform_set_drvdata(pdev, lv);
	ret = devm_add_action_or_reset(dev, mt6893_stop, lv);
	if (ret)
		return ret;
	ret = mt6893_start(lv);
	if (ret)
		return ret;
	ret = mt6893_register_zones(lv);
	if (ret)
		return dev_err_probe(dev, ret, "thermal zones\n");
	ret = mt6893_get_temp(lv->maximum, &peak);
	if (ret)
		return dev_err_probe(dev, ret, "missing temperature\n");
	dev_info(dev, "%d sensors, max %d mC, stage 3 requested=%d\n",
		 MT6893_NTS, peak, arm_hw_protection);
	if (!arm_hw_protection)
		return 0;

	ret = mt6893_arm(pdev, lv);
	if (ret)
		dev_err(dev, "stage 3 unavailable (%d), SW thermal zones retained\n", ret);
	return 0;
}
