#!/bin/sh
# Build ge_patch_dev.prx and run the host tests.
#
# Toolchain, first found wins:
#   1. psp-config on PATH, or $PSPDEV/bin
#   2. ~/Documents/Personal/shared/toolchain/pspdev (native macOS PSPDEV)
#   3. Docker, pinned pspdev image (amd64 only; on Apple Silicon it runs
#      under emulation). Same digest gepatch-movie 1.0.0 was verified with.
set -eu
cd "$(dirname "$0")"

IMAGE='pspdev/pspdev@sha256:54895e6f5afb71b8f4f6915ee6d5023e1e087ca7afdf2dcb1d7a694a5233e45f'
SHARED_PSPDEV="$HOME/Documents/Personal/shared/toolchain/pspdev"

make test

if ! command -v psp-config >/dev/null 2>&1; then
  if [ -n "${PSPDEV:-}" ] && [ -x "$PSPDEV/bin/psp-config" ]; then
    PATH="$PSPDEV/bin:$PATH"
  elif [ -x "$SHARED_PSPDEV/bin/psp-config" ]; then
    PSPDEV="$SHARED_PSPDEV"; export PSPDEV
    PATH="$PSPDEV/bin:$PATH"
  fi
  export PATH
fi

if command -v psp-config >/dev/null 2>&1; then
  make clean >/dev/null
  make
else
  docker run --rm --platform linux/amd64 -v "$PWD:/src" -w /src "$IMAGE" \
    sh -c 'make clean >/dev/null && make'
fi

ls -l ge_patch_dev.prx
shasum -a 256 ge_patch_dev.prx
