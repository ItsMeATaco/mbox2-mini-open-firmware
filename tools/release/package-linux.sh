#!/bin/bash
# Builds dist/Mbox2MiniSetup-Linux-x86_64.tar.gz: the graphical installer and Mbox Hub in one program.
#
#   tools/release/package-linux.sh FIRMWARE.bin [extra cmake arguments]
#
# Run it on an old distribution (Debian 11 here): the program then runs on that and everything newer. Needs a C++20
# compiler, cmake, ninja, pkg-config, python3 and the development files of X11, Wayland, xkbcommon, OpenGL/EGL, D-Bus,
# libdecor and PulseAudio. libusb is built here, without libudev, and linked in.
set -e
cd "$(dirname "$0")/../.."
FIRMWARE=$(realpath "$1"); shift
OUT=${OUT:-$PWD/dist}; WORK=${WORK:-$PWD/build/linux}
USB=1.0.30; USB_SHA=fea36f34f9156400209595e300840767ab1a385ede1dc7ee893015aea9c6dbaf
mkdir -p "$WORK" "$OUT"
if [ ! -f "$WORK/usb/lib/libusb-1.0.a" ]; then
  LIBUSB_TAR=${LIBUSB_TAR:-$WORK/libusb.tar.bz2}
  [ -f "$LIBUSB_TAR" ] || curl -fsSL -o "$LIBUSB_TAR" "https://github.com/libusb/libusb/releases/download/v$USB/libusb-$USB.tar.bz2"
  echo "$USB_SHA  $LIBUSB_TAR" | sha256sum -c --quiet
  tar xjf "$LIBUSB_TAR" -C "$WORK"
  (cd "$WORK/libusb-$USB" && ./configure --prefix="$WORK/usb" --disable-udev --disable-shared --enable-static --with-pic && make -j"$(nproc)" install) > "$WORK/libusb.log" 2>&1
fi
export PKG_CONFIG_PATH="$WORK/usb/lib/pkgconfig"
cmake -G Ninja -S . -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release "-DMBOX2_FIRMWARE=$FIRMWARE" "$@" > "$WORK/cmake.log" 2>&1 || { tail -20 "$WORK/cmake.log"; exit 1; }
ninja -C "$WORK/build" > "$WORK/build.log" 2>&1 || { grep -v "validity error" "$WORK/build.log" | grep -E "error|FAILED" | head -20; exit 1; }
"$WORK/build/src/installer/mbox2-installer_dfu_test" | tail -1
"$WORK/build/src/installer/mbox2-installer_flash_test" | tail -1

NAME=Mbox2MiniSetup-Linux-x86_64
rm -rf "$WORK/$NAME"; mkdir "$WORK/$NAME"
cp "$WORK/build/src/linux/mbox2-mini-setup" src/linux/README.txt LICENSE "$WORK/$NAME/"
{ cat "$WORK/build/src/linux/THIRD-PARTY.txt"; printf '\n======== libusb %s ========\n\n' "$USB"; cat "$WORK/libusb-$USB/COPYING"; } > "$WORK/$NAME/THIRD-PARTY.txt"
strip "$WORK/$NAME/mbox2-mini-setup"; chmod 755 "$WORK/$NAME/mbox2-mini-setup"
tar -C "$WORK" --owner=0 --group=0 --sort=name -czf "$OUT/$NAME.tar.gz" "$NAME"
objdump -T "$WORK/$NAME/mbox2-mini-setup" | grep -oE "GLIBC_[0-9.]+" | sort -Vu | tail -1
objdump -p "$WORK/$NAME/mbox2-mini-setup" | grep NEEDED
ls -l "$OUT/$NAME.tar.gz"
