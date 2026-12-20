#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 lyra XE1POC
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
out=$root/build/native
op=$out/Open705
rev=a9b80a5eb22f65484c6c4268a530a56f22c5bbda
mkdir -p "$out"
if [ ! -d "$op/.git" ]; then
    git init -q "$op"
    git -C "$op" remote add origin https://github.com/va3bpf/Open705.git
    git -C "$op" fetch --depth=1 origin "$rev"
    git -C "$op" checkout -q --detach "$rev"
fi
test "$(git -C "$op" rev-parse HEAD)" = "$rev"
if ! git -C "$op" apply --reverse --check "$root/native/open705.patch" 2>/dev/null; then
    git -C "$op" apply "$root/native/open705.patch"
fi
cp native/xe_{codec.c,tx.h,trunk.h} "$op/src/app/"
cp native/xe_slot.h "$op/src/app/"
cp native/xe_slot.h "$op/src/dsp/"
bash native/check.sh "$op"
make -s build/p2-relay
python3 native/verify_if.py
# The ICAP library is hard-float. Open705 uses AAPCS base (softfp).
# Recompile separately and keep the Open705 and RadioFoundry names apart.
defs="-Dimbe_dec_init=rf_imbe_dec_init -Dimbe_dec_frame=rf_imbe_dec_frame -Dimbe_enc_init=rf_imbe_enc_init -Dimbe_enc_frame=rf_imbe_enc_frame -Dnxdn_rx_init=rf_nxdn_rx_init -Dp25_rx_init=rf_p25_rx_init -Dysf_rx_init=rf_ysf_rx_init"
sed 's@build/arm/@build/native/arm/@g; s@^CODE :=@CODE := native/xe_tx.c native/xe_trunk.c @' Makefile > "$out/arm.mk"
make -s -f "$out/arm.mk" -j2 build/native/arm/libdv.a \
    ARMFLAGS="-mcpu=cortex-a9 -marm -mfloat-abi=soft -ffreestanding -mno-unaligned-access -fno-tree-loop-distribute-patterns $defs"
cd "$op"
python3 tools/sharc/build_dsp.py
python3 - <<'PY'
from pathlib import Path
import zlib
d=Path('src/build/dsp/DSPPROG.BIN').read_bytes()
assert 0<len(d)<=256*1024
Path('src/app/xe_pair.h').write_text(f'#define XE_SIZE {len(d)}u\n#define XE_CRC 0x{zlib.crc32(d):08X}u\n')
PY
make -s -j2 -C src XE_LIB="$out/arm/libdv.a" all
make -s -C src test
arm-none-eabi-size src/build/app/APP.elf src/build/BOOT.elf
arm-none-eabi-nm src/build/app/APP.elf > "$out/arm-symbols.txt"
for symbol in xe_net_input xe_net_tick p25_follow_unit xe_start xe_tick xe_encode p2_uplink_slot dv_begin dv_dmr_build play_xe_put; do
    grep -E " [Tt] $symbol$" "$out/arm-symbols.txt"
done
dest=$out/package
mkdir -p "$dest/IC-705" "$dest/licenses"
cp src/build/{BOOT.BIN,app/APP.BIN,dsp/DSPPROG.BIN} "$dest/IC-705/"
cp src/app/xe_pair.h "$dest/"
cp LICENSE "$dest/licenses/Open705.txt"
cp NOTICE.md "$dest/licenses/"
cp tools/fonts/OFL-*.txt "$dest/licenses/"
cp src/third_party/FreeRTOS-Kernel/LICENSE.md "$dest/licenses/FreeRTOS.md"
cp src/third_party/lvgl/LICENCE.txt "$dest/licenses/LVGL.txt"
cp "$root/native/README.md" "$dest/"
# Complete corresponding sources for the modified embedded targets, including
# outside libraries as built. No Icom DAT, stock bitstream or patched loader.
tar --exclude=.git --exclude=build -czf "$dest/Open705-src.tar.gz" src tools/sharc tools/mkboot.py LICENSE NOTICE.md
cd "$root"
python3 tools/package.py
cp build/package/source.zip "$dest/XE1POC-src.zip"
cp LICENSE "$dest/licenses/GPL.txt"
cp third_party/dm32/LICENSE "$dest/licenses/DM32.txt"
cp third_party/radiofoundry/{LICENSE,AUTHORS,CONTRIBUTORS,LICENSES/ISC.txt} "$dest/licenses/"
cd "$dest"
sha256sum IC-705/* *.zip *.gz xe_pair.h > SHA256SUMS
