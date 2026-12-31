// SPDX-License-Identifier: GPL-2.0
/* Standalone build of the modem's ADC provider for the recovery ramdisk.
 * Compile as its own translation unit so Kbuild emits a single module name
 * for MODULE_DEVICE_TABLE in each build. */
#include "mt6577_auxadc.c"

module_init(mt6577_auxadc_init);
MODULE_DESCRIPTION("MT6768 AUXADC provider for PEYM00 recovery");
MODULE_LICENSE("GPL");
