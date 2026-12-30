# Unified build verification

This is a software verification record for 0.8.0-rc2 on Linux. No board was connected. PlatformIO Core 6.1.19 compiled all four targets using separate cached toolchains. The original ESP32 and Heltec builds use Espressif32 6.10.0 with Arduino-ESP32 2.0.17. The C6 uses pioarduino 55.03.36 with Arduino-ESP32 3.3.6 and the RISC-V GCC 14.2 toolchain. Fresh Windows dependency installation has not been tested. The release tool checks the actual application file, including its image header, alignment and digest.

| Environment | Application bytes | OTA slot bytes | Free per slot | Static RAM estimate |
|---|---:|---:|---:|---:|
| esp32-wroom-victron | 1,104,560 | 1,310,720 | 206,160 | 70,368 |
| esp32-wroom-full | 1,164,128 | 1,310,720 | 146,592 | 71,432 |
| heltec-v3 | 1,104,240 | 3,342,336 | 2,238,096 | 69,968 |
| esp32-c6-victron | 1,392,544 | 3,342,336 | 1,949,792 | 67,572 |

Static RAM excludes runtime heap, stacks, connection buffers and TLS overhead. Build sizes can vary by toolchain and source checkout. Confirm current sizes with the package output from your own build.

## What was exercised

- PlatformIO built each named environment. Each PlatformIO post-build hook created its own OTA file. The packaging step checked partitions, bootloaders, application hashes and the exact embedded dashboard for each build. Independent esptool 5.7.0 merges matched each first-install image byte for byte. The C6 image has chip ID 13 and 8 MiB flash. Its bootloader starts at address zero.
- C++ tests used simulated serial ports and GPIO. The dual-UART simulation ran 24 hours per target with 24 outages and a timer wrap. Each run processed 1,142,107 VE.Direct and 123,039 JBD frames. Separate tests covered independent 21-minute outages, reconnects and queue pressure. Both full profiles passed signed command and replay tests through a loopback MQTT broker. Both charger-only profiles had no JBD traffic. C6 UART1 recovered after a simulated two-hour outage spanning a timer wrap with no automatic write. Switching tests covered 12 successful cycles and 20 blocked attempts with unsupported IDs.
- The C6 tests exercised 1,369 candidate pin pairs and a dedicated settings record. Settings tests covered fresh credentials, redaction, failed saves, legacy imports, profile isolation, GPIO conflicts and physical heater permission logic. Protection tests included all 65,536 JBD masks and 256 FET values. The optional isolated charge-cold exception defaults off.
- Chromium ran the demo at 320, 390, 768 and 1380 pixels. Mocked devices exercised setup, settings, UI controls and OTA. The browser and simulated receiver rejected all 12 directed wrong-profile combinations. The browser also rejected oversized packages for the correct target and duplicate C6 UART pins. Receiver tests exercised real application bytes, 83 header splits per profile, simulated corrupt or interrupted uploads, retry, slot selection and rollback requests.
- The Windows backup utility passed 18 simulated tests on Linux. The optional Linux gateway tests covered SQLite, WebSocket and local OPC UA access with write denial. The radio mock used no RF.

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
