# Unified build verification

This is a software verification record for 0.8.0-rc1 on Linux. No board was connected. The three builds used PlatformIO Core 6.1.19, Espressif32 6.10.0 and Arduino-ESP32 2.0.17. The release tool checks the actual application file, including its image header, alignment and digest.

| Environment | Application bytes | OTA slot bytes | Free per slot | Static RAM estimate |
|---|---:|---:|---:|---:|
| esp32-wroom-victron | 1,160,624 | 1,310,720 | 150,096 | 71,344 |
| esp32-wroom-full | 1,163,296 | 1,310,720 | 147,424 | 71,432 |
| heltec-v3 | 1,103,392 | 3,342,336 | 2,238,944 | 69,968 |

Static RAM excludes runtime heap, stacks, connection buffers and TLS overhead. Build sizes can vary by toolchain and source checkout. Confirm current sizes with the package output from your own build.

## What was exercised

- The picker helper compiled all three profiles. Each PlatformIO post-build hook created its own OTA file. The packaging step checked partitions, bootloaders, application hashes and the exact embedded dashboard for each build.
- C++ tests used simulated serial ports and GPIO. The dual-UART simulation ran 24 hours per target with 24 outages and a timer wrap. Each run processed 1,142,107 VE.Direct and 123,039 JBD frames. Separate tests covered independent 21-minute outages, reconnects and queue pressure. Both full profiles passed signed command and replay tests through a loopback MQTT broker. The charger-only profile had no JBD traffic.
- Settings tests covered fresh credentials, redaction, failed saves, legacy imports, profile isolation, GPIO conflicts and physical heater permission logic. Protection tests included all 65,536 JBD masks and 256 FET values. The optional isolated charge-cold exception defaults off.
- Chromium ran the demo at 320, 390, 768 and 1380 pixels. Mocked devices exercised setup, settings, UI controls and OTA. All six mismatched profile pairs failed both browser and simulated receiver checks. Receiver tests exercised real application bytes, 83 header splits per profile, simulated corrupt or interrupted uploads, retry, slot selection and rollback requests.
- The Windows backup utility passed 16 simulated tests on Linux. The optional Linux gateway tests covered SQLite, WebSocket and local OPC UA access with write denial. The radio mock used no RF.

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
