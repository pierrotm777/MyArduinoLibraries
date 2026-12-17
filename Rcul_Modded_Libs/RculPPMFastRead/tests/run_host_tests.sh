#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
RX=$(CDPATH= cd -- "${1:?path to RculRxSerialFast required}" && pwd)
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
for s in 0 1; do
 for p in 0 1; do
  c++ -std=c++11 -O2 -Wall -Wextra -Werror -DRCUL_PPM_FAST_HOST_TEST -D__AVR_ATmega32U4__ -DRCUL_PPM_FAST_SINGLE_CHANNEL=$s -DRCUL_PPM_FAST_PCINT=$p -I"$ROOT/tests/host" -I"$ROOT/src" -I"$RX" "$ROOT/tests/host/test.cpp" "$ROOT/src/RculPPMFastRead.cpp" "$RX/RculRxSerialFast.cpp" -o "$BIN"
  printf 'single=%s pcint=%s: ' "$s" "$p"
  "$BIN"
 done
done
