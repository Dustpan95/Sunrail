#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp)
trap 'rm -f "$out"' EXIT
python3 tools/package.py
PYTHONPATH=. python3 tests/layout.py
for test in wired wired_serial wire charger outputs plant schedule energy telemetry config provisioning ota; do
 source_test=$test
 profile=""
 if [ "$test" = wired_serial ]; then
   source_test=wire
   profile="-DSUNRAIL_HELTEC -DSUNRAIL_WIRED"
   echo "Running the serial soak on the Heltec wired target"
 fi
 c++ -O2 $profile -std=c++14 -Wall -Wextra ${TEST_CXXFLAGS:-} -Itests/stubs -Iinclude -Isrc -I.pio/libdeps/esp32dev/ArduinoJson/src "tests/$source_test.cpp" -o "$out" -lcrypto
 "$out"
done
