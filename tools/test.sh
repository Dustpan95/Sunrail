#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for profile in esp32-wroom-victron esp32-wroom-full heltec-v3 esp32-c6-victron; do
  python3 tools/package.py "$profile"
done
PYTHONPATH=. python3 tests/layout.py
run() {
  label=$1; test=$2; shift 2
  echo "Running $label"
  c++ -O2 "$@" -std=c++14 -Wall -Wextra ${TEST_CXXFLAGS:-} -Itests/stubs -Iinclude -Isrc -I.pio/libdeps/esp32-wroom-full/ArduinoJson/src "tests/$test.cpp" -o "$out/$label" -lcrypto
  "$out/$label"
}
run meshframe meshtastic -DSUNRAIL_HELTEC -DSUNRAIL_WIRED -DSUNRAIL_MESH
run mbc6 industrial -DSUNRAIL_C6 -DSUNRAIL_VICTRON -Itests/net
run mbsolo industrial -DSUNRAIL_VICTRON -Itests/net
run mbfull industrial -DSUNRAIL_FULL -Itests/net
run mbs3 industrial -DSUNRAIL_HELTEC -DSUNRAIL_WIRED -Itests/net
run integrations integrations -DSUNRAIL_C6 -DSUNRAIL_VICTRON -DSUNRAIL_BLE
run meshoptions integrations -DSUNRAIL_C6 -DSUNRAIL_VICTRON -DSUNRAIL_ZB -DSUNRAIL_MATTER
run wiredoptions integrations -DSUNRAIL_FULL
run s3options integrations -DSUNRAIL_HELTEC -DSUNRAIL_WIRED -DSUNRAIL_BLE
run zigbeeed zigbee -DSUNRAIL_C6 -DSUNRAIL_VICTRON -Itests/radio
run c6grant grant -DSUNRAIL_VICTRON -DSUNRAIL_C6
python3 tests/web_fixture.py > "$out/web-fixture.inc"
run c6admin admin -I"$out" -DSUNRAIL_VICTRON -DSUNRAIL_C6
run wradmin admin -I"$out" -DSUNRAIL_FULL
run wvadmin admin -I"$out" -DSUNRAIL_VICTRON
run s3admin admin -I"$out" -DSUNRAIL_HELTEC -DSUNRAIL_WIRED
run c6editor ve_settings -I"$out" -DSUNRAIL_VICTRON -DSUNRAIL_C6
run wveditor ve_settings -I"$out" -DSUNRAIL_VICTRON
run wreditor ve_settings -I"$out" -DSUNRAIL_FULL
run s3editor ve_settings -I"$out" -DSUNRAIL_HELTEC -DSUNRAIL_WIRED
run c6poll polling -DSUNRAIL_VICTRON -DSUNRAIL_C6
run wrpoll polling -DSUNRAIL_FULL
if command -v node >/dev/null 2>&1 && node -e 'process.exit(typeof Blob === "undefined" ? 1 : 0)'; then
  node tests/rc4ui.js
  for profile in esp32-wroom-victron esp32-wroom-full heltec-v3 esp32-c6-victron; do
    node tests/rc5ui.js ".pio/build/$profile/Sunrail-$profile.sru" "$profile"
  done
fi
run c6text rc4 -DSUNRAIL_VICTRON -DSUNRAIL_C6
run c6ip ipv4 -DSUNRAIL_VICTRON -DSUNRAIL_C6
run wvip ipv4 -DSUNRAIL_VICTRON
run wrip ipv4 -DSUNRAIL_FULL
run s3ip ipv4 -DSUNRAIL_HELTEC -DSUNRAIL_WIRED
run c6cfg profile -DSUNRAIL_VICTRON -DSUNRAIL_C6
run c6vic victron -DSUNRAIL_VICTRON -DSUNRAIL_C6
run c6ota ota -DSUNRAIL_VICTRON -DSUNRAIL_C6
run wrfull profile -DSUNRAIL_FULL
run wrvic profile -DSUNRAIL_VICTRON
for t in wired wire charger outputs plant schedule energy telemetry config provisioning victron; do run "$t" "$t"; done
run s3wire wire -DSUNRAIL_HELTEC -DSUNRAIL_WIRED
run s3commands outputs -DSUNRAIL_HELTEC -DSUNRAIL_WIRED
run benchvic victron -DSUNRAIL_VICTRON
run otahel ota -DSUNRAIL_HELTEC -DSUNRAIL_WIRED
run otafull ota -DSUNRAIL_FULL
run otave ota -DSUNRAIL_VICTRON
if [ "${SUNRAIL_BROKER_TEST:-0}" = 1 ]; then
  python3 tests/discovery_broker.py "$out/integrations"
  python3 tests/broker.py "$out/outputs"
  python3 tests/broker.py "$out/s3commands"
fi
