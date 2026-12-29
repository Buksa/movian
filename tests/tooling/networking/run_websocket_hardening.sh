#!/bin/sh
# Exercise the shared WebSocket parser and the STPP subscribe call without a player.
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$SCRIPT_DIR/../../.." && pwd)
CC=${CC:-cc}
TESTDIR=$(mktemp -d "${TMPDIR:-/tmp}/movian-websocket-hardening.XXXXXX")
trap 'rm -rf "$TESTDIR"' EXIT HUP INT TERM

COMMON_FLAGS="-std=gnu99 -O2 -Wall -Wextra -ffunction-sections -fdata-sections"

$CC $COMMON_FLAGS -I"$ROOT/src" -I"$ROOT/build.debug" \
  "$SCRIPT_DIR/websocket_parse_test.c" \
  "$ROOT/src/networking/websocket.c" -Wl,--gc-sections \
  -o "$TESTDIR/websocket_parse_test"
"$TESTDIR/websocket_parse_test"

$CC $COMMON_FLAGS -Wno-unused-parameter -Wno-unused-function \
  -Wno-unused-variable -Wno-sign-compare \
  -I"$ROOT/src" -I"$ROOT/build.debug" \
  "$SCRIPT_DIR/stpp_subscribe_flags_test.c" -Wl,--gc-sections \
  -o "$TESTDIR/stpp_subscribe_flags_test"
"$TESTDIR/stpp_subscribe_flags_test"
