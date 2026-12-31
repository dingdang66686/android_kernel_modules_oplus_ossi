// SPDX-License-Identifier: GPL-2.0-only
/* PEYM00 LK boot tags, Oplus CDT and MTU3 integration for the v1 charger. */
#include <linux/device.h>
#include <linux/of_platform.h>
#include <linux/unaligned.h>
#include <linux/usb/gadget.h>
#include <mt-plat/mtk_boot_common.h>
#include <mt-plat/mtk_boot_reason.h>

enum boot_mode_t get_boot_mode(void)
{
	const u8 *tag;
	int len;

	/* mtk_boot_common.c: little-endian LK tag, not an OF integer array. */
	tag = of_get_property(of_chosen, "atag,boot", &len);
	if (!tag || len < 3 * sizeof(u32))
		return UNKNOWN_BOOT;
	return get_unaligned_le32(tag + 2 * sizeof(u32));
}

enum boot_reason_t get_boot_reason(void)
{
	const char *args, *reason;

	if (of_property_read_string(of_chosen, "bootargs", &args))
		return BR_UNKNOWN;
	reason = strstr(args, "boot_reason=");
	if (!reason)
		return BR_UNKNOWN;
	reason += strlen("boot_reason=");
	if (*reason < '0' || *reason > '9' || (reason[1] && reason[1] != ' '))
		return BR_UNKNOWN;
	return *reason - '0';
}

bool is_meta_mode(void)
{
	return get_boot_mode() == META_BOOT;
}

static u32 ossi_project_id(const char *property, u32 fallback)
{
	struct device_node *np = of_find_node_by_path("/odm/oplus_project");
	u32 value;
	int ret;

	ret = of_property_read_u32(np, property, &value);
	of_node_put(np);
	return ret ? fallback : value;
}

unsigned int get_project(void)
{
	return ossi_project_id("nProject", of_machine_is_compatible("oplus,21061") ? 21061 : 0);
}

unsigned int get_PCB_Version(void)
{
	return ossi_project_id("nPCB", 0);
}

unsigned int get_eng_version(void)
{
	/* A missing CDT must never select an engineering or ageing mode. */
	return ossi_project_id("eng_version", 0);
}

bool mt_usb_is_device(void)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, "mediatek,mtu3");
	bool peripheral = np && of_device_is_available(np) &&
		!of_property_match_string(np, "dr_mode", "peripheral");

	of_node_put(np);
	return peripheral;
}

/* The PEYM00 peripheral-only port has no wired VBUS sense. Its MTU3
 * driver supplies VBUS_VALID while active. Let the UDC core handle the
 * pull-up according to the vendor type detector's USB data decision.
 */
static int ossi_gadget_visit(struct device *dev, void *state)
{
	if (!dev->bus || strcmp(dev->bus->name, "gadget"))
		return 0;
	if (!state) {
		bool ready;

		if (!device_trylock(dev))
			return 0;
		ready = device_is_bound(dev);
		device_unlock(dev);
		return ready;
	}
	usb_udc_vbus_handler(dev_to_usb_gadget(dev), *(bool *)state);
	return 1;
}

static bool ossi_mtu3_gadget(bool *state)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, "mediatek,mtu3");
	struct platform_device *pdev = of_find_device_by_node(np);
	bool ready = false;

	of_node_put(np);
	if (!pdev)
		return false;
	/* Serialize with MTU3 probe/remove and pin the gadget during callback. */
	device_lock(&pdev->dev);
	if (device_is_bound(&pdev->dev))
		ready = device_for_each_child(&pdev->dev, state, ossi_gadget_visit) > 0;
	device_unlock(&pdev->dev);
	put_device(&pdev->dev);
	return ready;
}

bool ossi_usb_gadget_ready(void)
{
	return ossi_mtu3_gadget(NULL);
}

void mt_usb_connect_v1(void)
{
	bool connected = true;

	ossi_mtu3_gadget(&connected);
}

void mt_usb_disconnect_v1(void)
{
	bool connected = false;

	ossi_mtu3_gadget(&connected);
}
