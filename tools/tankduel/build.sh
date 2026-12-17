#!/bin/sh -e
# Build tankduel.xdf: a self-booting 2HD disk (boot sector + game image).
# Needs a GNU cross toolchain for m68k (gcc + binutils) and python3, e.g. on
# Debian/Ubuntu:  apt-get install gcc-m68k-linux-gnu binutils-m68k-linux-gnu
# Override the tool prefix with PREFIX=... (Homebrew elf2x68k: PREFIX=m68k-xelf-).
cd "$(dirname "$0")"
PREFIX=${PREFIX:-m68k-linux-gnu-}
CFLAGS="-m68000 -Os -ffreestanding -fno-builtin -nostdlib -fno-pic -fomit-frame-pointer -Wall -Wextra -Wno-unused-parameter"

python3 mkgfx.py gfx.h

"${PREFIX}as" -m68000 -o boot.o boot.s
"${PREFIX}ld" -e 0 -Ttext=0x2000 -o boot.elf boot.o
"${PREFIX}objcopy" -O binary boot.elf boot.bin
size=$(wc -c < boot.bin)
[ "$size" -le 1024 ] || { echo "error: boot code is $size bytes (max 1024)" >&2; exit 1; }

"${PREFIX}as" -m68000 -o crt0.o crt0.s
"${PREFIX}gcc" $CFLAGS -c -o game.o game.c
"${PREFIX}gcc" $CFLAGS -c -o libc.o libc.c
"${PREFIX}ld" -z noexecstack --no-warn-rwx-segments -T link.ld -o game.elf crt0.o game.o libc.o
"${PREFIX}objcopy" -O binary -j .text -j .rodata -j .data game.elf game.bin
gsize=$(wc -c < game.bin)
[ "$gsize" -le 64512 ] || { echo "error: game is $gsize bytes (the loader reads 63 KiB)" >&2; exit 1; }

# XDF = raw 2HD image: 77 cylinders x 2 heads x 8 sectors x 1024 bytes
rm -f tankduel.xdf
dd if=/dev/zero of=tankduel.xdf bs=1024 count=1232 status=none
dd if=boot.bin of=tankduel.xdf conv=notrunc status=none
dd if=game.bin of=tankduel.xdf bs=1024 seek=1 conv=notrunc status=none
echo "tankduel.xdf ready (boot $size bytes, game $gsize bytes)"
