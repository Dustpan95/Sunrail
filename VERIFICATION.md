# RC9 verification scope

See [integration verification and field acceptance](docs/Testing.md#rc9-integration-coverage). Firmware and Field bench run on the release commit. The release ZIP contains exact image sizes and checksums. Earlier results below apply to the named revisions only.

# RC7 verification scope

The [RC7 test procedure](docs/Testing.md#rc7-editor-coverage) uses isolated simulated devices. [Coverage and restrictions](docs/Victron.md) apply to the SmartSolar 100/30 A056 on 1.74. The reported working physical C6 installation used RC6. No RC7 installation or live charger writes were performed as part of development.

## C6 rc4 and rc5

The ESP32-C6 Victron builds produced 1,401,248-byte and 1,405,568-byte SRU packages respectively, including the 48-byte envelope. The rc5 partition table matched rc4. The rc5 binary passed ESP image and SRU integrity checks. Dashboard simulations exercised mode changes with static addressing, LAN authorization, recovery AP upload, wrong profile, cancellation, pending boot and reconnect. No live OTA or field-wiring test is implied. The unified rc5 source extends LAN OTA to both WROOM targets and wired Heltec V3 while retaining their pin assignments, OTA identifiers and recovery AP. The byte counts above refer to the original local C6 packages.

# Unified build verification

This is a software verification record for 0.8.0-rc3 on Linux. No board was connected. PlatformIO Core 6.1.19 compiled all four targets using separate cached toolchains. The original ESP32 and Heltec builds use Espressif32 6.10.0 with Arduino-ESP32 2.0.17. The C6 uses pioarduino 55.03.36 with Arduino-ESP32 3.3.6 and the RISC-V GCC 14.2 toolchain. Fresh Windows dependency installation has not been tested. The release tool checks the actual application file, including its image header, alignment and digest.

| Environment | Application bytes | OTA slot bytes | Free per slot | Static RAM estimate |
|---|---:|---:|---:|---:|
| esp32-wroom-victron | 1,109,776 | 1,310,720 | 200,944 | 70,448 |
| esp32-wroom-full | 1,169,456 | 1,310,720 | 141,264 | 71,512 |
| heltec-v3 | 1,109,392 | 3,342,336 | 2,232,944 | 70,048 |
| esp32-c6-victron | 1,398,112 | 3,342,336 | 1,944,224 | 67,652 |

Static RAM excludes runtime heap, stacks, connection buffers and TLS overhead. Build sizes can vary by toolchain and source checkout. Confirm current sizes with the package output from your own build.

## Static IPv4 checks

All four profiles exercised older DHCP records, credential preservation, static address storage and reload, two DNS servers, a /23 gateway, invalid address rejection, a simulated configuration failure and return to DHCP. Chromium exercised both modes on each profile with simulated device responses. The C6 network unit test also ran under AddressSanitizer and UndefinedBehaviorSanitizer, with leak detection disabled.

The rc2 C6 receiver accepted the rc3 application in simulated flash. The partition table and profile tag match the previous release. Physical OTA, a static LAN connection, DNS resolution, NTP, MQTT and BOOT recovery on the board still need a bench test. See [addressing and recovery](docs/Updates.md#wi-fi-addressing).

## What was exercised

- PlatformIO built each named environment. Each PlatformIO post-build hook created its own OTA file. The packaging step checked partitions, bootloaders, application hashes and the exact embedded dashboard for each build. Independent esptool 5.7.0 merges matched each first-install image byte for byte. The C6 image has chip ID 13 and 8 MiB flash. Its bootloader starts at address zero.
- C++ tests used simulated serial ports and GPIO. The dual-UART simulation ran 24 hours per target with 24 outages and a timer wrap. Each run processed 1,142,107 VE.Direct and 123,039 JBD frames. Separate tests covered independent 21-minute outages, reconnects and queue pressure. Both full profiles passed signed command and replay tests through a loopback MQTT broker. Both charger-only profiles had no JBD traffic. C6 UART1 recovered after a simulated two-hour outage spanning a timer wrap with no automatic write. Switching tests covered 12 successful cycles and 20 blocked attempts with unsupported IDs.
- The C6 tests exercised 1,369 candidate pin pairs and a dedicated settings record. Settings tests covered fresh credentials, redaction, failed saves, legacy imports, profile isolation, GPIO conflicts and physical heater permission logic. Protection tests included all 65,536 JBD masks and 256 FET values. The optional isolated charge-cold exception defaults off.
- Chromium ran the demo at 320, 390, 768 and 1380 pixels. Mocked devices exercised setup, settings, UI controls and OTA. The browser and simulated receiver rejected all 12 directed wrong-profile combinations. The browser also rejected oversized packages for the correct target and duplicate C6 UART pins. Receiver tests exercised real application bytes, 83 header splits per profile, simulated corrupt or interrupted uploads, retry, slot selection and rollback requests.
- Unchanged components previously tested in rc2 include the Windows backup utility, which passed 18 simulated tests on Linux. The optional Linux gateway tests covered SQLite, WebSocket and local OPC UA access with write denial. The radio mock used no RF.

## Reproduce

From the project root, use a Linux environment with Python 3.12, a C++14 compiler and OpenSSL development headers. Install PlatformIO and the optional test dependencies in a virtual environment.

```sh
python -m pip install platformio==6.1.19 amqtt==0.11.3 paho-mqtt==2.1.0 playwright
python -m playwright install --with-deps chromium
python tools/ide_build.py all
SUNRAIL_BROKER_TEST=1 sh tools/test.sh
python tools/demo.py
python tests/dashboard.py
python tests/heltec_ui.py
python tests/profiles_ui.py
python tools/release.py
```

Run `python backup/test_backup.py` separately with esptool 5.7.0. Install `gateway/requirements.txt` separately to run `python tests/gateway.py --opc` and `python tests/mesh.py`. Release output is written under **dist/firmware**. Move an existing output directory before rerunning the release tool.

## Open bench tests

Windows VS Code task execution, USB backup and restore, physical Wi-Fi provisioning, NVS retention across real updates, bootloader rollback, sustained free heap, actual UART operation, relay polarity and boot glitches, probes, OLED and the inverter interface all need hardware checks. Test with loads disconnected and maintain an independent thermal cutoff. Do not treat a simulated rollback request as a verified recovery from power failure.
