#!/bin/sh
# Buildroot post-image: assemble the SD card image.
set -eu

BOARD_DIR=$(dirname "$0")
GENIMAGE_TMP="${BUILD_DIR}/genimage.tmp"

install -m 0644 "$BOARD_DIR/gxtouch.txt" "$BINARIES_DIR/gxtouch.txt"

# Device tree overlays: ours (gxtouch-overlay) and the ones config.txt uses,
# built from the same kernel tree as the base device tree. Nothing else, also
# not overlays left over from earlier builds.
OVERLAYS="$BINARIES_DIR/rpi-firmware/overlays"
find "$OVERLAYS" -mindepth 1 ! -name gxtouch.dtbo -delete
for o in vc4-kms-v3d disable-bt; do
	install -m 0644 "$BINARIES_DIR/$o.dtbo" "$OVERLAYS/$o.dtbo"
done

ROOTPATH_TMP=$(mktemp -d)
trap 'rm -rf "$ROOTPATH_TMP"' EXIT
rm -rf "$GENIMAGE_TMP"

genimage \
	--rootpath "$ROOTPATH_TMP" \
	--tmppath "$GENIMAGE_TMP" \
	--inputpath "$BINARIES_DIR" \
	--outputpath "$BINARIES_DIR" \
	--config "$BOARD_DIR/genimage.cfg"

echo "SD card image: $BINARIES_DIR/gxtouchpi.img"
