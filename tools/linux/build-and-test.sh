#!/usr/bin/env bash
# Builds and tests Ayana in the Linux container (tools/linux/Dockerfile).
# Usage (repository root):  tools/linux/build-and-test.sh [extra ctest args]
#                     AYANA_SANITIZE=1 tools/linux/build-and-test.sh   (CI's sanitizer job, D-151)
# The build tree goes to build/linux-docker (build/linux-docker-asan; kept between runs), the CPM cache to
# .cache/cpm-linux so it doesn't mix with the host's.
set -euo pipefail
cd "$(dirname "$0")/../.."
docker build -q -t ayana-linux tools/linux >/dev/null
SANITIZE="${AYANA_SANITIZE:-0}"
JOBS="${AYANA_JOBS:-4}" # fewer for a Docker VM with little memory
docker run --rm -v "$PWD":/src -e CPM_SOURCE_CACHE=/src/.cache/cpm-linux -e SANITIZE="$SANITIZE" -e JOBS="$JOBS" ayana-linux bash -c '
  set -euo pipefail
  dir=build/linux-docker; flags=""
  if [ "$SANITIZE" = 1 ]; then
    dir=build/linux-docker-asan; flags="-DAYANA_SANITIZE=ON"
    export ASAN_OPTIONS=detect_leaks=0:check_initialization_order=1
    export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
    ulimit -s unlimited # sanitizer stack frames are larger (D-149)
  fi
  cmake -S . -B $dir -G Ninja -DCMAKE_BUILD_TYPE=Debug -DAYANA_WARNINGS_AS_ERRORS=ON $flags
  cmake --build $dir -j "$JOBS"
  # GPU tests on lavapipe; editor / player smoke tests on a virtual display.
  xvfb-run -a -s "-screen 0 1920x1080x24" ctest --test-dir $dir --output-on-failure '"$*"'
'
