# Driver origins and licensing

Keep the file headers and their terms when changing or moving code. This is
a mixed-source kernel project. The [Apache text](LICENSES/Apache-2.0.txt) in the original
repository does not apply a new license to third-party drivers. Individual
SPDX identifiers, license grants and copyright notices continue to apply.

- [GPL version 2](LICENSES/GPL-2.0-only.txt) covers many of the driver files.
  The [Linux syscall exception](LICENSES/Linux-syscall-note.txt) accompanies
  files explicitly marked with it.
- [BSD 2-Clause](LICENSES/BSD-2-Clause.txt) appears in the MediaTek WLAN
  implementation, including files marked Copyright (c) 2021 MediaTek Inc.
- The BSD and syscall texts were taken from the pinned 4.19 tree under
  `LICENSES/preferred/BSD-2-Clause` and `LICENSES/exceptions/Linux-syscall-note`.
- A `MODULE_LICENSE` string is kernel metadata. Some vendor files, build
  rules, generated fragments and test fixtures carry no standalone license
  notice. Keep their origin and enclosing project terms available for review.
  No new blanket license is asserted for these files.

## Source map

The two checkouts in [sources.tsv](sources.tsv) are build inputs.
[imports.tsv](imports.tsv) records a source location for each imported Git
blob. When upstream trees contain identical files, a matching blob identifies
the bytes but does not establish original authorship.

| Area | Source and adaptation |
| --- | --- |
| PEYM00 platform | [MT6893 4.19 tree](https://github.com/wu17481748/android_kernel_mtk6893/tree/03e0d6e58f5c6326277169005bce08efa8741cd8) for the board power policy, SCP and IPI, MD1 and CCCI, camera sensors and audio paths |
| MediaTek and Oplus modules | [6.6 module tree](https://github.com/hzyry2046/android_kernel_modules_oplus_mt6893/tree/0e411d1852789e4f1c4f3b3f3e2d90410cfead18) for connectivity, display-related media components, fuel gauge, NFC, eSE and selected platform interfaces |
| TEE | Trustonic MobiCore driver sources from the two pinned trees, adapted to the ACK interfaces. See the individual Trustonic notices |
| GPU | [OPPO MT6993 r53p0](https://github.com/oppo-source/android_kernel_modules_and_devicetree_oppo_mt6993/tree/4d505a4292dab3176a45fec66dc85debc362e24c/vendor/mediatek/kernel_modules/gpu/gpu_mali/mali_avalon/r53p0/drivers/gpu/arm/midgard) with PEYM00 platform integration, kernel API changes and Job Manager timing from the MT6893 r49p1 tree. This is the kbase source only. The board uses the G77 Job Manager path |
| Linux interface adaptation | The companion kernel repository pins ACK in `ACK_REVISION`. PEYM00 board glue includes CPUHVFS, charger integration, audio routing, factory sensor access and the Recovery-only AUXADC registration |

## Extracted code and tables

Some integration files use parts of larger drivers. The following source
references preserve the connection to the original notices.

| Output | Origin |
| --- | --- |
| `modules/media/mdp/dispatch.h` and `events.h` | 6.6 `kernel/kernel_device_modules-6.6/drivers/misc/mediatek/mdp/{mdp_driver,mdp_event_common}.c`, GPL-2.0, Copyright (c) 2015 MediaTek Inc. |
| `modules/policy/board/meter-vendor.inc` | 4.19 `drivers/power/supply/mediatek/battery/{mtk_battery,mtk_battery_core}.c`, GPL-2.0, Copyright (c) 2021 MediaTek Inc. |
| `modules/policy/board/ossi-btb-ntc.h` | 4.19 `drivers/misc/mediatek/thermal/common/thermal_zones/oplus_ts_tempntc_s.c`, project 21061 voltage table, GPL-2.0-only, Copyright (C) 2018-2020 Oplus. All rights reserved. |
| `modules/policy/board/vendor-auth.inc` | 4.19 `drivers/power/oplus/v1/gauge_ic/oplus_optiga/oplus_optiga.c`, GPL version 2, Copyright (C) 2007 8D Technologies inc., Raphael Assenat, Copyright (C) 2008 Freescale Semiconductor, Inc. |
| `modules/usip/usip-ioctl.inc` | Excerpt from the adapted `modules/usip/mtk-usip.c`, GPL-2.0, Copyright (c) 2019 MediaTek Inc., Kai Chieh Chuang |
| `modules/usip/md-reserved.h` and `modules/amp/amp-replay.inc` | Board helpers from `modules/md/init.c` and `modules/amp/ossi-speakers.c` |
| `modules/conn/gen4m/os/linux/gl_init.c` | The built-in EEPROM defaults match the pinned MediaTek 6.6 source in `vendor/mediatek/kernel_modules/connectivity/wlan/core/gen4m` |

The charging operations and tracking sources under `drivers/power/oplus/v1`
and the conninfra build rules are reconstructed using the pinned sources
and the changes in [patches](patches). The CSF white-box validation file is
reconstructed as an r49p1 to r53p0 delta. It is unused on this G77 build.
The original kbase build rules include MediaTek-specific files without
separate SPDX lines, including `Kbuild-mtk-custom-env` and
`platform/mtk_platform_common/Kbuild`.

## Distribution boundary

The assembled output contains more than the contents of this repository.
In particular, vendor charger headers may contain firmware byte arrays.
These remain in the original upstream checkout and enter the assembled
tree through the pinned imports. A successful assembly or module build
does not establish redistribution permission for firmware, proprietary
userspace, board calibration or other vendor inputs. Review those separately.
Keep device-specific data, images, private keys and signed modules out of
this source repository.
