// SPDX-License-Identifier: GPL-2.0-only
/* The PEYM00 board uses MT6360 CHRDET_EXT, including while the primary is asleep. */
#include "oplus_chg_module.h"
#include "oplus_charger.h"

bool oplus_get_wired_chg_present(void)
{
	return mt6360_get_vbus_rising() > 0;
}
