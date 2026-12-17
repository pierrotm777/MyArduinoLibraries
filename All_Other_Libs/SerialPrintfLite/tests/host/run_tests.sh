#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
OUT=$(mktemp)
trap 'rm -f "$OUT"' EXIT HUP INT TERM
for FLAGS in '-DSERIAL_PRINTF_LITE_CHUNK=0' '' '-DSERIAL_PRINTF_LITE_FLOAT=1' '-DSERIAL_PRINTF_LITE_LONG_LONG=1' '-DSERIAL_PRINTF_LITE_FLOAT=1 -DSERIAL_PRINTF_LITE_LONG_LONG=1 -DSERIAL_PRINTF_LITE_CHUNK=1'; do
  ${CXX:-g++} -std=c++11 -Os -Wall -Wextra -Werror $FLAGS -DSERIAL_PRINTF_LITE_MINIMAL=0 -I tests/host -I src src/SerialPrintfLite.cpp tests/host/test.cpp -o "$OUT"
  "$OUT"
done

# Check that the optional radix/pointer switches also work in the full profile.
for b in 0 1; do for o in 0 1; do for p in 0 1; do
  ${CXX:-g++} -std=c++11 -Os -Wall -Wextra -Werror -DSERIAL_PRINTF_LITE_BINARY=$b -DSERIAL_PRINTF_LITE_OCTAL=$o -DSERIAL_PRINTF_LITE_POINTER=$p -DSERIAL_PRINTF_LITE_MINIMAL=0 -I tests/host -I src src/SerialPrintfLite.cpp tests/host/test.cpp -o "$OUT"
  "$OUT"
done; done; done

# Every combination of independent optional conversions in minimal mode.
for b in 0 1; do for o in 0 1; do for p in 0 1; do for f in 0 1; do for l in 0 1; do
  FLAGS="-DSERIAL_PRINTF_LITE_BINARY=$b -DSERIAL_PRINTF_LITE_OCTAL=$o -DSERIAL_PRINTF_LITE_POINTER=$p -DSERIAL_PRINTF_LITE_FLOAT=$f -DSERIAL_PRINTF_LITE_LONG_LONG=$l"
  ${CXX:-g++} -std=c++11 -Os -Wall -Wextra -Werror $FLAGS -DSERIAL_PRINTF_LITE_MINIMAL=1 -I tests/host -I src src/SerialPrintfLite.cpp tests/host/test_minimal.cpp -o "$OUT"
  "$OUT"
done; done; done; done; done

# Optional Serial alias: ordinary methods and formatted output use the same object.
for mode in 0 1; do
  ${CXX:-g++} -std=c++11 -Os -Wall -Wextra -Werror -DSERIAL_PRINTF_LITE_MINIMAL=$mode -I tests/host -I src src/SerialPrintfLite.cpp tests/host/test_alias.cpp -o "$OUT"
  "$OUT"
  echo "PASS Serial alias (profile $mode)"
done
