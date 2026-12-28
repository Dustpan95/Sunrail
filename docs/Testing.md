# Sunrail 0.3.0 regression report

**Bench candidate for a classic ESP32-WROOM-32 with 4 MiB flash.** The application builds and the following host and browser checks passed. No board was flashed. Simulated elapsed time does not establish real uptime.

| Area | Observed in the regression run |
|---|---|
| Serial acquisition | 24 simulated hours, 1,142,110 VE.Direct and 123,039 JBD frames, 24 outages and a 32-bit millisecond rollover. Independent 21-minute link failures exercised history recovery. |
| MQTT | A simulated client consumed 178,464 messages through 24 reconnects with zero unexpected drops. A separate queue pressure test deliberately dropped 20. |
| Settings | A full-length configuration encoded to 1,237 bytes. Mock NVS tests covered read and write failures, redaction, migration and destination changes. |
| Wi-Fi and updates | AP retry, fallback, rollover and maintenance timing passed. Tests fed the built application through mock flash in both slot directions, including 83 split headers, timeout boundaries, retry, confirmation and rollback requests. |
| Manual control | Mock UART checked both switch directions, 15 blocked requests and six uncertain outcomes without replay. Tests covered input types, local authorization, expiry, cooldown and readback through rollover. Chromium covered cancel, simulated switching, loss, night operation and a mocked device POST. |
| Fit | The local build used 56,468 bytes of static RAM. The 897,040-byte application left 413,680 bytes in each 1,310,720-byte slot. Check the bundle's firmware/BUILD.txt for the exact build. Static RAM excludes runtime allocations. |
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

## Remaining hardware checks

Validate [charger control](Control.md) separately on an isolated bench. Confirm normal LAN and fallback AP refusal, the BOOT window, both switch directions, actual charger state and the independent local recovery path. Host tests do not establish the wiring, real HTTP interface binding or controller behavior.

Use an isolated spare board and a private backup. Follow [Build](Build.md) and [Updates](Updates.md). Verify UART levels, compare supported registers against the controller, and check battery current sign and cells against the BMS. Exercise actual AP join, wrong credentials, router loss and broker restart. Monitor minimum heap and serial errors under simultaneous dashboard and broker traffic. Confirm saved settings survive two alternating OTA updates and a cancelled transfer. Verify the installed bootloader's rollback behavior before relying on it.
