#!/bin/sh
# build.sh [LINUX_TREE]: the init, the kernel (zImage, XZ) and the device tree -> out/zImage, out/wup-gamepad.dtb
# Needs clang, ld.lld, llvm-objcopy etc. (LLVM=1), make, flex, bison, bc, xz.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
T=${1:-$HERE/linux}
OUT=$HERE/out; mkdir -p "$OUT"
[ -d "$T" ] || git clone --depth 1 --branch v6.12 https://github.com/torvalds/linux.git "$T"
"$HERE/apply.sh" "$T"
# the init
clang --target=armv5te-none-eabi -marm -mfloat-abi=soft -Os -ffreestanding -fno-builtin -nostdlib -static -fuse-ld=lld \
      -Wl,-e,_start -Wl,--gc-sections -Wl,-z,norelro -o "$OUT/init" "$HERE/init/init.c"
llvm-strip "$OUT/init" 2>/dev/null || true
sed "s|@INIT@|$OUT/init|" "$HERE/init/initramfs.list" > "$OUT/initramfs.list"
cd "$T"
K="ARCH=arm LLVM=1 CROSS_COMPILE=arm-linux-gnueabi-"
# everything off except what the fragment (and the defaults nothing can turn off) says: olddefconfig would turn on
# every symbol that became visible, a megabyte of drivers and libraries we do not want
cp arch/arm/configs/wup_defconfig "$OUT/all.config"
echo "CONFIG_INITRAMFS_SOURCE=\"$OUT/initramfs.list\"" >> "$OUT/all.config"
make $K KCONFIG_ALLCONFIG="$OUT/all.config" allnoconfig
make $K -j"$(nproc)" zImage dtbs
cp arch/arm/boot/zImage "$OUT/zImage"
cp arch/arm/boot/dts/nintendo/wup-gamepad.dtb "$OUT/wup-gamepad.dtb"
ls -l "$OUT"
