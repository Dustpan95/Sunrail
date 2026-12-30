#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp)
trap 'rm -f "$out"' EXIT
python3 tools/package.py
PYTHONPATH=. python3 tests/layout.py
for test in wired wire charger outputs plant schedule energy telemetry config provisioning ota; do
 c++ -O2 -std=c++14 -Wall -Wextra ${TEST_CXXFLAGS:-} -Itests/stubs -Iinclude -Isrc -I.pio/libdeps/esp32dev/ArduinoJson/src "tests/$test.cpp" -o "$out" -lcrypto
 "$out"
done
