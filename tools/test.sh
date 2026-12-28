#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp)
trap 'rm -f "$out"' EXIT
c++ -Wall -Wextra -std=c++14 -Itests/stubs -Iinclude -Isrc -I.pio/libdeps/esp32dev/ArduinoJson/src tests/wire.cpp -o "$out"
"$out"
