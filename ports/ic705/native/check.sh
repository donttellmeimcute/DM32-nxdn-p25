#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
cd "$(dirname "$0")/.."
o=$(realpath "$1")/src
make -s -j2 build/libdv.a
mkdir -p build/if
gcc -O2 -ffp-contract=off -fsingle-precision-constant -Wall -Wextra -ffunction-sections -fdata-sections \
  -Iinclude -Ithird_party/radiofoundry/core -Ithird_party/radiofoundry/hal -Ithird_party/dm32/src \
  -DCONFIG_AIR_AES=0 -DCONFIG_P25_DES=0 -DCONFIG_P25=1 -DCONFIG_YSF=1 -DCONFIG_NXDN=1 -DCONFIG_P25_TRUNK=1 -DCONFIG_NXDN_SCRAMBLER=0 \
  -I"$o/vocoder" -I"$o/dsp" native/{check,xe_codec,xe_tx}.c \
  "$o"/dsp/{armlink,filt,tx,keyer,fmath}.c \
  "$o"/vocoder/{ambe_enc,ambe_tables,ambe_dstar_tables,ambe_frame,ambe_parms,imbe_enc,imbe_ana,imbe_ana_tables,imbe_tables,imbe_frame,imbe_parms,vmath}.c \
  build/libdv.a -Wl,--gc-sections -lm -o build/if/check
cd build/if
./check
