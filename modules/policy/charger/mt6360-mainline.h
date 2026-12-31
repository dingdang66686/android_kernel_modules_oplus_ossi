/* SPDX-License-Identifier: GPL-2.0-only */
/* Use the existing MT6360 parent. PMU is its fourth register bank. */
#include <linux/i2c.h>
#include <linux/irq.h>
#include <linux/regmap.h>
#include <linux/of.h>
#include <linux/mutex.h>
#include <linux/interrupt.h>

struct mt6360_pmu_info {
	struct device *dev;
	int irq;
	struct irq_domain *irq_domain;
	u8 cache_irq_masks[16];
	struct regmap *map;
	struct mutex io_lock;
	u8 chip_rev;
};

#define PMU_BASE 0x300
static int mt6360_pmu_reg_read(struct mt6360_pmu_info *mpi, u8 addr)
{
	unsigned int value;
	int ret;

	guard(mutex)(&mpi->io_lock);
	ret = regmap_read(mpi->map, PMU_BASE + addr, &value);

	return ret ? ret : (int)value;
}

static int mt6360_pmu_reg_write(struct mt6360_pmu_info *mpi, u8 addr, u8 data)
{
	guard(mutex)(&mpi->io_lock);
	return regmap_write(mpi->map, PMU_BASE + addr, data);
}

static int mt6360_pmu_reg_update_bits(struct mt6360_pmu_info *mpi, u8 addr,
				      u8 mask, u8 data)
{
	guard(mutex)(&mpi->io_lock);
	return regmap_update_bits(mpi->map, PMU_BASE + addr, mask, data);
}

static int mt6360_pmu_reg_block_read(struct mt6360_pmu_info *mpi,
				     u8 addr, u8 len, u8 *dst)
{
	guard(mutex)(&mpi->io_lock);
	return regmap_bulk_read(mpi->map, PMU_BASE + addr, dst, len);
}

static int mt6360_pmu_reg_block_write(struct mt6360_pmu_info *mpi,
				      u8 addr, u8 len, const u8 *src)
{
	guard(mutex)(&mpi->io_lock);
	return regmap_bulk_write(mpi->map, PMU_BASE + addr, src, len);
}

static void mt6360_clear_pdata(void *data)
{
	struct device *dev = data;

	dev->platform_data = NULL;
}

static int mt6360_bind_parent(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np;
	int ret;

	if (!of_machine_is_compatible("oplus,21061") ||
	    !dev->parent || !dev->parent->of_node)
		return -ENODEV;
	np = of_get_child_by_name(dev->parent->of_node, "chg");
	if (!np || !of_device_is_available(np) ||
	    !of_device_is_compatible(np, "mediatek,mt6360-chg") ||
	    (dev->of_node && dev->of_node != np)) {
		of_node_put(np);
		return -ENODEV;
	}
	ret = dev->of_node ? 0 : device_add_of_node(dev, np);
	of_node_put(np);
	return ret;
}

static struct mt6360_pmu_info *mt6360_get_parent(struct device *dev)
{
	struct mt6360_pmu_info *mpi;
	int id;

	mpi = devm_kzalloc(dev, sizeof(*mpi), GFP_KERNEL);
	if (!mpi)
		return ERR_PTR(-ENOMEM);
	mpi->dev = dev;
	mpi->map = dev_get_regmap(dev->parent, NULL);
	if (!mpi->map)
		return ERR_PTR(-ENODEV);
	mutex_init(&mpi->io_lock);
	id = mt6360_pmu_reg_read(mpi, 0);
	if (id < 0 || (id & 0xf0) != 0x50)
		return ERR_PTR(id < 0 ? id : -ENODEV);
	mpi->chip_rev = id & 0xf;
	return mpi;
}

/* v1 reports (105 * raw - 8000) / 100. The mainline offset is applied
 * before scaling, so use raw for TJ and preserve vendor integer rounding. */
static int mt6360_read_tj(struct iio_channel *channel, int *temp)
{
	int raw, ret = iio_read_channel_raw(channel, &raw);

	if (ret < 0)
		return ret;
	*temp = (105 * raw - 8000) / 100;
	return 0;
}
