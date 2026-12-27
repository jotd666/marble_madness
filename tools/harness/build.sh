#!/bin/sh
# builds the patch layer + harness OSD for gsim (host.bin at 0x01000000, host.sym)
set -e
cd "$(dirname "$0")"
SRC=$(cd ../../src && pwd)
AS="m68k-linux-gnu-as -m68020 --register-prefix-optional -I$SRC"
$AS harness_osd.68k -o harness_osd.o
$AS $SRC/marble.68k -o g_game.o
m68k-linux-gnu-ld -T link.ld harness_osd.o g_game.o -o host.elf 2>&1 | grep -v RWX || true
m68k-linux-gnu-objcopy -O binary host.elf host.bin
m68k-linux-gnu-nm host.elf > host.sym
