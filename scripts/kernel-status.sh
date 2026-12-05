#!/bin/bash
# Kernel section of the monthly vulnerability report: whether Raspberry Pi's
# branch of the image's kernel series (rpi-<major>.<minor>.y) has moved past
# the commit in gxtouchpi_defconfig, and whether kernel.org still supports the
# series. pkg-stats cannot check the kernel's CVEs; its stable releases carry
# the fixes.
#
#   scripts/kernel-status.sh [commit]   Markdown on stdout; default commit:
#                                       the one in gxtouchpi_defconfig
#
# Exit status: 0 current, 1 a newer kernel is out or the series is no longer
# supported, 2 could not check. Needs gh (logged in, or GH_TOKEN) and curl.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEFCONFIG=$ROOT/br2-external/configs/gxtouchpi_defconfig

pinned=${1:-$(sed -n 's/^BR2_LINUX_KERNEL_CUSTOM_TARBALL_LOCATION=.*github,raspberrypi,linux,\([0-9a-f]\{40\}\)).*/\1/p' "$DEFCONFIG")}
# Any exit but "current" marks the report as needing attention, so a check
# that broke half-way (e.g. a GitHub API error) is not taken for "current".
failed= finished=
trap 'rc=$?; if [ "$rc" != 0 ]; then
	[ -n "$finished$failed" ] || printf "\nThe kernel check stopped with an error (exit %s): run scripts/kernel-status.sh by hand.\n" "$rc"
	echo "<!-- kernel-report: needs attention -->"
fi' EXIT
fail() {
	failed=1
	echo "### Kernel"
	echo
	echo "Could not check the kernel: $*."
	exit 2
}
[ -n "$pinned" ] || fail "no Raspberry Pi kernel commit in gxtouchpi_defconfig"

# "6.12.120" from the kernel Makefile at a commit.
version() {
	curl -sfL --max-time 30 "https://raw.githubusercontent.com/raspberrypi/linux/$1/Makefile" |
		awk '$1 == "VERSION" { v = $3 } $1 == "PATCHLEVEL" { p = $3 } $1 == "SUBLEVEL" { s = $3 }
			END { if (v != "") print v "." p "." s }'
}
commit_date() { gh api "repos/raspberrypi/linux/commits/$1" --jq '.commit.committer.date[0:10]'; }

current=$(version "$pinned") && [ -n "$current" ] || fail "cannot read the kernel version of commit ${pinned:0:12}"
series=${current%.*}
branch=rpi-$series.y
latest=$(gh api "repos/raspberrypi/linux/branches/$branch" --jq .commit.sha 2> /dev/null) ||
	fail "cannot read Raspberry Pi's $branch branch"

status=0
echo "### Kernel"
echo
if [ "$latest" = "$pinned" ]; then
	echo "Raspberry Pi Linux $current ($branch, commit ${pinned:0:12} of $(commit_date "$pinned")): the newest on that branch."
else
	newest=$(version "$latest")
	ahead=$(gh api "repos/raspberrypi/linux/compare/$pinned...$latest" --jq .ahead_by)
	echo "**A newer kernel is out:** $branch is at Linux ${newest:-?} (commit ${latest:0:12} of $(commit_date "$latest")),"
	echo "$ahead commits after the image's Linux $current (commit ${pinned:0:12} of $(commit_date "$pinned"))."
	echo "To update: the commit in \`BR2_LINUX_KERNEL_CUSTOM_TARBALL_LOCATION\` (gxtouchpi_defconfig), its hash in"
	echo "\`br2-external/patches/linux/linux.hash\`, then \`scripts/kernel-config.sh\` and a build (docs/developer.md)."
	status=1
fi

# kernel.org lists the series as longterm or stable while it is supported.
if releases=$(curl -sfL --max-time 30 https://www.kernel.org/releases.json); then
	if ! printf '%s' "$releases" | grep -q -E "\"version\": *\"$series(\.[0-9]+)?\""; then
		echo
		echo "**Linux $series is no longer supported** (not on kernel.org's list of releases): move to a supported series."
		status=1
	elif printf '%s' "$releases" | tr -d '\n' | grep -q -E "\"version\": *\"$series(\.[0-9]+)?\"[^}]*\"iseol\": *true"; then
		echo
		echo "**Linux $series has reached its end of life** on kernel.org: move to a supported series."
		status=1
	fi
else
	echo
	echo "(kernel.org's release list could not be read.)"
fi
# The EXIT trap adds the needs-attention marker.
finished=1
exit "$status"
