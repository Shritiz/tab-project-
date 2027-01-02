#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for t in tests/*.c; do
    gcc -Wall -Wextra -Werror "$t" -o "$tmp/test"
    "$tmp/test"
    echo "PASS $t"
done
pmbootstrap chroot --user -- sh -ec '
export PATH="/usr/lib/llvm23/bin:$PATH"
src=/mnt/tabserver-power/linux-7.1.3-r1
build="$HOME/tabserver-kbuild"
input=/mnt/tabserver-power/v44-pre6
mod="$HOME/tabserver-power-v4.4-pre6"
test -s "$src/Makefile" || { echo "Check project bind mount"; exit 1; }
test -s "$build/Module.symvers"
test "$(cat "$build/include/config/kernel.release")" = 7.1.3-msm89x7-tabpower
mkdir -p "$mod"
cp "$input/"*.h "$input/tabserver_power.c" "$input/Makefile" "$mod/"
make -C "$src" O="$build" M="$mod" ARCH=arm64 LLVM=1 LOCALVERSION=-tabpower KBUILD_BUILD_VERSION=2-postmarketOS CONFIG_DEBUG_INFO_BTF_MODULES= modules
llvm-readelf -p .modinfo "$mod/tabserver_power.ko"
sha256sum "$mod/tabserver_power.ko"
'
