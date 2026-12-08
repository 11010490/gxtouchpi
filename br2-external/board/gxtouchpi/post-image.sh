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

# U-Boot script. mkimage records a time in the header; a fixed one (that of
# the first A/B image's boot.scr) keeps the file, and the boot partition, the
# same for the same boot.cmd.
SOURCE_DATE_EPOCH=1796284204 "$HOST_DIR/bin/mkimage" -A arm -T script -C none \
	-d "$BOARD_DIR/boot.cmd" "$BINARIES_DIR/boot.scr" > /dev/null

# Hash of the boot partition's files, shared by both system slots. Updates over
# the network (scripts/update-pi.sh) replace a slot only; when these differ
# from the Pi's, the update needs a cable flash. gxtouch-update --boot-hash
# computes the same over /boot: "sha256  name" lines in this order.
boot_file() { # name on the boot partition -> path here
	case $1 in
	u-boot.bin | boot.scr | bcm2710-rpi-zero-2-w.dtb) echo "$BINARIES_DIR/$1" ;;
	*) echo "$BINARIES_DIR/rpi-firmware/$1" ;;
	esac
}
for name in bootcode.bin start.elf fixup.dat config.txt cmdline.txt bcm2710-rpi-zero-2-w.dtb \
	u-boot.bin boot.scr $(cd "$BINARIES_DIR/rpi-firmware" && ls overlays/*.dtbo); do
	echo "$(sha256sum < "$(boot_file "$name")" | cut -d' ' -f1)  $name"
done | sha256sum | cut -d' ' -f1 > "$BINARIES_DIR/boot-files.sha256"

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
# Last: the label of the finished image, which the scripts install and
# publish (post-build.sh removes it when a build starts).
cp "$TARGET_DIR/etc/gxtouch/build-id" "$BINARIES_DIR/build-id"
