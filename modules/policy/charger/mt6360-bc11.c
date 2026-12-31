// SPDX-License-Identifier: GPL-2.0-only
/* MT6893 v1 u2_phy_instance_set_mode_ext for A232's built-in TPHY.
 * Do not use phy_set_mode_ext here: its mainline implementation ignores
 * BC11 submodes and rewrites the USB role instead. Keep the TPHY provider
 * in charge of the USB role, power, clock and PHY object lifetime.
 */
#include <linux/device.h>
#include <linux/io.h>
#include <linux/of_address.h>
#include <linux/phy/phy.h>
#include "mt6360-bc11-regs.h"

struct ossi_bc11 {
	struct phy *phy;
	void __iomem *acr6;
};

struct ossi_bc11 *ossi_bc11_get(struct device *dev)
{
	struct ossi_bc11 *bc;
	struct resource res;
	struct device_node *node;
	int ret;
	const unsigned int offset = SSUSB_SIFSLV_V2_U2PHY_COM + U3P_USBPHYACR6;

	if (!of_machine_is_compatible("oplus,21061"))
		return ERR_PTR(-ENODEV);
	bc = devm_kzalloc(dev, sizeof(*bc), GFP_KERNEL);
	if (!bc)
		return ERR_PTR(-ENOMEM);
	bc->phy = devm_phy_get(dev, "usb2-phy");
	if (IS_ERR(bc->phy))
		return ERR_CAST(bc->phy);
	node = bc->phy->dev.of_node;
	if (!node || !of_device_is_compatible(bc->phy->dev.parent->of_node,
					      "mediatek,generic-tphy-v2"))
		return ERR_PTR(-ENODEV);
	ret = of_address_to_resource(node, 0, &res);
	if (ret)
		return ERR_PTR(ret);
	if (res.start != 0x11e40000 || resource_size(&res) < offset + sizeof(u32))
		return ERR_PTR(-EINVAL);
	bc->acr6 = devm_ioremap(dev, res.start + offset, sizeof(u32));
	if (!bc->acr6)
		return ERR_PTR(-ENOMEM);
	return bc;
}

int ossi_bc11_switch(struct ossi_bc11 *bc, bool to_charger)
{
	struct phy *phy = bc->phy;
	u32 tmp;

	/* Same exclusion as phy_set_mode_ext, phy_init and phy_power_off.
	 * u2_phy_instance_init already clears BC11 before the first use.
	 */
	guard(mutex)(&phy->mutex);
	if (!phy->init_count || !phy->power_count)
		return to_charger ? -EAGAIN : 0;
	tmp = readl(bc->acr6);
	if (to_charger)
		tmp |= PA6_RG_U2_BC11_SW_EN;
	else
		tmp &= ~PA6_RG_U2_BC11_SW_EN;
	writel(tmp, bc->acr6);
	return !!(readl(bc->acr6) & PA6_RG_U2_BC11_SW_EN) == to_charger ? 0 : -EIO;
}
