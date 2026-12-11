#!/bin/bash
# Build the GX Touch SD card image with Buildroot 2025.02 LTS.
#
#   scripts/build.sh                     full build -> build/output/images/gxtouchpi.img
#   scripts/build.sh <target>...         any Buildroot target, e.g. menuconfig,
#                                        venus-gui-v2-rebuild, savedefconfig
#   GXTOUCH_NO_DOCKER=1 scripts/build.sh build on the host instead of in Docker
#
#   GXTOUCH_JOBS     parallel compile jobs (default 4; Qt/Mesa need ~1.5 GB each)
#   GXTOUCH_MEMORY   Docker memory limit (default 8g)
#
# Downloads and ccache live in .cache/ and survive "make clean".

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BR_VERSION=2025.02.20
BR_SHA256=fa79fa606387b3d485a6cfd30eb2302b2cc30775ffb668f2a1269ff4c9674b6b
CACHE=$ROOT/.cache
BR_DIR=$ROOT/build/buildroot-$BR_VERSION
OUT=$ROOT/build/output
DOCKER_IMAGE=gxtouchpi-build:bookworm
JOBS=${GXTOUCH_JOBS:-4}

if [ "${GXTOUCH_IN_CONTAINER:-}" != 1 ] && [ "${GXTOUCH_NO_DOCKER:-}" != 1 ]; then
	docker build -q -t "$DOCKER_IMAGE" "$ROOT/docker" > /dev/null
	tty=()
	[ -t 0 ] && [ -t 1 ] && tty=(-it)
	mkdir -p "$CACHE/home"
	# Same path inside and outside, so Buildroot's absolute paths stay valid.
	# --init: bash as the container's PID 1 would ignore the SIGTERM docker
	# passes on when the build is stopped (Ctrl+C, the manager's Stop).
	exec docker run --rm --init "${tty[@]}" \
		--user "$(id -u):$(id -g)" \
		--memory "${GXTOUCH_MEMORY:-8g}" \
		-e HOME="$CACHE/home" -e GXTOUCH_IN_CONTAINER=1 -e GXTOUCH_JOBS="$JOBS" \
		-v "$ROOT:$ROOT" -w "$ROOT" \
		"$DOCKER_IMAGE" scripts/build.sh "$@"
fi

mkdir -p "$CACHE/dl" "$CACHE/ccache" "$ROOT/build"

# Our changes to Buildroot itself; a different set of patches means a fresh
# Buildroot tree (the output directory is kept).
BR_PATCHES=$ROOT/br2-external/buildroot-patches
patches_id=$(cat "$BR_PATCHES"/*.patch 2> /dev/null | sha256sum | cut -c1-16)
if [ -d "$BR_DIR" ] && [ "$(cat "$BR_DIR/.gxtouch-patches" 2> /dev/null)" != "$patches_id" ]; then
	echo "Buildroot patches changed: unpacking Buildroot again"
	rm -rf "$BR_DIR"
fi

if [ ! -d "$BR_DIR" ]; then
	tarball=$CACHE/buildroot-$BR_VERSION.tar.xz
	if [ ! -f "$tarball" ]; then
		wget -q -O "$tarball.part" "https://buildroot.org/downloads/buildroot-$BR_VERSION.tar.xz"
		mv "$tarball.part" "$tarball"
	fi
	echo "$BR_SHA256  $tarball" | sha256sum -c --quiet
	rm -rf "$BR_DIR.part"
	mkdir -p "$BR_DIR.part"
	tar -C "$BR_DIR.part" --strip-components=1 -xf "$tarball"
	for patch in "$BR_PATCHES"/*.patch; do
		[ -e "$patch" ] || continue
		echo "Applying ${patch##*/}"
		patch -d "$BR_DIR.part" -p1 -s --no-backup-if-mismatch < "$patch"
	done
	echo "$patches_id" > "$BR_DIR.part/.gxtouch-patches"
	mv "$BR_DIR.part" "$BR_DIR"
fi

export BR2_DL_DIR=$CACHE/dl
export BR2_CCACHE_DIR=$CACHE/ccache
br_make() { make -C "$BR_DIR" O="$OUT" BR2_EXTERNAL="$ROOT/br2-external" BR2_JLEVEL="$JOBS" "$@"; }

defconfig=$ROOT/br2-external/configs/gxtouchpi_defconfig
if [ ! -f "$OUT/.config" ] || [ "$defconfig" -nt "$OUT/.config" ]; then
	br_make gxtouchpi_defconfig
fi

if [ $# -eq 0 ]; then
	# Our packages' files/ are copied into the image at install time; a
	# plain make does not notice changed ones, and an image labelled with
	# sources it does not contain must not be built. Reinstalling them
	# takes seconds.
	pkgs=()
	for dir in "$ROOT"/br2-external/package/*/files; do
		pkgs+=("$(basename "$(dirname "$dir")")-rebuild")
	done
	br_make "${pkgs[@]}"
	br_make
else
	br_make "$@"
fi
