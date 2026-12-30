# Sunrail

**0.8.0-rc1** · One PlatformIO project for three solar gateway configurations. Each build embeds the dashboard, Wi-Fi setup, configurable NTP, MQTT, diagnostics and an OTA receiver. This release candidate has been compiled and tested in simulation. Physical commissioning remains open.

[Windows and ESP32 backup](WINDOWS.md) · [Pin maps](#hardware) · [Validation](VERIFICATION.md) · [Simulated dashboard on main](https://dustpan95.github.io/Sunrail/)

## Choose one build

| PlatformIO environment | Hardware | What it runs |
|---|---|---|
| **esp32-wroom-victron** (default) | Original ESP32-WROOM-32, 4 MiB | Victron VE.Direct HEX telemetry and guarded charger enable/disable. JBD and automation disabled. Start here for a charger-only bench. |
| **esp32-wroom-full** | Original ESP32-WROOM-32, 4 MiB | Victron and wired JBD, energy totals, inverter scheduling, heater, two auxiliary outputs and two temperature inputs. Optional WROOM peripherals. |
| **heltec-v3** | Heltec WiFi LoRa 32 V3, ESP32-S3, 8 MiB | Two wired UARTs, energy totals, OLED, inverter schedule, heater, two auxiliary outputs and shared temperature bus. Fixed pins. Radio idle. |

The full builds support guarded BMS FET commands and charger switching. Current-limit changes require a commissioned ceiling, a supported charger and a live four-cell BMS. Signed MQTT commands must be enabled separately. See [command scope](docs/Control.md) and [MQTT setup](docs/MQTT-Control.md). No general-purpose raw register writer is exposed.

## Open in VS Code

1. Clone the feature branch using the commands below or extract the ZIP. Open the **Sunrail** folder containing **platformio.ini**, **src**, **web** and **.vscode**. Keep a ZIP extraction separate from a Git checkout.
2. Install **PlatformIO IDE** and let it initialize. Internet access is needed for the initial toolchain and library download. The dashboard is bundled from **web/index.html** automatically.
3. Press **Ctrl+Shift+B** and choose a profile or **all**. This task needs the Python 3 launcher on Windows. With only PlatformIO installed, select **PlatformIO → Project Tasks → the exact environment → General → Build**. Each application build generates its own OTA package. No board is needed to build.
4. Before any upload, back up the board, remove loads and confirm the chip, flash size, environment and USB port. The [Windows backup utility](WINDOWS.md) is for classic ESP32 only. Upload never makes a backup automatically.

```powershell
git clone --branch feature/unified-platformio https://github.com/Dustpan95/Sunrail.git
cd Sunrail
code .
```

For subsequent pulls on that branch, review your changes with `git status` and use `git pull --ff-only`. A source ZIP has no Git history.

### PlatformIO terminal

```sh
pio run -e esp32-wroom-victron
pio run -e esp32-wroom-full
pio run -e heltec-v3
```

A bare `pio run` builds the charger-only environment. To compile all three in one command, use `python tools/ide_build.py all`. The picker runs the same helper. **Build** compiles. **Upload** writes to the selected board. Use the named Project Tasks entry for the board you intend to program. Selecting a build in the picker does not change PlatformIO's active upload target.

## Hardware

GPIO numbers are from the MCU perspective. RX receives the equipment's TX through the corresponding isolated UART. Wire each isolator to the correct local supply on both sides. Check the actual modules, voltage levels and cable orientation before applying power.

| Signal | WROOM Victron | WROOM full defaults | Heltec V3 fixed |
|---|---|---|---|
| VE.Direct RX / TX, 19200 8N1 | 16 / 17 | 16 / 17 | 4 / 5 |
| JBD RX / TX, 9600 8N1 | Disabled | 26 / 27 | 6 / 7 |
| K1 inverter request | Disabled | 25, active high by default | 47, active low |
| K2 heater | Disabled | 32, active high | 48, active low |
| K3 / K4 auxiliaries | Disabled | 33 / 23, active high | 39 / 42, active low |
| DS18B20 | Disabled | GPIO18 and GPIO19, one per input | GPIO2, one or two by sorted ROM ID |
| Heater permissive | Disabled | GPIO13 when heating is enabled | GPIO41 |

**Open switch inhibits heat.** A maintained SPST closure to controller ground permits automatic demand after checks. It never forces heat on. This is a software input. Use independent overtemperature protection and an appropriate physical disconnect. A fresh configuration starts with outputs disabled. Saved automatic rules can resume after reboot. Verify relay polarity and released levels through reset with the load disconnected. The inverter remote pinout remains unverified.

[WROOM parts and wiring](docs/Build.md) · [WROOM automation](docs/Automation.md) · [Heltec wiring and commissioning](docs/Heltec-Wired.md) · [Telemetry](docs/Telemetry.md) · [Optional Linux services](docs/Integrations.md)

## First boot and updates

- Open the USB serial monitor at **115200 baud**. Capture both generated credentials privately. Join the displayed `sunrail-…` setup network and navigate to **http://192.168.4.1/**. Sign in as **admin** with the separate web password. Save your network and broker settings in the dashboard.
- To regain maintenance access after startup, hold **BOOT** for three seconds, then release. The maintenance window lasts ten minutes. Expect a break in normal MQTT connectivity.
- After the first installation of this release line, select **Settings → Firmware & updates** on the maintenance AP. Use **.pio/build/&lt;profile&gt;/Sunrail-&lt;profile&gt;.sru** for the running profile. Both WROOM profiles have separate IDs. A profile change or migration from older generic builds requires a planned USB installation. See [settings and recovery](docs/Updates.md).
- The distribution ZIP includes **firmware/** with matching snapshots and SHA-256 checksums. First-install images at address zero overwrite settings. Never use a merged image for a routine update. The Git branch contains the sources and build tools. Rebuild to include your edits.

## Development

Edit the embedded web application in **web/index.html**. Run `python tools/demo.py` to create the isolated static preview under **_site/**. The public Pages workflow follows main. It cannot issue device commands. The hosted demo may differ from this feature branch.

The [field readers](docs/FieldBench.md) and [older Bluetooth and radio experiments](docs/Heltec.md) are separate references. The three selectable builds use no BLE or Meshtastic stack. No Sparkplug dependency is required.

[MIT license](LICENSE)
