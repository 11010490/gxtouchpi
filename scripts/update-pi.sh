#!/bin/bash
# Update the GX Touch display's system over the network.
#
#   scripts/update-pi.sh [--host gxtouch.local] [--force] [--no-wait]
#
# Sends the built system (build/output/images/rootfs.ext4) to the Pi over SSH.
# The Pi writes it to its other system slot, checks it and reboots into it on
# trial. It keeps the new system once gui-v2 runs and is connected to the
# Cerbo, and goes back to the previous one by itself otherwise. Needs SSH
# access as root (flash.sh --authorized-keys) and a Pi already running an A/B
# image (flashed by cable).
#
# Exit status: 0 updated or already up to date, 1 failed or rolled back,
# 2 not possible now (Pi unreachable, on trial, GUI or Cerbo connection down),
# 3 needs a cable flash (no A/B slots, or the boot partition changes).
#
#   --force    also install a build that was rolled back before, or while
#              gui-v2 is not running or not connected to the Cerbo
#   --no-wait  do not wait for the Pi to keep or reject the new system

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
IMAGES=$ROOT/build/output/images
host=gxtouch.local
force=0
wait=1

die() { echo "update-pi.sh: $1" >&2; exit "${2:-1}"; }

while [ $# -gt 0 ]; do
	case $1 in
	--host) host=$2; shift ;;
	--force) force=1 ;;
	--no-wait) wait=0 ;;
	*) die "unknown option $1 (see the top of this script)" 2 ;;
	esac
	shift
done

image=$IMAGES/rootfs.ext4
[ -r "$image" ] || die "no build in $IMAGES (run scripts/build.sh)" 2
build=$(cat "$IMAGES/build-id" 2> /dev/null) || die "no finished build in $IMAGES (run scripts/build.sh)" 2
boot_hash=$(cat "$IMAGES/boot-files.sha256")

# accept-new: a newly flashed display's host key is recorded on first contact;
# a changed one (reflashed with --full, another Pi) is still refused.
# pi-connect.py retries the name, which the display's Wi-Fi power saving often
# misses, and falls back to its last address.
ssh_pi() {
	ssh -o BatchMode=yes -o ConnectTimeout=10 -o ServerAliveInterval=15 -o StrictHostKeyChecking=accept-new \
		-o "ProxyCommand=$(printf %q "$ROOT/scripts/pi-connect.py") %h %p" -o ProxyUseFdpass=yes \
		"root@$host" "$@"
}
# Run this build's gxtouch-update on the Pi, not the installed one, so a fix to
# it works with the update that brings it.
UPDATER=$ROOT/build/output/target/usr/sbin/gxtouch-update
NEW=/run/gxtouch-update.new
status() { ssh_pi "cat > $NEW && sh $NEW --status" < "$UPDATER" 2> /dev/null; }
get() { sed -n "s/^$1=//p" <<< "$st"; }

if ! st=$(status); then
	# Why: SSH itself (name, key, host key), or an image without gxtouch-update.
	why=$(ssh_pi true 2>&1 > /dev/null | tail -n 1 || true)
	die "cannot reach the Pi at $host: ${why:-it runs an image without network updates (flash it by cable once)}" 2
fi
running=$(get build)
if [ "$running" = "$build" ]; then
	echo "The Pi already runs build $build."
	exit 0
fi
slot=$(get slot)
[ -n "$slot" ] || die "the Pi's system has no A/B slots: flash it by cable once" 3
[ "$(get boot_hash)" = "$boot_hash" ] ||
	die "build $build changes the boot partition (firmware, device tree or U-Boot): flash it by cable" 3
[ -z "$(get GXTOUCH_TRIAL)" ] || die "the Pi is still trying slot $(get GXTOUCH_TRIAL); try again in a few minutes" 2
if [ "$force" != 1 ]; then
	[ "$(get GXTOUCH_FAILED_BUILD)" != "$build" ] ||
		die "build $build did not work on the Pi before and was rolled back (--force to try again)"
	[ "$(get gui)" = active ] ||
		die "gui-v2 is not running on the Pi (display off?), so a new system could not prove itself (--force to try anyway)" 2
	[ "$(get cerbo)" = connected ] ||
		die "the Pi is not connected to the Cerbo now, so a new system could not prove itself (--force to try anyway)" 2
fi

size=$(stat -L -c %s "$image")
sha=$(sha256sum < "$image" | cut -d' ' -f1)
echo "Updating the Pi at $host from build $running to $build (Venus OS $(get venus) now)"
ssh_pi "cat > $NEW" < "$UPDATER"
# stdin: zstd skips symbolic links given by name, and rootfs.ext4 is one.
zstd -q -T0 -c < "$image" | ssh_pi sh "$NEW" --install "$sha" "$size" "$build"

[ "$wait" = 1 ] || exit 0
echo "Waiting for the Pi to restart and try the new system (up to 10 minutes)"
sleep 30
deadline=$((SECONDS + 600))
while [ $SECONDS -lt $deadline ]; do
	if st=$(status); then
		if [ "$(get build)" = "$build" ] && [ -z "$(get GXTOUCH_TRIAL)" ]; then
			echo "The Pi runs build $build (Venus OS $(get venus)) in slot $(get slot) and keeps it."
			exit 0
		fi
		if [ "$(get build)" != "$build" ] && [ "$(get GXTOUCH_FAILED_BUILD)" = "$build" ]; then
			die "build $build did not work on the Pi; it went back to build $(get build). Its log: ssh root@$host cat /data/log/failed-update.log"
		fi
	fi
	sleep 15
done
die "the Pi did not report a result within 10 minutes; check it with: ssh root@$host gxtouch-update --status"
