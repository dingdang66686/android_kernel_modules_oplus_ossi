#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Run with a native Linux compiler. No hardware or vendor checkout required.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
compile_run() {
    "${CC:-cc}" -std=gnu2x -O2 -Wall -Werror -I"$tmp" "$@" -o "$tmp/check"
    "$tmp/check"
}

# Exercise the current implementations, including static callbacks.
sed -n '/^static int check_cold_sram(/,/^}/p; /^static int hvfs_probe(/,/^}/p' \
    modules/cpu/controller.c > "$tmp/start.h"
for source in tests/cpu/test*.c; do
    compile_run -I modules/cpu "$source"
done

hub=modules/hub
sed -n '/^#include <linux\/blkdev.h>/,/^static int sensor_read_oplus_custom(/{
    /^static int sensor_read_oplus_custom(/!p
}' "$hub/oplus_sensor_devinfo/sensor_devinfo.c" > "$tmp/factory.h"
compile_run -I "$hub/offline" "$hub/offline/check.c"

# Ensure the host fixtures have not fallen behind the active drivers.
sed -n '/^#define OSSI_I2C_BUS/,/^static int ossi_spk_probe(/{
    /^static const struct regmap_config/,/^};/d
    /^static int ossi_spk_probe(/!p
}' modules/amp/ossi-speakers.c | cmp - modules/amp/amp-replay.inc
sed -n '/^#define USIP_EMP_IOC_MAGIC/,/^static int usip_mmap(/{
    /^static int usip_mmap(/!p
}' modules/usip/mtk-usip.c | cmp - modules/usip/usip-ioctl.inc
compile_run -Wno-unused-function -I modules/amp tests/audio/voice-amp-test.c
compile_run -I modules/usip tests/audio/voice-usip-test.c
