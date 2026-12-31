/* SPDX-License-Identifier: GPL-2.0-only */
#include <linux/of_platform.h>
/* PEYM00 LK writes four raw bytes "okay" after loading the SCP image.
 * The OF core rejects a nonterminated status. Accept this one exact
 * loader response, never an absent/disabled or already populated node.
 * Mirrors of_platform_device_create_pdata for a non-MSI platform device. */
static int scp_lk_device(void)
{
	struct device_node *np __free(device_node) =
		of_find_node_by_path("/soc/scp@10700000");
	struct platform_device *pdev, *soc;
	const char *status;
	int len, ret;

	if (!np || !of_machine_is_compatible("oplus,ossi") ||
	    !of_device_is_compatible(np, "mediatek,scp"))
		return -ENODEV;
	status = of_get_property(np, "status", &len);
	if (!status || (len != 4 && len != 5) || memcmp(status, "okay", len))
		return -ENODEV;
	if (len == 5 || of_node_test_and_set_flag(np, OF_POPULATED))
		return 0;

	soc = of_find_device_by_node(np->parent);
	pdev = of_device_alloc(np, NULL, soc ? &soc->dev : NULL);
	if (!pdev) {
		ret = -ENOMEM;
		goto out;
	}
	pdev->dev.coherent_dma_mask = DMA_BIT_MASK(32);
	if (!pdev->dev.dma_mask)
		pdev->dev.dma_mask = &pdev->dev.coherent_dma_mask;
	pdev->dev.bus = &platform_bus_type;
	pdev->name = dev_name(&pdev->dev);
	pdev->id = PLATFORM_DEVID_NONE;
	ret = device_add(&pdev->dev);
	if (ret)
		platform_device_put(pdev);
out:
	if (soc)
		put_device(&soc->dev);
	if (ret)
		of_node_clear_flag(np, OF_POPULATED);
	return ret;
}
