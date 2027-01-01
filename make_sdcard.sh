#!/bin/sh
# Optional, for emulators: put ff7.dat on a FAT32 image, sdcard.img (needs mtools).
# On real hardware just copy ff7.dat to the root of the flashcart's SD card.
set -e
cd "$(dirname "$0")"
DAT=${1:-ff7.dat}
SIZE=$(( $(wc -c < "$DAT") / 1048576 + 128 ))
rm -f sdcard.img
dd if=/dev/zero of=sdcard.img bs=1048576 count=0 seek="$SIZE" 2>/dev/null
mformat -i sdcard.img -F -v FF7SD ::
mcopy -i sdcard.img "$DAT" ::/ff7.dat
echo "wrote sdcard.img"
