/* SPDX-License-Identifier: GPL-2.0-only */
/* The ossi MFD reserves the charger IRQ for the v1 driver. Do not request
 * the same line through a second controller or rebind the I2C device. */
#include "mt6360-domain.h"

static void mt6360_domain_release(void *data)
{
	struct mt6360_pmu_info *mpi = data;
	int i;

	for (i = 0; i < ARRAY_SIZE(mt6360_pmu_chg_irq_desc); i++) {
		unsigned int virq = irq_find_mapping(mpi->irq_domain, i);

		if (virq)
			irq_dispose_mapping(virq);
	}
	irq_domain_remove(mpi->irq_domain);
}

static int mt6360_pmu_chg_irq_register(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mt6360_pmu_chg_info *mpci = platform_get_drvdata(pdev);
	struct mt6360_pmu_info *mpi = mpci->mpi;
	int ret, i, irq;

	BUILD_BUG_ON(sizeof(mpi->cache_irq_masks) != MT6360_PMU_IRQ_REGNUM);
	mpi->irq = to_i2c_client(dev->parent)->irq;
	if (mpi->irq <= 0)
		return -ENXIO;
	ret = mt6360_pmu_irq_maskall(mpi);
	if (ret)
		return ret;
	mpi->irq_domain = irq_domain_create_linear(dev_fwnode(dev->parent),
						 MT6360_PMU_IRQEVT_MAX,
						 &mt6360_pmu_irq_domain_ops, mpi);
	if (!mpi->irq_domain)
		return -ENOMEM;
	ret = devm_add_action_or_reset(dev, mt6360_domain_release, mpi);
	if (ret)
		return ret;
	for (i = 0; i < ARRAY_SIZE(mt6360_pmu_chg_irq_desc); ++i) {
		struct mt6360_pmu_irq_desc *d = &mt6360_pmu_chg_irq_desc[i];

		if (!d->name)
			continue;
		irq = irq_create_mapping(mpi->irq_domain, i);
		if (!irq)
			return -EINVAL;
		ret = devm_request_threaded_irq(dev, irq, NULL, d->irq_handler,
						IRQF_ONESHOT, d->name, mpci);
		if (ret)
			return dev_err_probe(dev, ret, "%s irq failed\n", d->name);
		d->irq = irq;
	}
	/* Publish only after every nested handler has a valid IRQ. */
	oplusmpci = mpci;
	ret = devm_request_threaded_irq(dev, mpi->irq, NULL, mt6360_pmu_irq_handler,
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT, dev_name(dev), mpi);
	if (ret)
		oplusmpci = NULL;
	return ret;
}

static void mt6360_stop_workers(struct mt6360_pmu_chg_info *mpci)
{
	int i;

	/* Parent also calls the VOOC hooks before dispatching nested IRQs. */
	if (oplusmpci == mpci)
		devm_free_irq(mpci->dev, mpci->mpi->irq, mpci->mpi);
	for (i = 0; i < ARRAY_SIZE(mt6360_pmu_chg_irq_desc); ++i) {
		struct mt6360_pmu_irq_desc *d = &mt6360_pmu_chg_irq_desc[i];

		if (d->irq > 0)
			disable_irq(d->irq);
	}
	if (!IS_ERR_OR_NULL(mpci->mivr_task))
		kthread_stop(mpci->mivr_task);
	for (i = 0; i < ARRAY_SIZE(mt6360_pmu_chg_irq_desc); ++i)
		mt6360_pmu_chg_irq_desc[i].irq = -1;
	cancel_delayed_work_sync(&mpci->hvdcp_work);
	cancel_delayed_work_sync(&mpci->hvdcp_result_check_work);
	if (mpci->pe_wq)
		destroy_workqueue(mpci->pe_wq);
	if (mpci->psy)
		power_supply_put(mpci->psy);
	device_init_wakeup(mpci->dev, false);
}
