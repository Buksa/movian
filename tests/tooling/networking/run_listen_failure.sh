#!/bin/sh
# Verify that HTTP falls back to a free port when listen(42000) fails.
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$SCRIPT_DIR/../../.." && pwd)
MDEV=${MDEV:-mdev}
MOVIAN_BIN=${MOVIAN_BIN:-"$ROOT/build.debug/movian"}

if [ -z "${MOVIAN_TEST_IN_XVFB:-}" ]; then
  if ! command -v xvfb-run >/dev/null 2>&1; then
    echo "xvfb-run is required when DISPLAY is unset" >&2
    exit 1
  fi
  exec xvfb-run -a env MOVIAN_TEST_IN_XVFB=1 MDEV="$MDEV" \
    MOVIAN_BIN="$MOVIAN_BIN" "$SCRIPT_DIR/$(basename "$0")"
fi

if [ ! -x "$MOVIAN_BIN" ]; then
  echo "Movian binary is not executable: $MOVIAN_BIN" >&2
  exit 1
fi
if ss -ltn '( sport = :42000 )' | grep -q ':42000'; then
  echo "TCP port 42000 is already in use" >&2
  exit 1
fi

TESTDIR=$(mktemp -d "${TMPDIR:-/tmp}/movian-listen-failure.XXXXXX")
NAME="listen-failure-$$"
PRELOAD="$TESTDIR/listen_fail.so"
cleanup() {
  "$MDEV" stop --name "$NAME" >/dev/null 2>&1 || true
  rm -rf "$TESTDIR"
}
trap cleanup EXIT HUP INT TERM

cc -shared -fPIC -O2 -Wall -Wextra -o "$PRELOAD" \
  "$SCRIPT_DIR/listen_fail.c" -ldl
LD_PRELOAD="$PRELOAD" "$MDEV" run --binary "$MOVIAN_BIN" \
  --name "$NAME" --core "$ROOT" --display "$DISPLAY" --ready-timeout 15s

PORT=
tries=0
while [ "$tries" -lt 100 ]; do
  LOG=$("$MDEV" log --name "$NAME" --tail 160)
  PORT=$(printf '%s\n' "$LOG" | sed -n \
    's/.*http-server: Listening on port \([0-9][0-9]*\).*/\1/p' | tail -1)
  if [ -n "$PORT" ]; then
    break
  fi
  tries=$((tries + 1))
  sleep 0.1
done
if [ -z "$PORT" ]; then
  echo "HTTP did not listen after the injected listen(42000) failure" >&2
  printf '%s\n' "$LOG" >&2
  exit 1
fi
if [ "$PORT" = 42000 ]; then
  echo "HTTP unexpectedly listened on rejected port 42000" >&2
  exit 1
fi

PID=$(ps -eo pid=,args= | awk -v bin="$MOVIAN_BIN" '$2 == bin {print $1; exit}')
if [ -z "$PID" ] || ! grep -Fq "$PRELOAD" "/proc/$PID/maps"; then
  echo "listen failure preload is not mapped in the Movian process" >&2
  exit 1
fi
STATUS=$(curl --silent --show-error --max-time 3 --output /dev/null \
  --write-out '%{http_code}' "http://127.0.0.1:$PORT/")
if [ "$STATUS" = 000 ]; then
  echo "HTTP did not answer on fallback port $PORT" >&2
  exit 1
fi
case "$LOG" in
  *"Listen failed -- Address already in use"*) ;;
  *)
    echo "injected listen failure was not logged" >&2
    printf '%s\n' "$LOG" >&2
    exit 1
    ;;
esac

printf 'listen failure recovered: HTTP %s on port %s; preload mapped in PID %s\n' \
  "$STATUS" "$PORT" "$PID"
