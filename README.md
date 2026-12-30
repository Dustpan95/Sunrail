# Sunrail · Solar Battery System Telemetry

**[Heltec V3 · Wired controller](docs/Heltec-Wired.md)** · Isolated VE.Direct and JBD UARTs, four relay channels, two shared-bus probes and a local heater permissive. The [Bluetooth monitor](docs/Heltec.md) remains a separate build.

**[Print the Heltec enclosure](enclosure/)** · Rev B 3MF files, fit checks, editable CAD and [point-to-point wiring diagrams](docs/wiring/Sunrail-V3-Wiring.pdf).

**Experimental hardware branch** · [Board builds, I/O allocation, temperature roles and Meshtastic](docs/FieldBench.md). The release information below describes main.


[**Try the interactive dashboard**](https://dustpan95.github.io/Sunrail/) · [Build list and wiring](docs/Build.md) · [MQTT topics](docs/Telemetry.md)

An ESP32 gateway for Victron SmartSolar VE.Direct HEX and JBD / Overkill Solar battery telemetry. One board reads two UARTs, serves its own dashboard and publishes directly to MQTT over Wi-Fi.

**v0.7.1 · bench candidate** — Compiled for ESP32-WROOM. Tested with simulated protocol frames and browser fixtures. Hardware validation is still required. This is a standalone replacement for an existing sketch. Verify pin assignments and MQTT consumers before upgrading.

![Sunrail dashboard showing simulated PV, charger and battery readings](docs/dashboard.jpg)

**New in 0.7.1** · [Local automation and hardware guide](docs/Automation.md) · [Modbus, TLS, OPC UA and WebSocket dashboard](docs/Integrations.md)

**Cold-charge recovery** is opt-in under Settings → Battery heater. With charge OFF and discharge ON, the thermostat can heat through a JBD charge-only cold lockout. Try **Charge too cold** and **Both too cold** in the simulator. See the [interlocks](docs/Automation.md#cold-charge-recovery) before enabling it.

Try the [simulator](https://dustpan95.github.io/Sunrail/) in Settings. Choose **BMS OR external**, select **GPIO18**, apply to demo and disconnect the simulated probe. The heater inhibits. Try AND with one cold and one warm group. All physical accessories default off. Configure the two rule outputs, reserve, meter inputs, alarm delays and logging from the same form.

The optional Linux service adds weather-based solar forecasting, OPC UA, a WebSocket dashboard and a SQLite historian. The ESP32 runs heating, load management, alarm logic and optional FRAM logging independently of that service.

**Daily timer** · [Schedule an inverter break](docs/Control.md#daily-inverter-schedule) on the device. Try Settings → Inverter relay → Maintained, enable Daily inverter schedule and apply to demo. Energize the relay, then simulate 01:00 and 04:00. The schedule ships disabled. A verified maintained remote input and independent supply are essential. This repository does not establish the pinout of any Newpowa remote.

Also available through the maintenance dashboard and signed MQTT are a commissioned SmartSolar maximum current setting and three paired JBD switch modes. Existing configurations retain their settings. The current setting is locked by default.

**Energy** · The [energy totals](docs/Telemetry.md#energy-totals) show the last 60 minutes, today, yesterday, this week and this month. The device integrates paired Victron and JBD samples even with MQTT offline. Open **Settings → Energy estimates** for inverter efficiency, NTP server, time zone and week start. The default MQTT topic is `solar/energy`. AC figures are estimates. No inverter remote or relay is required.

**Optional control** · [Signed MQTT commands and Python client](docs/MQTT-Control.md), two JBD battery switches and a configurable dry-contact inverter remote. Try **Settings → Inverter relay** in the [simulator](https://dustpan95.github.io/Sunrail/). Choose a mode, allow BMS switching and apply to demo. Review [wiring and recovery](docs/Control.md) before connecting equipment.

## Get the tested build

Open a successful [Firmware run on main](https://github.com/Dustpan95/Sunrail/actions/workflows/build.yml?query=branch%3Amain) and download **Sunrail-0.7.1** from Artifacts while available. Sign in to GitHub to download. The bundle includes source, checksums, setup notes and both firmware formats. GitHub's source-only ZIP omits the binaries.

- **Existing compatible Sunrail installation** — use `firmware/Sunrail-WROOM.sru` in the [maintenance portal](docs/Updates.md). Keep your saved settings.
- **Blank spare board** — read [FLASHING.txt](docs/FLASHING.txt) first. The merged USB image overwrites the settings area.
- **No hardware** — try [the simulated dashboard](https://dustpan95.github.io/Sunrail/). Select **VE.Direct lost** or **BMS lost**, check Diagnostics and switch back to Sunny. Disable the broker by clearing its host in Settings. Reload to reset the simulation.

See the [regression report](docs/Testing.md) for coverage and remaining bench checks.

## Building from source

1. Read the [build list, isolation checks and wiring table](docs/Build.md) **before attaching the serial cables**. Back up existing firmware privately.
2. To try the console offline, open [web/index.html](web/index.html) from a downloaded copy in a browser. The file preview uses simulated data, never sends settings and saves no credentials.
3. Build from the project root with PlatformIO Core or the PlatformIO extension for VS Code.

```sh
python -m pip install platformio==6.2.0
pio run
pio run -t upload
pio device monitor -b 115200
```

4. On first boot, USB prints a randomly generated **admin** login and a separate persistent Wi-Fi access point key. Connect to the printed network, open **http://192.168.4.1** and enter the admin login. Lost the first password? Send `RESET-LOGIN` with a newline over USB.
5. Set the station name, Wi-Fi, UART pins and broker in **Settings**. Save and reconnect at the printed IP or mDNS address. Leave the broker blank for local-only use. The console is compressed into flash at build time, with no filesystem upload, external scripts or cloud account.

## Wi-Fi recovery and firmware updates

After a single USB install, use **Settings → Scan Wi-Fi** or enter a hidden SSID. The password-protected setup network returns after 45 seconds offline. Hold BOOT for three seconds **after startup**, then release it to open a ten-minute maintenance network. Join it and use **Settings → Firmware & updates** to upload a trusted `Sunrail-WROOM.sru` over Wi-Fi. See [setup, updates and recovery](docs/Updates.md) before upgrading.

## What it reads

| Connection | Default pins from the ESP32 perspective | Data |
|---|---|---|
| VE.Direct HEX · UART2 · 19200 8N1 | RX 16, TX 17 via isolated interface | PV and output readings, MPPT mode, temperatures, limits, charger configuration, faults and daily history |
| JBD · UART1 · 9600 8N1 | RX 26, TX 27 via verified compatible interface | Voltage, signed current, capacity, SOC, temperatures, FETs, protection, balancing and individual cells |
| USB · UART0 · 115200 | Reserved | First-run provisioning, IP and login recovery |

Normal operation is read-only. [Manual solar charger control](docs/Control.md) requires the physically opened maintenance AP and an authenticated operator. BMS switching, the relay and signed MQTT commands are opt-in. The 46 scalar definitions in [Registers.h](include/Registers.h) are a selected map for SmartSolar 100/30. Firmware versions and accessories determine which values exist. The console distinguishes unavailable values from zero. The system does not implement every vendor setting, battery calibration or full-rate historical replay.

**Overview** displays the power path, estimated DC load and a rolling 5, 15 or 60 minute browser trend. **Battery** shows individual cells and active protection flags. **History** exports CSV records for today and up to 30 prior controller days. **Diagnostics** shows register IDs, reply flags, last report age, link counters and troubleshooting suggestions. JSON exports include station details. Review them before sharing.

## MQTT and HTTP

[Topic reference, derived values and API](docs/Telemetry.md) · [Build and troubleshooting](docs/Build.md) · [VE.Direct HEX protocol](https://www.victronenergy.com/upload/documents/BlueSolar-HEX-protocol.pdf)

A broker is optional. MQTT runs in a separate task with a bounded queue. Wi-Fi or broker loss does not intentionally pause serial polling. Data is posted as JSON, with a retained gateway availability marker and an optional signed command subscription.

### Network boundary

Use a trusted, isolated LAN. The web interface uses HTTP Basic authentication without transport encryption. Use MQTT TLS with a verified broker CA where available. Do not port-forward this device. Use a VPN for off-site access, a dedicated broker login with minimum topic permissions and distinct credentials. Configuration is stored in ordinary ESP32 NVS. Protect physical and USB access. Never commit flash dumps, credentials or diagnostic exports.

### Testing and contributing

After `pio run`, execute `sh tools/test.sh` on a machine with a C++14 compiler and OpenSSL development headers. It packages the build, simulates 24 hours of UART traffic with outages and clock rollover, simulates broker outages and queue pressure with the production MQTT scheduler and serializer, tests configuration persistence and exercises the OTA code with mock flash. Optional browser smoke tests use `pip install playwright`, `playwright install chromium` then `python tools/demo.py` and `python tests/dashboard.py`. Set CHROME_PATH for an existing Chromium binary.

Before submitting a hardware report, include the board revision, product ID, firmware version and relevant register flags. Redact all identifiers and credentials. Start with an isolated bench supply and a backup. This independent project is not affiliated with Victron Energy, JBD or Overkill Solar.

[MIT license](LICENSE) · Original project code by Dustpan95. Third-party dependencies retain their own licenses.
