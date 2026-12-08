#!/bin/bash
# Point the build at the gui-v2 of a Venus OS release, so the display runs the
# same GUI as the Cerbo GX. Run it after updating the Cerbo, then "make".
#
#   scripts/venus-gui-version.sh          latest Venus OS release
#   scripts/venus-gui-version.sh v3.90    a specific release
#   scripts/venus-gui-version.sh --latest only print the latest release's name
#
# Reads the gui-v2 and venus-ui-themes revisions from that release's
# meta-victronenergy recipes and rewrites the package versions here.

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
GUI_MK=$ROOT/br2-external/package/venus-gui-v2/venus-gui-v2.mk
FONTS_MK=$ROOT/br2-external/package/venus-ui-fonts/venus-ui-fonts.mk
QT_VERSION=6.8.5	# Qt in Buildroot 2025.02
META=victronenergy/meta-victronenergy
KNOWN_QTBASE_PATCH=0001-don-t-translate-coordinates-if-the-touch-coordinate-.patch

die() { echo "venus-gui-version.sh: $*" >&2; exit 1; }
list_dir() { # repo path ref -> file names
	curl -fsSL "https://api.github.com/repos/$1/contents/$2?ref=$3" | sed -n 's/^ *"name": "\(.*\)",$/\1/p'
}
raw() { curl -fsSL "https://raw.githubusercontent.com/$1/$2/$3"; }

# Newest image on the release feed, e.g. venus-image-raspberrypi2-20261022164917-v3.85.wic.gz
latest_release() {
	curl -fsSL https://updates.victronenergy.com/feeds/venus/release/images/raspberrypi2/ |
		grep -o 'venus-image-raspberrypi2-[0-9]*-v[0-9][0-9.]*\.wic\.gz' |
		sed 's/.*-\(v[0-9.]*\)\.wic\.gz$/\1/' | sort -uV | tail -n1
}

release=${1:-}
if [ -z "$release" ] || [ "$release" = --latest ]; then
	latest=$(latest_release || true)
	[ -n "$latest" ] || die "cannot determine the latest Venus OS release"
	if [ "$release" = --latest ]; then
		echo "$latest"
		exit 0
	fi
	release=$latest
fi
echo "Venus OS $release"

recipes=$(list_dir "$META" meta-ve-software/recipes-ve "$release") || die "no release $release in $META"
gui_recipe=$(echo "$recipes" | grep -E '^gui-v2_[0-9.]+\.bb$' | head -n1)
fonts_recipe=$(echo "$recipes" | grep -E '^venus-ui-themes_[0-9.]+\.bb$' | head -n1)
[ -n "$gui_recipe" ] || die "no gui-v2 recipe in $release"

srcrev() { sed -n 's/^SRCREV = "\([0-9a-f]\{40\}\)".*/\1/p'; }
gui_release=${gui_recipe#gui-v2_}
gui_release=${gui_release%.bb}
gui_commit=$(raw "$META" "$release" "meta-ve-software/recipes-ve/$gui_recipe" | srcrev)
[ -n "$gui_commit" ] || die "no SRCREV in $gui_recipe"
echo "gui-v2 $gui_release ($gui_commit)"

required_qt=$(raw victronenergy/gui-v2 "$gui_commit" cmake/BuildRequirements.cmake 2> /dev/null |
	sed -n 's/^set(REQUIRED_QT_VERSION \([0-9.]*\)).*/\1/p' || true)
if [ -n "$required_qt" ] && [ "$(printf '%s\n%s\n' "$required_qt" "$QT_VERSION" | sort -V | tail -n1)" != "$QT_VERSION" ]; then
	die "gui-v2 $gui_release needs Qt $required_qt but this build has Qt $QT_VERSION"
fi

sed -i \
	-e "s/^VENUS_GUI_V2_VENUS_RELEASE = .*/VENUS_GUI_V2_VENUS_RELEASE = $release/" \
	-e "s/^VENUS_GUI_V2_GUI_RELEASE = .*/VENUS_GUI_V2_GUI_RELEASE = $gui_release/" \
	-e "s/^VENUS_GUI_V2_VERSION = .*/VENUS_GUI_V2_VERSION = $gui_commit/" \
	"$GUI_MK"

if [ -n "$fonts_recipe" ]; then
	fonts_commit=$(raw "$META" "$release" "meta-ve-software/recipes-ve/$fonts_recipe" | srcrev)
	if [ -n "$fonts_commit" ]; then
		sed -i "s/^VENUS_UI_FONTS_VERSION = .*/VENUS_UI_FONTS_VERSION = $fonts_commit/" "$FONTS_MK"
		echo "venus-ui-themes fonts $fonts_commit"
	fi
fi

# Venus OS patches Qt for the GX Touch; this build carries the same patch.
other_patches=$(list_dir "$META" meta-venus/recipes-qt/qt6/qtbase "$release" 2> /dev/null |
	grep -v -x "$KNOWN_QTBASE_PATCH" || true)
if [ -n "$other_patches" ]; then
	echo "Note: Venus OS $release carries qtbase patches not in br2-external/patches/qt6base:"
	echo "$other_patches" | sed 's/^/  /'
fi

echo "Updated $(basename "$GUI_MK"). Rebuild with: make"
