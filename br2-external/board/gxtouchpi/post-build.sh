#!/bin/sh
# Buildroot post-build: mounts and account settings for a read-only rootfs.
set -eu

TARGET_DIR=$1

# Replaces an earlier line for the mount point: the target tree keeps the
# fstab of previous builds.
fstab_add() {
	sed -i "\\|[[:space:]]$2[[:space:]]|d" "$TARGET_DIR/etc/fstab"
	echo "$1 $2 $3 $4 0 $5" >> "$TARGET_DIR/etc/fstab"
}
# Boot partition: firmware and gxtouch.txt (contains passwords: root only).
fstab_add /dev/mmcblk0p1 /boot vfat ro,noatime,fmask=0177,dmask=0077,nofail 0
# Persistent state: display settings, Cerbo TLS pin, SSH host keys.
# Partitions 2 and 3 are system slots A and B; the kernel mounts the one
# U-Boot booted as root.
fstab_add /dev/mmcblk0p4 /data ext4 rw,noatime,nofail,x-systemd.device-timeout=10s 2

# Which build this is, for scripts/update-pi.sh, and its commit's time: the
# Pi only fetches updates of a later commit (gxtouch-update --fetch).
mkdir -p "$TARGET_DIR/etc/gxtouch"
"$BR2_EXTERNAL_GXTOUCHPI_PATH/../scripts/build-id.sh" > "$TARGET_DIR/etc/gxtouch/build-id"
"$BR2_EXTERNAL_GXTOUCHPI_PATH/../scripts/build-id.sh" --time > "$TARGET_DIR/etc/gxtouch/build-time"

# No password logins; SSH uses keys from /boot/authorized_keys.
sed -i 's/^root:[^:]*:/root:*:/' "$TARGET_DIR/etc/shadow"

# No containers: systemd-nspawn (installed with systemd, unused here) is
# left out, so its bugs (e.g. CVE-2026-40226) are not on the display.
rm -f "$TARGET_DIR/usr/bin/systemd-nspawn" "$TARGET_DIR/usr/lib/systemd/system/systemd-nspawn@.service"

# Runs after depmod: an empty index means the drivers could not be read
# (e.g. compressed modules without matching kmod support) and none would load.
for dep in "$TARGET_DIR"/lib/modules/*/modules.dep; do
	[ -s "$dep" ] || { echo "post-build: $dep is empty, kernel modules unreadable" >&2; exit 1; }
done

# One kernel: modules of an earlier kernel version stay in the target tree
# after a kernel update unless removed.
set -- "$TARGET_DIR"/lib/modules/*/
[ $# -eq 1 ] || { echo "post-build: modules of several kernels in $TARGET_DIR/lib/modules: remove the old ones" >&2; exit 1; }

# Our programs must find every shared library they link on the target, and
# be executable by the unprivileged users that run them.
for bin in "$TARGET_DIR/opt/victronenergy/gui-v2/venus-gui-v2" "$TARGET_DIR/usr/bin/gxtouch-bridge"; do
	[ -n "$(find "$bin" -perm -0005)" ] ||
		{ echo "post-build: ${bin#"$TARGET_DIR"} is not readable and executable by other users" >&2; exit 1; }
	for lib in $(readelf -d "$bin" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
		[ -e "$TARGET_DIR/lib/$lib" ] || [ -e "$TARGET_DIR/usr/lib/$lib" ] ||
			{ echo "post-build: ${bin#"$TARGET_DIR"} needs $lib, not in the image" >&2; exit 1; }
	done
done
