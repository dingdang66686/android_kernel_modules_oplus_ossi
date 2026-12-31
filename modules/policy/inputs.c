// SPDX-License-Identifier: GPL-2.0-only
/* Kept in init order by the vendor oplus_chg_module.lds section. */
#include "oplus_chg_module.h"
#include <tcpm.h>
int charger_class_init(void);
void charger_class_exit(void);
int mt6360_pmu_chg_init(void);
void mt6360_pmu_chg_exit(void);
oplus_chg_module_register(charger_class);
oplus_chg_module_register(mt6360_pmu_chg);
oplus_chg_module_register(ossi_vendor_tcpc);
