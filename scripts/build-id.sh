#!/bin/sh
# Print the build ID of this source tree: the git commit (git describe), plus
# a hash of uncommitted changes. The same sources give the same ID, so
# update-pi.sh and auto-update.sh can tell whether a build is new.
# Buildroot's post-build.sh writes it to /etc/gxtouch/build-id in the image.
#
#   build-id.sh --time   the commit's time instead (seconds since 1970), for
#                        /etc/gxtouch/build-time

set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
# Paths from git ls-files are relative to the checkout.
cd "$ROOT"
# The build container runs as another user than the checkout's owner.
git() { command git -c safe.directory='*' "$@"; }

if [ "${1:-}" = --time ]; then
	git log -1 --format=%ct
	exit 0
fi

id=$(git describe --always --tags)
# Uncommitted changes, including new files git does not know yet.
if [ -n "$(git status --porcelain)" ]; then
	changes=$({ git diff HEAD; git ls-files -z --others --exclude-standard | xargs -0r cat; } |
		sha256sum | cut -c1-8)
	id=$id-dirty-$changes
fi
echo "$id"
