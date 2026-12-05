#!/bin/sh
# The documentation site (mkdocs.yml), as the site workflow publishes it.
#
#   scripts/site.sh          build it into build/site; fails on broken links
#   scripts/site.sh serve    preview it at http://127.0.0.1:8000, rebuilt on every change
#
# The first run sets up .cache/site-venv (MkDocs Material, pinned with hashes in
# website/requirements.txt); it needs python3 with venv.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VENV=$ROOT/.cache/site-venv
REQUIREMENTS=$ROOT/website/requirements.txt
if [ ! -x "$VENV/bin/mkdocs" ] || ! cmp -s "$REQUIREMENTS" "$VENV/requirements.txt"; then
	echo "Setting up the site tools (once)..."
	rm -rf "$VENV"
	python3 -m venv "$VENV"
	"$VENV/bin/pip" install -q --disable-pip-version-check --require-hashes -r "$REQUIREMENTS"
	cp "$REQUIREMENTS" "$VENV/requirements.txt"
fi
cd "$ROOT"
export NO_MKDOCS_2_WARNING=1	# Material's end-of-life notice: see mkdocs.yml
case ${1:-build} in
build) exec "$VENV/bin/mkdocs" build --strict ;;
serve) exec "$VENV/bin/mkdocs" serve --strict --dev-addr 127.0.0.1:8000 ;;
*) echo "usage: scripts/site.sh [build | serve]" >&2; exit 2 ;;
esac
