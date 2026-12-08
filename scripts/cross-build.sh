#!/usr/bin/env bash
# Phase 6 unified build (docs/Phase6Plan.md, workstream W1): one entry point
# for both targets, run inside the tools/toolchain image.
#
#   scripts/cross-build.sh aarch64   # cross-compile for the A7S
#   scripts/cross-build.sh x86_64    # native build in the same image
#
# aarch64 goes through cmake/toolchains/aarch64-linux-gnu.cmake against the
# image's arm64 sysroot (/opt/sysroots/aarch64, extracted Ubuntu arm64 debs —
# see the Dockerfile for why it is not a dpkg-installed multiarch rootfs);
# x86_64 is a plain native build in the same container (the amd64 dep set is
# installed for juceaide anyway).
#
# OGMFX_NATIVE_TUNING is forced OFF: it expands to -mcpu=native, which under
# a cross compiler describes the *build host*, silently mistuning the target
# binary (and making even native x86_64 output non-portable). aarch64 instead
# gets OGMFX_TARGET_CPU=cortex-a76 — the A733 is 2xCortex-A76 + 6xA55, so A76
# + NEON is the right tuning for the NAM hot path; x86_64 stays on the generic
# baseline until there's a reason to tune it.
#
# The dev-bench path is still scripts/build.sh — untouched on purpose.
set -euo pipefail
cd "$(dirname "$0")/.."

ARCH="${1:-}"
case "$ARCH" in
  aarch64|x86_64) ;;
  *) echo "usage: $0 <aarch64|x86_64>" >&2; exit 2 ;;
esac

IMAGE="ogmfx-toolchain:latest"
BUILD_DIR="build-${ARCH}"

# Same job cap as scripts/build.sh — see that file for the incident that
# motivated it and for the memory-aware default formula (~1 GB RSS per
# heavy TU → min(nproc, MemAvailable/2GB)). Override with BUILD_JOBS=N on
# beefier machines/runners.
if [ -z "${BUILD_JOBS:-}" ]; then
  _cores=$(nproc 2>/dev/null || echo 2)
  _mem_mb=$(awk '/MemAvailable/ {print int($2/1024)}' /proc/meminfo 2>/dev/null)
  BUILD_JOBS=$(( ${_mem_mb:-2048} / 2048 ))
  [ "$BUILD_JOBS" -lt 1 ] && BUILD_JOBS=1
  [ "$BUILD_JOBS" -gt "$_cores" ] && BUILD_JOBS="$_cores"
fi

if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
  docker build -t "$IMAGE" tools/toolchain
fi

# The build runs as a heredoc'd script inside the container so quoting stays
# simple; the repo is mounted at /src (the image's WORKDIR). `-i` is required:
# without it docker drops stdin and bash -s reads an empty script.
#
# .ccache is mounted into the container and exported as CCACHE_DIR so CI can
# persist it across runs (compiles are cache hits even when the build tree is
# cold — see ci.yml). Harmless locally.
docker run --rm -i \
  -v "$PWD:/src" \
  -v "$PWD/.ccache:/ccache" \
  -e CCACHE_DIR=/ccache \
  -e CCACHE_COMPRESS=1 \
  -w /src \
  "$IMAGE" \
  bash -s -- "$ARCH" "$BUILD_DIR" "$BUILD_JOBS" <<'EOS'
set -euo pipefail
arch="$1"; build_dir="$2"; jobs="$3"

# The bind-mounted repo is owned by the host user; silence git's
# "dubious ownership" guard so FetchContent/juceaide git probes work.
git config --global --add safe.directory /src
git config --global --add safe.directory /src/.git

# ccache is baked into the toolchain image; the env-var launchers propagate
# into the nested juceaide configure too. Skip silently on older images.
if command -v ccache >/dev/null 2>&1; then
  export CMAKE_C_COMPILER_LAUNCHER=ccache
  export CMAKE_CXX_COMPILER_LAUNCHER=ccache
fi

# The device build: the plugin has its own workflow (plugins.yml).
cmake_args=(-DCMAKE_BUILD_TYPE=Release -DOGMFX_NATIVE_TUNING=OFF -DOGMFX_BUILD_PLUGIN=OFF)
if [ "$arch" = "aarch64" ]; then
  cmake_args+=(-DCMAKE_TOOLCHAIN_FILE=/src/cmake/toolchains/aarch64-linux-gnu.cmake)
  cmake_args+=(-DOGMFX_TARGET_CPU=cortex-a76)
fi

cmake -S . -B "$build_dir" "${cmake_args[@]}"
cmake --build "$build_dir" --parallel "$jobs"
EOS
