#!/bin/bash
# Move the build to another Raspberry Pi kernel commit.
#
#   scripts/kernel-update.sh            the newest commit on the image's
#                                       rpi-<major>.<minor>.y branch
#   scripts/kernel-update.sh COMMIT     a specific one (full hash)
#
# Downloads the kernel tarball into .cache/dl/linux, where the build looks for
# it, writes its commit into gxtouchpi_defconfig and its hash into
# br2-external/patches/linux/linux.hash, regenerates the trimmed kernel
# configuration (kernel-config.sh), and cleans the kernel and the backlight
# module out of the build, which does not notice a kernel change by itself.
# Then commit and build. A new kernel can change the device tree on the boot
# partition, and then the build needs a cable flash: versions.sh and
# publish-update.sh say so.

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEFCONFIG=$ROOT/br2-external/configs/gxtouchpi_defconfig
HASH_FILE=$ROOT/br2-external/patches/linux/linux.hash
DL=$ROOT/.cache/dl/linux

die() { echo "kernel-update.sh: $*" >&2; exit 1; }

pinned=$(sed -n 's/^BR2_LINUX_KERNEL_CUSTOM_TARBALL_LOCATION=.*github,raspberrypi,linux,\([0-9a-f]\{40\}\)).*/\1/p' "$DEFCONFIG")
[ -n "$pinned" ] || die "no Raspberry Pi kernel commit in gxtouchpi_defconfig"

commit=${1:-}
if [ -z "$commit" ]; then
	rc=0
	status=$("$ROOT/scripts/kernel-status.sh" --kv) || rc=$?
	[ "$rc" != 2 ] || die "cannot check for a newer kernel: $(sed -n 's/^error=//p' <<< "$status")"
	commit=$(sed -n 's/^latest_commit=//p' <<< "$status")
fi
printf '%s' "$commit" | grep -qx '[0-9a-f]\{40\}' || die "not a full commit hash: $commit"
if [ "$commit" = "$pinned" ]; then
	echo "The build already uses kernel commit ${commit:0:12}."
	exit 0
fi

mkdir -p "$DL"
tarball=$DL/linux-$commit.tar.gz
if [ ! -s "$tarball" ]; then
	echo "Downloading Raspberry Pi Linux ${commit:0:12} (about 250 MB)"
	# The URL the build's $(call github,...) location uses: the same file.
	curl -fL --retry 3 --progress-bar -o "$tarball.part" \
		"https://github.com/raspberrypi/linux/archive/$commit/linux-$commit.tar.gz"
	mv "$tarball.part" "$tarball"
fi
version=$(tar -xzOf "$tarball" --occurrence=1 "linux-$commit/Makefile" |
	awk '$1 == "VERSION" { v = $3 } $1 == "PATCHLEVEL" { p = $3 } $1 == "SUBLEVEL" { s = $3 }
		END { if (v != "") print v "." p "." s }')
[ -n "$version" ] || die "$tarball has no kernel Makefile"
sha=$(sha256sum < "$tarball" | cut -d' ' -f1)

# kernel-config.sh reads the commit from the defconfig, so it is written
# first; if the configuration cannot be regenerated, both files go back, so
# the build never pairs a kernel with another kernel's configuration.
cp "$DEFCONFIG" "$DEFCONFIG.old"
cp "$HASH_FILE" "$HASH_FILE.old"
done=0
trap 'if [ "$done" = 0 ]; then
	mv -f "$DEFCONFIG.old" "$DEFCONFIG"
	mv -f "$HASH_FILE.old" "$HASH_FILE"
	echo "kernel-update.sh: stopped; the build still uses kernel commit ${pinned:0:12}" >&2
fi' EXIT
sed -i "s/$pinned/$commit/g" "$DEFCONFIG"
printf '# Locally computed: Raspberry Pi linux rpi-%s.y (%s)\nsha256  %s  linux-%s.tar.gz\n' \
	"${version%.*}" "$version" "$sha" "$commit" > "$HASH_FILE"
echo "Regenerating the kernel configuration for Linux $version"
"$ROOT/scripts/kernel-config.sh"
done=1
rm -f "$DEFCONFIG.old" "$HASH_FILE.old"

# Buildroot rebuilds neither the kernel nor the out-of-tree backlight module
# (gxdisp-backlight) when the kernel version changes, and the old kernel's
# modules would stay in the image (post-build.sh refuses that): start both
# afresh; the build installs the new kernel's modules again.
if [ -d "$ROOT/build/output" ]; then
	echo "Cleaning the old kernel out of the build"
	"$ROOT/scripts/build.sh" linux-dirclean gxdisp-backlight-dirclean > /dev/null
	rm -rf "$ROOT/build/output/target/lib/modules"
fi

echo "The build now uses Raspberry Pi Linux $version (commit ${commit:0:12})."
echo "Next: commit, make, then scripts/versions.sh (does the build still install over the network?)."
