#!/usr/bin/env bash
# Builds and tests Ayana in the Linux container (tools/linux/Dockerfile).
# Usage (repository root):  tools/linux/build-and-test.sh [extra ctest args]
# The build tree goes to build/linux-docker (kept between runs), the CPM cache to
# .cache/cpm-linux so it doesn't mix with the host's.
set -euo pipefail
cd "$(dirname "$0")/../.."
docker build -q -t ayana-linux tools/linux >/dev/null
docker run --rm -v "$PWD":/src -e CPM_SOURCE_CACHE=/src/.cache/cpm-linux ayana-linux bash -c '
  set -euo pipefail
  cmake -S . -B build/linux-docker -G Ninja -DCMAKE_BUILD_TYPE=Debug -DAYANA_WARNINGS_AS_ERRORS=ON
  cmake --build build/linux-docker -j 4
  # GPU tests on lavapipe; editor / player smoke tests on a virtual display.
  xvfb-run -a -s "-screen 0 1920x1080x24" ctest --test-dir build/linux-docker --output-on-failure '"$*"'
'
