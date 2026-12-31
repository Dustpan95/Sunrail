# Sunrail regression testing

## RC9 integration coverage

Run the full Firmware and Field bench jobs. The native suite in `tools/test.sh` includes four profiles on real loopback Modbus sockets and fixed Meshtastic packet, pacing and configuration fixtures. `python3 tests/gateway.py --opc` exercises a real local OPC UA client and server. The wireless Chromium suite includes navigation, settings, simulated relay commands, capability gating and companion export. Release assembly checks the Heltec capability in both images. After downloading and extracting the release ZIP, use `node tests/bundle.js path/to/release.zip path/to/extracted` to compare each browser selection byte for byte.

Field acceptance still requires the correct antenna and a receiving node for Heltec, checking each output with loads disconnected, verifying sensor loss and the switch interlock, and testing the installed network and update recovery. No bench test in CI transmits over the air or changes live equipment.

## RC7 editor coverage

Run the existing full suite below. For a quick browser check before building images, run `python3 tests/profiles_ui.py --editor-smoke` with Playwright and Chromium installed. The full workflow also tests foreign OTA files.

[The simulated MPPT](../tests/ve_settings.cpp) exercises the production HTTP routes, scheduler and checksum parser with a fake UART. It checks unsupported keys and capabilities, a replacement controller, stale snapshots, explicit chemistry, current ceiling, a missing temperature, scaled signed and unsigned values, reserved load bits, clock and light events, manual equalization stages, partial rejection, lost SET replies, contradictory readback, link loss, replay and read-only reconnection. C6 and WROOM Victron-only cover a standalone battery. Full WROOM and wired V3 use a simulated four-cell JBD. This is software verification. It cannot establish register availability or writable ranges on a particular unit.

## RC6 regression coverage

Run `sh tools/test.sh` after building all four profiles, followed by the Chromium checks from the Firmware workflow. The HTTP harness compiles the production routes against fake sockets, a test login and in-memory storage. It checks origin, subnet, header, admin rotation, static IP, command permissions, fallback limits and cancellation on disconnect. Browser fixtures exercise the embedded dashboard and command challenges. All UART writes during tests go to simulated ports.

The polling fixture drives a 684-second simulated SmartSolar 100/30 session, checks every outgoing request against the three observed exclusions, and exercises temperature recovery, genuine flags, legacy handover and explicit reprobe. The fixture models the reported conditions using synthetic replies.

## Historical Sunrail 0.7.1 regression report

For the unified firmware use the [current verification guide](../VERIFICATION.md). The old commands below apply to the original release.

The heater regression parses a simulated JBD 03 payload, checks all 65,536 protection words with discharge only and all 256 FET bytes with protection 0x0020, and exercises reserve, update, I/O fault, stale status, manual OFF, high trip, four source modes and recovery through the thermostat deadband. Chromium tests the simulator with the option disabled and enabled, isolated and combined faults, disconnected probes and recovery. The companion WebSocket test checks separate auxiliary and heater permissions.

Host cases also cover 20 heater source combinations, missing inputs, hysteresis, warm idle, high trip, disagreement, maximum runtime, low reserve, loss of discharge permission, timed Hand expiry, Boolean rules, metering, inverter load deferral and shedding, first-out, acknowledgment and Modbus framing. The extended configuration fixture used 2,368 of 3,800 allowed bytes. The old configuration fixture remains 1,706 bytes.

CI checks the ESP32 application and packaging, Chromium simulation, signed commands over loopback, the SQLite and forecast functions, a live local WebSocket and read-only OPC UA. Run `python tests/gateway.py --opc` after installing gateway/requirements.txt. The forecast tests use recorded-style fixtures without sending a location. See the [bench checklist](Automation.md#bench-checklist) for outstanding hardware work. No physical device was flashed or controlled.

## Previous baseline · 0.6.0

Host tests exercise scheduled shutdown, manual cancellation, reboot, SOC and protection interlocks, missing or discontinuous time, midnight and both US Central DST transitions. Mock UART tests exercise three paired FET targets, current caps, standalone checks, dropped and mismatched replies and the readback cache. The full-length settings fixture used 1,706 bytes within the 2,048-byte storage limit. CI also tests the simulated dashboard and loopback MQTT client.

Hardware checks remain open. Verify the inverter remote interface independently before connecting a relay. On an isolated bench confirm NTP, Wi-Fi recovery after maintenance, reset behavior, actual FETs and charger readback, free heap and OTA rollback. No bench result here certifies automatic restart for a connected load.

## Previous baseline · 0.5.0

The host suite tested a 120 W load for an hour, a change to 240 W, the oldest partial minute expiring after an outage, and a mid-day efficiency change across a mock restart. It verified rolling, daily, yesterday, Sunday week and first-of-month boundaries, Monday selection, 23/25-hour Central days, bad time, NVS faults and the serialized MQTT snapshot. The meter record used 1,648 host bytes. A full settings record used 1,630 bytes. The simulated 24-hour MQTT test consumed 263,424 messages with 24 reconnects and no unexpected drops.

Check the [Firmware jobs](https://github.com/Dustpan95/Sunrail/actions/workflows/build.yml) on the exact commit for compiled sizes, OTA tests and Chromium results. Verify NTP startup, server changes, power-cycle persistence, actual load accuracy and free heap on hardware. No physical device was flashed during these tests.

## Previous baseline · 0.4.0

**Bench candidate for a classic ESP32-WROOM-32 with 4 MiB flash.** The application builds and the following host and browser checks passed. No board was flashed. Simulated elapsed time does not establish real uptime.

| Area | Observed in the regression run |
|---|---|
| Serial acquisition | 24 simulated hours, 1,142,110 VE.Direct and 123,039 JBD frames, 24 outages and a 32-bit millisecond rollover. Independent 21-minute link failures exercised history recovery. |
| MQTT | A simulated client consumed 178,464 messages through 24 reconnects with zero unexpected drops. A separate queue pressure test deliberately dropped 20. |
| Settings | A full-length configuration encoded to 1,443 bytes. Mock NVS tests covered read and write failures, redaction, migration and destination changes. |
| Wi-Fi and updates | AP retry, fallback, rollover and maintenance timing passed. Tests fed the built application through mock flash in both slot directions, including 83 split headers, timeout boundaries, retry, confirmation and rollback requests. |
| Manual control | Mock UART checked both switch directions, 15 blocked requests and six uncertain outcomes without replay. Tests covered input types, local authorization, expiry, cooldown and readback through rollover. Chromium covered cancel, simulated switching, loss, night operation and a mocked device POST. |
| BMS and relay | Eight JBD state transitions, ten blocked or uncertain cases, pin conflicts, pulse duration bounds, cooldown, timer failure and both relay modes. Browser tests switched the demo FETs and relay. |
| Signed commands | A loopback MQTT broker, the Python client and a host bridge to the C++ command handler exercised all 12 operations and replayed an earlier ON after OFF. UARTs and GPIO were simulated. The ESP32 network stack still requires bench testing. |
| Fit | The local build used 59,404 bytes of static RAM. The 909,424-byte application left 401,296 bytes in each 1,310,720-byte slot. Check the bundle's firmware/BUILD.txt for the exact build. Static RAM excludes runtime allocations. |
| Chromium | All five views at 320, 390, 768 and 1380 CSS pixels. Tests parsed CSV and JSON exports, exercised settings validation and checked simulated disconnects. Mock HTTP covered the setup portal, temperature persistence, failed connectivity, reconnect and upload handling. |

## Changes since 0.2.0

Stale serial values expire through clock rollover. MQTT drops stale queued readings during outages. Settings recovery protects unreadable records. Update validation checks the flash layout and package before activation. The mobile dashboard keeps the charger indicator visible and marks cached history. The public demo now simulates independent serial failures and honors disabled MQTT and BMS polling. It uses a fixed simulation flag and a policy blocking network connections and form submissions.

## Repeat the checks

Use a clean Git checkout on Ubuntu with Python 3.12, a C++14 compiler, OpenSSL development headers and the pinned PlatformIO version in the [README](../README.md). Run from the repository root.

```sh
pio run
sh tools/test.sh
python -m pip install playwright
python -m playwright install --with-deps chromium
python tools/demo.py
python tests/dashboard.py
python tools/release.py
(cd dist/Sunrail/firmware && sha256sum -c SHA256SUMS)
```

Packaging exports the Git index and checks the embedded dashboard, application digest, slot limits and OTA payload. Move any previous dist/Sunrail directory before packaging. The [Firmware workflow](../.github/workflows/build.yml) runs the host tests under AddressSanitizer and UndefinedBehaviorSanitizer. Review both firmware and browser jobs for the same commit. The [Pages workflow](../.github/workflows/pages.yml) deploys only the generated static site.

### Broker integration

Run in a clean Python environment. The adapter binds a temporary broker to loopback and uses synthetic inputs only.

```sh
python -m pip install amqtt==0.11.3 paho-mqtt==2.1.0
c++ -std=c++14 -Itests/stubs -Iinclude -Isrc -I.pio/libdeps/esp32dev/ArduinoJson/src tests/outputs.cpp -lcrypto -o /tmp/sunrail-output-test
python tests/broker.py /tmp/sunrail-output-test
```

## Remaining hardware checks

Start with an unconnected dry contact and verify polarity, boot behavior, pulse width, restart and network loss. Confirm the exact BMS name, UART levels and ground isolation. Verify command refusal under battery protection, both FET states and independent recovery before connecting loads.

Validate [charger control](Control.md) separately on an isolated bench. Confirm authenticated same-subnet access, off-subnet and fallback AP rejection, the recovery window, both switch directions, actual charger state and the independent local recovery path. Host tests do not establish the wiring, real HTTP interface binding or controller behavior.

Use an isolated spare board and a private backup. Follow [Build](Build.md) and [Updates](Updates.md). Verify UART levels, compare supported registers against the controller, and check battery current sign and cells against the BMS. Exercise actual AP join, wrong credentials, router loss and broker restart. Monitor minimum heap and serial errors under simultaneous dashboard and broker traffic. Confirm saved settings survive two alternating OTA updates and a cancelled transfer. Verify the installed bootloader's rollback behavior before relying on it.
