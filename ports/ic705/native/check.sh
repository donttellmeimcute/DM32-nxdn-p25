#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
cd "$(dirname "$0")/.."
o=$(realpath "$1")/src
make -s -j2 build/libdv.a
mkdir -p build/if
sed -n '/^#define LINK_RING /,/^static uint32_t voc_ticks(void)/{ /^static uint32_t voc_ticks(void)/!p; }' "$o/app/voc_cmd.c" >build/if/routing.inc
sed -n '/^static int xe_lab_selected(void)/,/^}/p' "$o/app/main.c" >>build/if/routing.inc
sed -n '/^const char \*menu_ui_tx_missing(int mode)/,/^}/p' "$o/app/menu_ui.c" >>build/if/routing.inc
sed -n '/^    static uint32_t lab_since;/,/^    if (ptt == 1 .*want < 0 .*!radio_tx.on) {/{ /want < 0/!p; }' "$o/drivers/radio.c" >build/if/lab.inc
sed -n '/^static int xe_adc,/,/^}/p' "$o/dsp/main.c" >build/if/stamp.inc
ccflags=(-O2)
if [ "${SANITIZE:-0}" = 1 ]; then
    ccflags=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie)
    export UBSAN_OPTIONS=halt_on_error=1
fi
gcc "${ccflags[@]}" -ffp-contract=off -fsingle-precision-constant -Wall -Wextra -ffunction-sections -fdata-sections \
  -Iinclude -Ithird_party/radiofoundry/core -Ithird_party/radiofoundry/hal -Ithird_party/dm32/src \
  -DCONFIG_AIR_AES=0 -DCONFIG_P25_DES=0 -DCONFIG_P25=1 -DCONFIG_YSF=1 -DCONFIG_NXDN=1 -DCONFIG_P25_TRUNK=1 -DCONFIG_NXDN_SCRAMBLER=0 \
  -I"$o/vocoder" -I"$o/dsp" -I"$o/drivers" -I"$o/rtos" -I"$o/modes" -Ibuild/if native/{check,xe_codec,xe_tx,xe_trunk,trunk_test,lcch_test,slot_test,route_test}.c \
  "$o"/dsp/{armlink,filt,tx,keyer,fmath}.c \
  "$o"/vocoder/{ambe_enc,ambe_tables,ambe_dstar_tables,ambe_frame,ambe_parms,imbe_enc,imbe_ana,imbe_ana_tables,imbe_tables,imbe_frame,imbe_parms,vmath}.c \
  build/libdv.a -Wl,--gc-sections -lm -o build/if/check
cd build/if
./check
