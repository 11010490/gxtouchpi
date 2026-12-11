#!/bin/bash
# Write the GX Touch image to a Raspberry Pi Zero 2 W over USB with rpiboot.
#
# Connect the Pi's USB data port (the one marked "USB", not "PWR IN") to this
# computer. With a blank SD card the Pi boots into USB device mode by itself;
# with a working image run "gxtouch-rpiboot" on it first (over SSH).
#
#   sudo scripts/flash.sh [options] [image]     write image (default: build output)
#   sudo scripts/flash.sh --config [--set K=V]  only edit gxtouch.txt
#   sudo scripts/flash.sh --restore             only undo gxtouch-rpiboot
#   sudo scripts/flash.sh --logs DIR            only copy the display's saved logs,
#                                               which system it starts and its
#                                               settings (passwords hidden) into
#                                               DIR; changes nothing on the card
#
# Options:
#   --set KEY=VALUE        set a gxtouch.txt setting (repeatable), e.g. --set WIFI_SSID=Home
#   --settings FILE        KEY=VALUE lines to set, like --set; keeps passwords
#                          off the command line, where other programs see them
#   --authorized-keys FILE enable SSH with these public keys
#   --full                 also overwrite the data partition (display settings,
#                          Cerbo TLS pin, SSH host keys); default keeps it when
#                          the card already has the GX Touch layout
#   --device /dev/sdX      Pi already in mass-storage mode; skip rpiboot
#   -y                     do not ask for confirmation
#
# gxtouch.txt settings already on the card are kept when writing a new image.

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
USBBOOT_COMMIT=9b8860abdca905ee72a8a0eb566eae5b4645f910
USBBOOT=$ROOT/.cache/usbboot

mode="write"
logs_dir=
image=$ROOT/build/output/images/gxtouchpi.img
device=
full=0
yes=0
keys_file=
settings=()

die() { echo "flash.sh: $*" >&2; exit 1; }

while [ $# -gt 0 ]; do
	case $1 in
		--config) mode=config ;;
		--restore) mode=restore ;;
		--logs) [ $# -ge 2 ] || die "--logs needs a directory"; mode=logs; logs_dir=$2; shift ;;
		--full) full=1 ;;
		-y) yes=1 ;;
		--set) [ $# -ge 2 ] || die "--set needs KEY=VALUE"; settings+=("$2"); shift ;;
		--settings)
			[ $# -ge 2 ] && [ -r "$2" ] || die "--settings needs a readable file"
			while IFS= read -r line || [ -n "$line" ]; do
				[ -z "$line" ] || settings+=("$line")
			done < "$2"
			shift
			;;
		--authorized-keys) [ $# -ge 2 ] || die "--authorized-keys needs a file"; keys_file=$2; shift ;;
		--device) [ $# -ge 2 ] || die "--device needs a block device"; device=$2; shift ;;
		-h | --help) sed -n '2,/^$/s/^# \{0,1\}//p' "$0"; exit 0 ;;
		-*) die "unknown option $1" ;;
		*) image=$1 ;;
	esac
	shift
done

[ "$(id -u)" = 0 ] || die "run as root (sudo), rpiboot and writing the card need it"
[ -z "$keys_file" ] || [ -r "$keys_file" ] || die "cannot read $keys_file"
for kv in "${settings[@]}"; do
	case $kv in [A-Z_]*=*) ;; *) die "--set expects KEY=VALUE, got '$kv'" ;; esac
done
if [ "$mode" = write ]; then
	[ -r "$image" ] || die "image $image not found (run make first)"
fi

as_user() {
	if [ -n "${SUDO_USER:-}" ]; then sudo -u "$SUDO_USER" "$@"; else "$@"; fi
}

# rpiboot from a pinned usbboot: its mass-storage-gadget supports the Zero 2 W.
build_rpiboot() {
	[ -x "$USBBOOT/rpiboot" ] && return
	command -v pkg-config > /dev/null && pkg-config --exists libusb-1.0 ||
		die "building rpiboot needs gcc, make, pkg-config and libusb-1.0 headers (Debian/Ubuntu: apt install build-essential pkg-config libusb-1.0-0-dev)"
	echo "Building rpiboot (usbboot ${USBBOOT_COMMIT:0:8})"
	as_user mkdir -p "$ROOT/.cache"
	rm -rf "$USBBOOT.part"
	as_user git init -q "$USBBOOT.part"
	as_user git -C "$USBBOOT.part" fetch -q --depth 1 https://github.com/raspberrypi/usbboot.git "$USBBOOT_COMMIT"
	as_user git -C "$USBBOOT.part" checkout -q FETCH_HEAD
	as_user make -s -C "$USBBOOT.part" rpiboot
	mv "$USBBOOT.part" "$USBBOOT"
}

# USB disks exported by the Pi's mass-storage gadget (USB ID 0a5c:0104). Match
# the ID, not newly appeared names: the Zero 2 W boot ROM also shows up as a USB
# disk before rpiboot runs, and the gadget's SD card then reuses its name.
gadget_disks() {
	local dev props
	for dev in $(lsblk -dnpo NAME,TRAN | awk '$2 == "usb" { print $1 }'); do
		[ "$(lsblk -dnbo SIZE "$dev" | tr -d ' ')" -gt 0 ] || continue
		props=$(udevadm info -q property -n "$dev")
		grep -qx 'ID_VENDOR_ID=0a5c' <<< "$props" && grep -qx 'ID_MODEL_ID=0104' <<< "$props" && echo "$dev"
	done
	return 0
}

find_gadget() {
	local found
	found=$(gadget_disks)
	[ "$(wc -w <<< "$found")" -le 1 ] || die "more than one Pi in mass-storage mode ($(echo $found)); pass --device"
	device=$found
}

partition() {
	case $1 in
		*[0-9]) echo "${1}p$2" ;;
		*) echo "$1$2" ;;
	esac
}

wait_for_device() {
	find_gadget
	[ -z "$device" ] || return 0 # gadget already running, e.g. from an earlier attempt
	build_rpiboot
	echo "Connect the Pi's USB data port to this computer (rpiboot is waiting)."
	echo "A Pi that already runs this image needs 'gxtouch-rpiboot' first, or a blank SD card."
	"$USBBOOT/rpiboot" -d "$USBBOOT/mass-storage-gadget64"
	echo "Waiting for the SD card to appear as a USB disk..."
	for _ in $(seq 60); do
		find_gadget
		[ -z "$device" ] || return 0
		sleep 1
	done
	die "the Pi's SD card did not appear as a USB disk; is there an SD card in the Pi?"
}

[ -n "$device" ] || wait_for_device
[ -b "$device" ] || die "$device is not a block device"
[ "$(lsblk -dno TRAN "$device")" = usb ] || die "$device is not a USB disk, refusing"

echo
lsblk -o NAME,SIZE,MODEL,LABEL,MOUNTPOINT "$device"
echo
if [ "$yes" != 1 ]; then
	case $mode in
		write) prompt="Write $(basename "$image") to $device?" ;;
		*) prompt="Use $device?" ;;
	esac
	read -r -p "$prompt [y/N] " answer
	[ "$answer" = y ] || [ "$answer" = Y ] || exit 1
fi

# Desktop environments auto-mount the card's partitions, also the ones the
# partition re-read after writing brings up.
unmount_card() {
	local p
	for p in $(lsblk -lnpo NAME "$device" | tail -n +2); do
		umount "$p" 2> /dev/null || true
	done
}
unmount_card

work=$(mktemp -d)
mnt=$work/boot
mkdir -p "$mnt"
cleanup() {
	mountpoint -q "$mnt" && umount "$mnt"
	rm -rf "$work"
}
trap cleanup EXIT

boot_part=$(partition "$device" 1)

# Set KEY=VALUE in a gxtouch.txt, keeping comments and order.
set_value() {
	local file=$1 key=$2 value=$3
	K=$key V=$value awk '
		BEGIN { k = ENVIRON["K"]; v = ENVIRON["V"] }
		{ sub(/\r$/, "") }
		!done && $0 ~ "^[ \t]*" k "[ \t]*=" { print k "=" v; done = 1; next }
		{ print }
		END { if (!done) print k "=" v }
	' "$file" > "$file.new"
	mv "$file.new" "$file"
}

# Settings from an existing gxtouch.txt that have a value.
saved_settings() {
	grep -E '^[[:space:]]*[A-Z_]+[[:space:]]*=' "$1" | tr -d '\r' |
		awk -F= '{ key = $1; gsub(/[ \t]/, "", key); value = substr($0, index($0, "=") + 1); if (value != "") print key "=" value }'
}

apply_config() {
	local conf=$mnt/gxtouch.txt kv
	[ -f "$conf" ] || cp "$ROOT/br2-external/board/gxtouchpi/gxtouch.txt" "$conf"
	for kv in "$@"; do
		set_value "$conf" "${kv%%=*}" "${kv#*=}"
	done
	[ -z "$keys_file" ] || cp "$keys_file" "$mnt/authorized_keys"
}

restore_bootcode() {
	if [ -f "$mnt/bootcode.bin.rpiboot" ]; then
		mv "$mnt/bootcode.bin.rpiboot" "$mnt/bootcode.bin"
		echo "SD card is bootable again"
	fi
}

case $mode in
	restore)
		mount -t vfat "$boot_part" "$mnt"
		restore_bootcode
		;;
	logs)
		as_user mkdir -p "$logs_dir"
		# Saved journal and kernel logs (gxtouch-bootlog) on the data
		# partition, the last one; read-only, without replaying its journal.
		mkdir -p "$work/data"
		if mount -t ext4 -o ro,noload "$(partition "$device" 4)" "$work/data"; then
			cp -r "$work/data/log/." "$logs_dir/" 2> /dev/null || echo "no saved logs on the card"
			umount "$work/data"
		else
			echo "the data partition does not mount (damaged?): no saved logs" | tee "$logs_dir/data-partition.txt"
		fi
		# Which slot U-Boot starts, and the update trial: both copies of the
		# U-Boot environment (fw_env.config); the one with the higher flag
		# byte (after the CRC) is current.
		for offset in $((0x100000)) $((0x120000)); do
			dd if="$device" bs=16384 skip=$((offset / 16384)) count=1 status=none > "$work/env"
			echo "copy at $offset, flag $(od -An -tu1 -j4 -N1 "$work/env" | tr -d ' ')"
			tr '\0' '\n' < "$work/env" | grep -aoE '(BOOT_[A-Z_]+|GXTOUCH_[A-Z_]+)=.*' || true
		done > "$logs_dir/uboot-env.txt"
		# Settings, passwords hidden.
		mount -t vfat -o ro "$boot_part" "$mnt"
		sed -E 's/^([[:space:]]*[A-Z_]*PASSWORD[A-Z_]*[[:space:]]*=).+/\1(hidden)/' "$mnt/gxtouch.txt" \
			> "$logs_dir/gxtouch.txt" 2> /dev/null || echo "no gxtouch.txt on the card"
		[ -z "${SUDO_UID:-}" ] || chown -R "$SUDO_UID:$SUDO_GID" "$logs_dir"
		echo "Copied to $logs_dir: $(cd "$logs_dir" && echo *)"
		;;
	config)
		mount -t vfat -o "uid=${SUDO_UID:-0},gid=${SUDO_GID:-0}" "$boot_part" "$mnt"
		restore_bootcode
		apply_config "${settings[@]}"
		if [ ${#settings[@]} -eq 0 ] && [ -z "$keys_file" ]; then
			as_user "${EDITOR:-$(command -v nano || command -v vi)}" "$mnt/gxtouch.txt"
		fi
		;;
	write)
		# Keep the user's settings and SSH keys from the card.
		old_settings=()
		if mount -t vfat -o ro "$boot_part" "$mnt" 2> /dev/null; then
			if [ -f "$mnt/gxtouch.txt" ]; then
				mapfile -t old_settings < <(saved_settings "$mnt/gxtouch.txt")
				echo "Keeping ${#old_settings[@]} setting(s) from the card's gxtouch.txt"
			fi
			[ -f "$mnt/authorized_keys" ] && cp "$mnt/authorized_keys" "$work/authorized_keys"
			umount "$mnt"
		fi

		raw=$image
		case $image in
			*.xz) raw=$work/image.img; echo "Decompressing $image"; xz -dc "$image" > "$raw" ;;
		esac

		# Same layout already on the card: rewrite everything before the data
		# partition (the last one), keep /data.
		data_start() { sfdisk -d "$1" 2> /dev/null | sed -n 's/^[^ ].* : *start= *\([0-9]*\),.*/\1/p' | tail -n1; }
		bytes=
		image_data_start=$(data_start "$raw")
		card_data_start=$(data_start "$device" || true)
		if [ "$full" != 1 ] && [ -n "$image_data_start" ] && [ "$image_data_start" = "$card_data_start" ]; then
			bytes=$((image_data_start * 512))
			echo "Card has the GX Touch layout: keeping its data partition"
		fi

		echo "Writing $device"
		if [ -n "$bytes" ]; then
			dd if="$raw" of="$device" bs=4M count="$bytes" iflag=count_bytes conv=fsync status=progress
		else
			dd if="$raw" of="$device" bs=4M conv=fsync status=progress
		fi
		blockdev --rereadpt "$device" 2> /dev/null || partprobe "$device" 2> /dev/null || true
		udevadm settle 2> /dev/null || sleep 2

		mount -t vfat "$boot_part" "$mnt"
		[ ! -f "$work/authorized_keys" ] || [ -n "$keys_file" ] || cp "$work/authorized_keys" "$mnt/authorized_keys"
		apply_config "${old_settings[@]}" "${settings[@]}"
		;;
esac

sync
umount "$mnt"
unmount_card
sync
echo "Done. Unplug the USB cable, plug the GX Touch's USB plug into the Pi's USB port, and power the Pi from its PWR IN port."
