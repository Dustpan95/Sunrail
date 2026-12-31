# Sunrail

**0.8.0-rc9** · One PlatformIO project for four solar gateway configurations. Each build embeds the dashboard, Wi-Fi setup, configurable NTP, MQTT, diagnostics and an OTA receiver. All four profiles compile and support [updates over normal Wi-Fi](docs/Updates.md#install-an-update) from rc5 onward. Physical commissioning remains open.

[Windows and ESP32 backup](WINDOWS.md) · [Pin maps](#hardware) · [Validation](VERIFICATION.md) · [Simulated dashboard on main](https://dustpan95.github.io/Sunrail/)

## What changed in rc9

- Open **Relays** to see K1–K4, what drives each output and which permissives are missing. Full WROOM and Heltec V3 have [thermostat, inverter and auxiliary settings](docs/Automation.md#relays-on-the-dashboard). Search Settings or jump to a category.
- Enable [Modbus TCP](docs/Integrations.md#modbus-tcp) on any profile. Export the [OPC UA companion](docs/Integrations.md#optional-linux-companion) settings for a separate host. Both integrations are optional.
- Both Heltec V3 images include [outbound Meshtastic reports](docs/Heltec.md#optional-onboard-meshtastic-reports) on the onboard SX1262. Enable only after configuring the receiving node and verifying the radio and antenna.
- Upgrading **to** rc9 from an older release still takes the matching individual `.sru`. With rc9 running, the [updater](docs/Updates.md#install-an-update) can also select a matching image from the full release ZIP. Installed partitions stay intact.

## What changed in rc8

- Enable **Home Assistant MQTT discovery** in Settings on any board. All new integrations default to off and publish sensor data only.
- The standard ESP32-C6 and Heltec V3 builds support independent JBD and Victron BLE monitors. Wired controls and interlocks still use the original UARTs.
- The release ZIP includes alternative OTA images under `radio/`. The C6 can run a Zigbee end device or Matter over Wi-Fi or Thread. Heltec V3 also supports the Matter Wi-Fi image. Matter currently exposes two status contacts.
- See [Wireless setup and limitations](docs/Wireless.md) for choosing an image, joining via a Zigbee router, selecting BLE devices and commissioning Matter. Radio interoperability still needs physical testing.

## What changed in rc7

- **Settings → Victron settings → Read from charger** opens the [SmartSolar 100/30 editor](docs/Victron.md) for PID A056, firmware 1.74. Review the current and proposed values for the charge curve, timing, temperature and supported virtual load or lighting functions. Named presets stay in this browser. Only an explicit charger save sends changes.
- The C6 and WROOM Victron-only profiles can now set the persistent charge limit over the LAN without a JBD. Set the ceiling in **Command permissions** first. Full profiles keep their four-cell BMS checks. The local editor does not add any MQTT commands.
- The [API and coverage table](docs/Victron.md#coverage-and-constraints) list the register mappings, units, checks and VictronConnect-only functions. Keep the existing admin login and use RX & TX on the C6. No physical commissioning of RC7 is claimed.

## Retained from rc6

- Open the device IP or its `.local` address from the same trusted subnet. Sign in as **admin** as usual. In **Settings** you can change credentials, routing, UART mode, control permissions, schedules, automation and broker trust. Use the controls available on your board from the dashboard or [local HTTP API](docs/Telemetry.md#local-api). BOOT is only needed for physical recovery. Anyone with the admin credentials on this subnet can operate supported equipment. Keep this HTTP service off the public internet.
- A board running rc5 can install rc6 over [normal Wi-Fi](docs/Updates.md#install-an-update). Use its exact profile package. Credentials, static IP, C6 duplex selection and pin assignments remain in NVS. RX-only mode stays passive. The two WROOM profiles and wired Heltec V3 retain their own I/O and command limits.
- The VE.Direct scheduler now selects reads by product, firmware and capabilities. See [polling and diagnostics](docs/Telemetry.md#polling-and-diagnostics) for the SmartSolar 100/30 exception and legacy support.

## Choose one build

| PlatformIO environment | Hardware | What it runs |
|---|---|---|
| **esp32-wroom-victron** (default) | Original ESP32-WROOM-32, 4 MiB | Victron VE.Direct HEX telemetry and guarded charger enable/disable. JBD and automation disabled. |
| **esp32-wroom-full** | Original ESP32-WROOM-32, 4 MiB | Victron and wired JBD, energy totals, inverter scheduling, heater, two auxiliary outputs and two temperature inputs. Optional WROOM peripherals. |
| **heltec-v3** | Heltec WiFi LoRa 32 V3, ESP32-S3, 8 MiB | Two wired UARTs, energy totals, OLED, inverter schedule, heater, two auxiliary outputs and shared temperature bus. Fixed pins. Optional Meshtastic text reports. |
| **esp32-c6-victron** | ESP32-C6-WROOM-1-N8, 8 MiB, no display | Passive VE.Direct TEXT by default. Select RX & TX for HEX polling and guarded charger switching on UART1. No JBD, relay or display drivers. |

The full builds support guarded BMS FET commands and charger switching. Full-profile current-limit changes require a commissioned ceiling, a supported charger and a live four-cell BMS. Signed MQTT commands must be enabled separately. See [command scope](docs/Control.md) and [MQTT setup](docs/MQTT-Control.md). No general-purpose raw register writer is exposed.

## Open in VS Code

1. Clone `main` using the commands below or extract the ZIP. Open the **Sunrail** folder containing **platformio.ini**, **src**, **web** and **.vscode**. Keep a ZIP extraction separate from a Git checkout.
2. Install **PlatformIO IDE** and let it initialize. Internet access is needed for the initial toolchain and library download. The dashboard is bundled from **web/index.html** automatically.
3. Press **Ctrl+Shift+B** and choose a profile or **all**. This task needs the Python 3 launcher on Windows. With only PlatformIO installed, select **PlatformIO → Project Tasks → the exact environment → General → Build**. Each application build generates its own OTA package. No board is needed to build.
4. Before any upload, back up the board, remove loads and confirm the chip, flash size, environment and USB port. The [Windows backup utility](WINDOWS.md) supports classic ESP32 and ESP32-C6. Upload never makes a backup automatically.

```powershell
git clone --branch main https://github.com/Dustpan95/Sunrail.git
cd Sunrail
code .
```

For subsequent pulls on that branch, review your changes with `git status` and use `git pull --ff-only`. A source ZIP has no Git history.

### PlatformIO terminal

```sh
pio run -e esp32-wroom-victron
pio run -e esp32-wroom-full
pio run -e heltec-v3
pio run -e esp32-c6-victron
```

A bare `pio run` builds the **classic ESP32-WROOM** charger-only environment. To compile all four in one command, use `python tools/ide_build.py all`. The picker runs the same helper. **Build** compiles. **Upload** writes to the selected board. Use the named Project Tasks entry for the board you intend to program. Selecting a build in the picker does not change PlatformIO's active upload target.

## ESP32-C6-WROOM-1-N8 quick start

Use **esp32-c6-victron** even though the C6 module also bears the WROOM name. This target uses the [ESP32-C6-DevKitC-1](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32c6/esp32-c6-devkitc-1/user_guide.html) layout, 8 MiB flash and two 0x330000-byte OTA slots. Check the carrier exposes GPIO18 (RX) and GPIO19 (optional TX). The C6 uses pioarduino 55.03.36 with Arduino-ESP32 3.3.6. Leave time and disk space for the separate RISC-V toolchain on first build. Use Python 3.12 and Git on PATH.

1. In PlatformIO, expand **Project Tasks → esp32-c6-victron → General** and select **Build**. Check the log shows ESP32C6, 8 MB flash and the correct environment.
2. After backup and with field wiring disconnected, choose **Upload** under the same environment. The DevKitC-1 has a USB-to-UART bridge and a native USB port. Use just one at a time. For a specific Windows port, replace COM5 in `pio run -e esp32-c6-victron -t upload --upload-port COM5`. Never force a chip mismatch.
3. Open **Monitor** at 115200 baud. The firmware uses native USB when connected, otherwise UART0 on GPIO16/17. If you missed the initial credentials, send `RESET-LOGIN` with a newline to rotate them. See [first boot](#first-boot-and-updates).
4. Power down before wiring the isolated VE.Direct link. Use two distinct pins from GPIO18–23 if remapping in Settings. Keep GPIO12/13 for native USB and GPIO9 for BOOT. Under **Settings → Serial connections → Victron mode**, choose **RX only** for passive broadcasts or **RX & TX** for HEX requests, then save and restart. RX only leaves TX undriven and disables charger commands. The first upgrade from rc3 resets the C6 UART pins to 18/19 and keeps network settings. Confirm charger identity and fresh data before enabling any writes.
5. For a subsequent OTA update use **Sunrail-esp32-c6-victron.sru**. From rc5 onward, sign in at the normal device IP from the same subnet and open **Settings → Firmware & updates**. On rc3 or rc4, use the maintenance AP to install rc9. See [update instructions](docs/Updates.md).

## Hardware

GPIO numbers are from the MCU perspective. RX receives the equipment's TX through the corresponding isolated UART. Wire each isolator to the correct local supply on both sides. Check the actual modules, voltage levels and cable orientation before applying power.

| Signal | Classic WROOM Victron | Classic WROOM full defaults | Heltec V3 fixed | C6 Victron |
|---|---|---|---|---|
| VE.Direct RX / TX, 19200 8N1 | 16 / 17 | 16 / 17 | 4 / 5 | 18 / 19 |
| JBD RX / TX, 9600 8N1 | Disabled | 26 / 27 | 6 / 7 | Disabled |
| K1 inverter request | Disabled | 25, active high by default | 47, active low | Disabled |
| K2 heater | Disabled | 32, active high | 48, active low | Disabled |
| K3 / K4 auxiliaries | Disabled | 33 / 23, active high | 39 / 42, active low | Disabled |
| DS18B20 | Disabled | GPIO18 and GPIO19, one per input | GPIO2, one or two by sorted ROM ID | Disabled |
| Heater permissive | Disabled | GPIO13 when heating is enabled | GPIO41 | Disabled |

**Open switch inhibits heat.** A maintained SPST closure to controller ground permits automatic demand after checks. It never forces heat on. This is a software input. Use independent overtemperature protection and an appropriate physical disconnect. A fresh configuration starts with outputs disabled. Saved automatic rules can resume after reboot. Verify relay polarity and released levels through reset with the load disconnected. The inverter remote pinout remains unverified.

[WROOM parts and wiring](docs/Build.md) · [WROOM automation](docs/Automation.md) · [Heltec wiring and commissioning](docs/Heltec-Wired.md) · [Telemetry](docs/Telemetry.md) · [Optional Linux services](docs/Integrations.md)

## Give Sunrail a fixed address

Under **Settings → Wi-Fi addressing**, select **Static IPv4**. Enter the LAN IP, dotted-decimal subnet mask, gateway and primary DNS. Secondary DNS is optional. Save and restart, then connect to the new IP on your LAN. Existing devices stay on DHCP until you opt in. If you lose access, hold BOOT for three seconds **after startup**, release it and reconnect to the setup Wi-Fi at **http://192.168.4.1/**. See [addressing and recovery](docs/Updates.md#wi-fi-addressing).

## First boot and updates

- Open the USB serial monitor at **115200 baud**. Capture both generated credentials privately. Join the displayed `sunrail-…` setup network and navigate to **http://192.168.4.1/**. Sign in as **admin** with the separate web password. Save your network and broker settings in the dashboard.
- To regain maintenance access after startup, hold **BOOT** for three seconds, then release. The maintenance window lasts ten minutes. Expect a break in normal MQTT connectivity.
- On **all four profiles** running rc5 or later, open **Settings → Firmware & updates** on the normal Wi-Fi dashboard. No BOOT press is needed. Use the maintenance AP for recovery and for upgrades from compatible pre-rc5 builds. Use **.pio/build/&lt;profile&gt;/Sunrail-&lt;profile&gt;.sru** for the running profile. Each of the four profiles has a separate ID. Use the device IP from the same trusted subnet and keep outputs off during updates. A profile change or migration from older generic builds requires a planned USB installation. See [settings and recovery](docs/Updates.md).
- The distribution ZIP includes **firmware/** with matching snapshots and SHA-256 checksums. First-install images at address zero overwrite settings. Never use a merged image for a routine update. The Git branch contains the sources and build tools. Rebuild to include your edits.

## Development

See [Automatic beta releases](docs/Releases.md) for the test requirements, promotion to `main` and [four-profile GitHub downloads](https://github.com/Dustpan95/Sunrail/releases).

Edit the embedded web application in **web/index.html**. Run `python tools/demo.py` to create the isolated static preview under **_site/**. The public Pages workflow follows main. It cannot issue device commands. The hosted demo may differ from a local development build.

The [field readers](docs/FieldBench.md) and [older Bluetooth and radio experiments](docs/Heltec.md) are separate references. The integrated BLE monitors are described in [Wireless](docs/Wireless.md). No Sparkplug dependency is required.

[MIT license](LICENSE)
