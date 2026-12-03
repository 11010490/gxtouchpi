#!/bin/bash
# Build gxtouch-bridge for the host and run its unit tests (in the build
# container, which has Qt 6 and openssl).
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
DOCKER_IMAGE=gxtouchpi-build:bookworm

if [ "${GXTOUCH_IN_CONTAINER:-}" != 1 ] && [ "${GXTOUCH_NO_DOCKER:-}" != 1 ]; then
	docker build -q -t "$DOCKER_IMAGE" "$ROOT/docker" > /dev/null
	exec docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -e GXTOUCH_IN_CONTAINER=1 \
		-v "$ROOT:$ROOT" -w "$ROOT" "$DOCKER_IMAGE" scripts/test-bridge.sh "$@"
fi

BUILD=$ROOT/build/bridge-tests
cmake -S "$ROOT/src/gxtouch-bridge" -B "$BUILD" -G Ninja > /dev/null
cmake --build "$BUILD"
ctest --test-dir "$BUILD" --output-on-failure "$@"
