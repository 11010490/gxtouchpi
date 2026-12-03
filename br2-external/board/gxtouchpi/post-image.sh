#!/bin/sh
# Buildroot post-image: assemble the SD card image.
set -eu

BOARD_DIR=$(dirname "$0")
GENIMAGE_TMP="${BUILD_DIR}/genimage.tmp"

install -m 0644 "$BOARD_DIR/gxtouch.txt" "$BINARIES_DIR/gxtouch.txt"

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
