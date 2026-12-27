#!/bin/sh
# builds the Amiga program as an ELF for amigasim (same sources as the real build)
# ASFLAGS="--defsym RELEASE=1" ./build_amiga.sh
set -e
cd "$(dirname "$0")"
SRC=$(cd ../../src && pwd)
AS="m68k-linux-gnu-as -m68020 --register-prefix-optional --defsym __amiga__=1 --defsym ELF_TEST=1 -I$SRC -I$SRC/amiga -I$SRC/amiga/mit_includes $ASFLAGS"
[ -n "$CHIP_ONLY" ] && AS="$AS --defsym CONFIG_CD32=1"
$AS $SRC/amiga/amiga.68k -o a_amiga.o
$AS $SRC/marble.68k -o a_game.o
if [ -n "$CHIP_ONLY" ]; then
# everything in chip memory (amigasim: CHIP_ONLY=1 too)
m68k-linux-gnu-ld -T link_amiga_chip.ld -e _user a_amiga.o a_game.o -o amiga.elf 2>&1 | grep -v RWX || true
m68k-linux-gnu-objcopy -O binary --only-section=.text --only-section=.data --only-section=.datachip amiga.elf achip.bin
: > afast.bin
else
m68k-linux-gnu-ld -T link_amiga.ld -e _user a_amiga.o a_game.o -o amiga.elf 2>&1 | grep -v RWX || true
m68k-linux-gnu-objcopy -O binary --only-section=.text --only-section=.data amiga.elf afast.bin
m68k-linux-gnu-objcopy -O binary --only-section=.datachip amiga.elf achip.bin
fi
m68k-linux-gnu-nm amiga.elf > amiga.sym
m68k-linux-gnu-size -A amiga.elf | grep -v "^\.debug"
