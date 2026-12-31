// SPDX-License-Identifier: GPL-2.0-only
/* Register the last listener before enabling Type-C events. */
#include "oplus_chg_module.h"
#include <tcpm.h>

int ossi_board_init(void);
void ossi_board_exit(void);

static int ossi_platform_init(void)
{
	int ret = ossi_board_init();

	if (ret)
		return ret;
	ret = ossi_vendor_tcpc_start();
	if (ret)
		ossi_board_exit();
	return ret;
}

static void ossi_platform_exit(void)
{
	ossi_board_exit();
}

oplus_chg_module_register(ossi_platform);
