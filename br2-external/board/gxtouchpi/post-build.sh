#!/bin/sh
# Buildroot post-build: mounts and account settings for a read-only rootfs.
set -eu

TARGET_DIR=$1

fstab_add() {
	grep -q "[[:space:]]$2[[:space:]]" "$TARGET_DIR/etc/fstab" || echo "$1 $2 $3 $4 0 $5" >> "$TARGET_DIR/etc/fstab"
}
# Boot partition: firmware and gxtouch.txt (contains passwords: root only).
fstab_add /dev/mmcblk0p1 /boot vfat ro,noatime,fmask=0177,dmask=0077,nofail 0
# Persistent state: display settings, Cerbo TLS pin, SSH host keys.
fstab_add /dev/mmcblk0p3 /data ext4 rw,noatime,nofail,x-systemd.device-timeout=10s 2

# No password logins; SSH uses keys from /boot/authorized_keys.
sed -i 's/^root:[^:]*:/root:*:/' "$TARGET_DIR/etc/shadow"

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
