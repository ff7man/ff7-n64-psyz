#!/bin/sh
# Build ff7_slim.z64 (the game code; the data is read from sd:/ff7.dat) and,
# if dat_root/ exists (extract_discs.py + build_discs.py), pack ff7.dat.
# Needs N64_INST (libdragon preview toolchain), cmake, ninja and a host C compiler.
# Run prepare_disc_files.py first (needs your disc 1 image).
set -e
cd "$(dirname "$0")"
ROOT=$PWD
N64_INST=${N64_INST:-$ROOT/n64_inst}
export N64_INST PATH="$N64_INST/bin:$PATH"

cc -O2 -o fix_scratchpad fix_scratchpad.c
cc -O2 -o str_host ff7-decomp/tools/str.c

cmake -S ff7-decomp -B build_ff7_n64 -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ROOT/ff7-decomp/tools/psyz/psyz/cmake/n64.cmake" \
    -DN64=ON -DN64_INST="$N64_INST" -DFF7_STR_HOST="$ROOT/str_host"
ninja -C build_ff7_n64 ff7

cd build_ff7_n64
cp ff7 ff7.elf.stripped
# the minigame overlays (ff7_n64.ld) go into the ROM filesystem
mkdir -p slim_root/ovl
for o in highway chocobo snobo snobo2 condor jet submar; do
    mips64-elf-objcopy -O binary --only-section=.ovl_$o ff7 slim_root/ovl/$o.ovl
    mips64-elf-objcopy --remove-section=.ovl_$o --remove-section=.ovl_${o}_bss ff7.elf.stripped
done
mips64-elf-strip -s ff7.elf.stripped
n64elfcompress -o . -c 1 ff7.elf.stripped
echo "game data is in sd:/ff7.dat" > slim_root/README
mkdfs slim.dfs slim_root > /dev/null
n64tool --toc --title "FINAL FANTASY VII" --output ../ff7_slim.z64 --align 256 ff7.elf.stripped slim.dfs
cd ..
if [ -d dat_root ]; then python3 pack_dat.py dat_root ff7.dat; fi
