#!/bin/sh
# Print the build ID of this source tree: the last commit that changed what
# goes into the image (git describe), plus a hash of uncommitted changes
# there. The same image sources give the same ID, so update-pi.sh and
# auto-update.sh can tell whether a build is new; commits to anything else
# (README, the manager) do not make a build out of date.
# Buildroot's post-build.sh writes it to /etc/gxtouch/build-id in the image.
#
#   build-id.sh --time   that commit's time instead (seconds since 1970), for
#                        /etc/gxtouch/build-time

set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
# Paths from git ls-files are relative to the checkout.
cd "$ROOT"
# The build container runs as another user than the checkout's owner.
git() { command git -c safe.directory='*' "$@"; }

# Everything the image is built from.
IMAGE_SOURCES="br2-external src docker scripts/build.sh"
# shellcheck disable=SC2086
commit=$(git log -1 --format=%H -- $IMAGE_SOURCES)

if [ "${1:-}" = --time ]; then
	git log -1 --format=%ct "$commit"
	exit 0
fi

id=$(git describe --always --tags "$commit")
# Uncommitted changes there, including new files git does not know yet.
# shellcheck disable=SC2086
if [ -n "$(git status --porcelain -- $IMAGE_SOURCES)" ]; then
	changes=$({ git diff HEAD -- $IMAGE_SOURCES; git ls-files -z --others --exclude-standard -- $IMAGE_SOURCES |
		xargs -0r cat; } | sha256sum | cut -c1-8)
	id=$id-dirty-$changes
fi
echo "$id"
