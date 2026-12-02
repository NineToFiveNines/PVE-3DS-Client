#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
set -euo pipefail
FLAVOR="${1:-official}"
WANT="${2:-}"
SRC="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$HOME/.build/pocketve-$FLAVOR"
export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM
export PATH="$DEVKITPRO/tools/bin:$DEVKITARM/bin:$PATH"

mkdir -p "$WORK"
rsync -a --delete --exclude .git --exclude 'build-*' --exclude dist --exclude tests \
  --exclude '*.3dsx' --exclude '*.cia' --exclude '*.elf' --exclude '*.smdh' "$SRC/" "$WORK/"
cd "$WORK"

if [ -n "$WANT" ]; then
  if [ -x tools/bin/makerom ] && [ -x tools/bin/bannertool ]; then
    :
  elif command -v makerom >/dev/null && command -v bannertool >/dev/null; then
    :
  else
    echo "error: makerom and bannertool not found. Put them in tools/bin/ or on PATH." >&2
    exit 1
  fi
fi

make -j"$(nproc)" FLAVOR="$FLAVOR" ${WANT:+$WANT}

NAME=$(make -s --no-print-directory FLAVOR="$FLAVOR" -f - print <<'MK'
FLAVOR ?= official
TOPDIR := $(CURDIR)
ifeq ($(FLAVOR),official)
include app.conf
else
include assets/$(FLAVOR)/app.conf
endif
print:
	@echo $(NAME)
MK
)
if [ -f "$NAME.cia" ]; then
  python3 tools/fix_version.py "$NAME.cia"
  python3 tools/fix_version.py --check "$NAME.cia"
fi
mkdir -p "$SRC/dist/$FLAVOR"
cp -f "$NAME.3dsx" "$SRC/dist/$FLAVOR/"
[ -f "$NAME.cia" ] && cp -f "$NAME.cia" "$SRC/dist/$FLAVOR/"
echo "built $FLAVOR -> dist/$FLAVOR/"
