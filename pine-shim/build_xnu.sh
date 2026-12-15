#!/bin/bash
# Build the pine XNU recovery boot image:
#   ./build_xnu.sh <path/to/kernel.development.a5xelte> [cmdline]
set -euo pipefail
cd "$(dirname "$0")"
KERNEL="${1:?usage: build_xnu.sh <kernel> [cmdline]}"
CMDLINE="${2:-debug=0xc serial=3 cpus=1 keepsyms=1 -enable_kprintf_spam -noprogress rd=emmcroot0 emmcroot=userdata emmcwrite=1 rootrw=1 unentitled_ios_sim_launch=1 ignition_level=1 wdt_test=no_user_checkin launchd_unsecure_cache=1 wdt=-1 a5fb_noconsole=1}"

LLVM=/opt/homebrew/opt/llvm/bin
CC="$LLVM/clang --target=aarch64-none-elf"
CFLAGS="-O2 -ffreestanding -nostdlib -fno-pic -mgeneral-regs-only -mstrict-align -fno-stack-protector -Wall -Wextra"
mkdir -p out

$CC $CFLAGS -c start.S -o out/start.o
$CC $CFLAGS -c xnu_shim.c -o out/xnu_shim.o
abs=$($LLVM/llvm-readelf -r out/xnu_shim.o | grep -c ABS64 || true)
[ "$abs" = 0 ] || { echo "error: $abs ABS64 relocations" >&2; exit 1; }
/opt/homebrew/bin/ld.lld -T shim.ld --build-id=none -N out/start.o out/xnu_shim.o -o out/xnu_shim.elf
$LLVM/llvm-objcopy -O binary out/xnu_shim.elf out/Image
size=$((16#$($LLVM/llvm-nm out/xnu_shim.elf | awk '$3=="_end"{print $1}')))
python3 -c "f=open('out/Image','r+b');f.truncate($size)"
gzip -9 -n -c out/Image > out/Image.gz
cat out/Image.gz ../hw/boot_unpacked/appended0.dtb ../hw/boot_unpacked/appended1.dtb > out/Image-dtb

python3 ../repo/tools/mkadt_pine.py out/pine.adt
python3 ../repo/tools/mkpayload.py "$KERNEL" out/pine.adt out/payload.bin --cmdline "$CMDLINE"
python3 pack_lz4.py out/payload.bin out/payload.lz4
python3 mkboot_v1.py out/Image-dtb out/payload.lz4 out/pine-xnu-recovery.img
ls -lh out/payload.bin out/payload.lz4 out/pine-xnu-recovery.img
