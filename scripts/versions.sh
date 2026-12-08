#!/bin/bash
# Which versions the display's system is built from, which are the newest, and
# where the build, the published update and the display stand.
#
#   scripts/versions.sh [--host gxtouch.local]
#   scripts/versions.sh --apply   also move the build to the newest Venus OS
#                                 release (venus-gui-version.sh) and kernel
#                                 (kernel-update.sh); then commit, build and
#                                 publish
#
# Newest versions come from Victron's release feed (Venus OS), Raspberry Pi's
# rpi-<series>.y kernel branch and Buildroot's tags of the release series in
# scripts/build.sh. Works away from the display: its line then says it is not
# reachable. Needs curl, git and gh (logged in).
#
# Exit status: 0 all current, 1 something to do, 2 a check failed.

set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
GUI_MK=$ROOT/br2-external/package/venus-gui-v2/venus-gui-v2.mk
TARGET=$ROOT/build/output/target
IMAGES=$ROOT/build/output/images
host=gxtouch.local
apply=0

die() { echo "versions.sh: $1" >&2; exit "${2:-2}"; }
while [ $# -gt 0 ]; do
	case $1 in
	--host) host=$2; shift ;;
	--apply) apply=1 ;;
	*) die "unknown option $1 (see the top of this script)" ;;
	esac
	shift
done

status=0
mark() { [ "$1" -le "$status" ] || status=$1; }
get() { sed -n "s/^$1=//p" <<< "$2"; }
row() { printf '%-14s %-12s %-12s %s\n' "$@"; }
line() { printf '%-14s %s\n' "$@"; }

row "" "In build" "Newest" ""
venus_behind=0
venus=$(sed -n 's/^VENUS_GUI_V2_VENUS_RELEASE = //p' "$GUI_MK")
if newest=$("$ROOT/scripts/venus-gui-version.sh" --latest 2> /dev/null) && [ -n "$newest" ]; then
	if [ "$newest" = "$venus" ]; then
		row "Venus OS" "$venus" "$newest" "current"
	else
		row "Venus OS" "$venus" "$newest" "newer release: --apply"
		venus_behind=1
		mark 1
	fi
else
	row "Venus OS" "$venus" "?" "could not check Victron's release feed"
	mark 2
fi

kernel_behind=0
rc=0
kernel=$("$ROOT/scripts/kernel-status.sh" --kv) || rc=$?
case $rc in
0) row "Linux kernel" "$(get current "$kernel")" "$(get latest "$kernel")" "current" ;;
1)
	if [ "$(get latest_commit "$kernel")" != "$(get pinned "$kernel")" ]; then
		row "Linux kernel" "$(get current "$kernel")" "$(get latest "$kernel")" \
			"newer ($(get ahead "$kernel") commits on $(get branch "$kernel")): --apply"
		kernel_behind=1
	else
		row "Linux kernel" "$(get current "$kernel")" "$(get latest "$kernel")" "current"
	fi
	case $(get supported "$kernel") in
	gone | eol) line "" "kernel.org no longer supports Linux $(get current "$kernel" | cut -d. -f1,2): move to a supported series" ;;
	esac
	mark 1
	;;
*)
	row "Linux kernel" "?" "?" "could not check: $(get error "$kernel")"
	mark 2
	;;
esac

buildroot=$(sed -n 's/^BR_VERSION=//p' "$ROOT/scripts/build.sh")
series=$(cut -d. -f1,2 <<< "$buildroot")
newest=$(git ls-remote --tags --refs https://gitlab.com/buildroot.org/buildroot.git "refs/tags/$series.*" 2> /dev/null |
	sed 's|.*refs/tags/||' | sort -V | tail -n1)
if [ -z "$newest" ]; then
	row "Buildroot" "$buildroot" "?" "could not check Buildroot's releases"
	mark 2
elif [ "$newest" = "$buildroot" ]; then
	row "Buildroot" "$buildroot" "$newest" "current"
else
	row "Buildroot" "$buildroot" "$newest" "newer: BR_VERSION and BR_SHA256 in scripts/build.sh (docs/developer.md)"
	mark 1
fi

echo
sources=$("$ROOT/scripts/build-id.sh")
built=$(cat "$IMAGES/build-id" 2> /dev/null || true)
line "Sources" "$sources$(case $sources in *-dirty*) echo " (uncommitted changes)" ;; esac)"
if [ -z "$built" ]; then
	line "Build" "no finished build: make"
	mark 1
elif [ "$built" = "$sources" ]; then
	line "Build" "of these sources"
else
	line "Build" "$built: older than the sources, make"
	mark 1
fi

publish=$("$ROOT/scripts/publish-update.sh" --status 2> /dev/null)
latest=$(get latest "$publish")
if [ "$(get github "$publish")" != yes ]; then
	line "Published" "could not check (gh auth login)"
	mark 2
elif [ -z "$latest" ]; then
	line "Published" "nothing yet"
elif [ "$(get build_published "$publish")" = yes ]; then
	line "Published" "$latest: this build"
else
	note=""
	[ "$built" != "$sources" ] || case $sources in *-dirty*) ;; *) note=": scripts/publish-update.sh" ;; esac
	line "Published" "$latest, older than the build$note"
	mark 1
fi
if [ "$(get boot_vs_latest "$publish")" = different ]; then
	line "" "the build changes the boot partition: displays cannot install it over the network (cable flash)"
	mark 1
fi

# One SSH connection: the display's update status and the Cerbo's version.
display=$(ssh -o BatchMode=yes -o ConnectTimeout=10 -o StrictHostKeyChecking=accept-new \
	-o "ProxyCommand=$(printf %q "$ROOT/scripts/pi-connect.py") %h %p" -o ProxyUseFdpass=yes \
	"root@$host" 'gxtouch-update --status; sed -n "s/^ *\"venusVersion\": *\"\(.*\)\",*$/cerbo_venus=\1/p" /run/gxtouch-bridge/status.json' 2> /dev/null)
if [ -z "$(get build "$display")" ]; then
	line "Display" "not reachable at $host"
else
	running=$(get build "$display")
	if [ "$running" = "$built" ]; then
		what="this build"
	elif [ "$running" = "$latest" ]; then
		what="the published update"
	else
		what="$running"
	fi
	if [ "$(get cerbo "$display")" = connected ]; then
		cerbo="connected to the Cerbo (Venus OS $(get cerbo_venus "$display"))"
	else
		cerbo="not connected to the Cerbo"
	fi
	line "Display" "runs $what, $cerbo"
	if [ -r "$IMAGES/boot-files.sha256" ] && [ "$(get boot_hash "$display")" != "$(cat "$IMAGES/boot-files.sha256")" ]; then
		line "" "its boot partition differs from the build's: installing the build needs a cable flash"
	fi
fi

if [ "$apply" = 1 ] && [ $((venus_behind + kernel_behind)) -gt 0 ]; then
	echo
	if [ "$venus_behind" = 1 ]; then
		"$ROOT/scripts/venus-gui-version.sh" || die "venus-gui-version.sh failed" 1
	fi
	if [ "$kernel_behind" = 1 ]; then
		"$ROOT/scripts/kernel-update.sh" || die "kernel-update.sh failed" 1
	fi
	echo
	echo "Next: commit the changes, make, then make update (at home) or scripts/publish-update.sh."
fi
exit "$status"
