# Sunrail field bench

For an ESP32-S3 with an onboard radio and display, use the [Heltec V3 dual-UART controller](Heltec-Wired.md) or see the [archived BLE monitor](Heltec.md). Their pin assignments are distinct from the readers below.

The legacy field bench keeps the full WROOM app separate from small USB monitors. No physical equipment, isolation, relays, displays or RF paths have been verified. Test on loose boards first. Never install a bench binary over a commissioned controller. Keep a backup of the existing firmware and settings.

| Build | Role | Device data path |
|---|---|---|
| Firmware → esp32-wroom-full | Classic ESP32-WROOM only, original controller with selectable pack sensor | MQTT or original local web app |
| Field bench → monitor-only-wroom | Development board with USB serial bridge | USB serial at 115200 |
| Field bench → monitor-only-waveshare | ESP32-C6-LCD-1.47 with ST7789 screen | Native USB CDC and LCD |
| Field bench → monitor-only-pico2w | RP2350 Pico 2 W | Native USB CDC |

Run `sh bench/build.sh waveshare` (or `wroom`, `pico2w`) from the repository root with the cores and libraries in [the build workflow](../.github/workflows/bench.yml). These monitors use the shared production protocol decoders. They query the JBD 03 status every second and cycle five Victron GET registers at 300 ms intervals. The two-second JSON line includes electrical readings, both BMS temperatures, the raw protection word in decimal, MPPT fault code, internal MPPT temperature and sensed battery temperature if available. Missing readings become null. Monitors have no persistent configuration, Wi-Fi, OTA, relay control or write commands. For updates over normal Wi-Fi, use one of the [four rc5 gateway profiles](../README.md#choose-one-build) and its matching `.sru` file. The displayless C6 gateway and the C6 LCD reader use different firmware.

## I/O plan

The table uses MCU pin numbers except for Milk-V, where **physical J3 header positions** are shown. UART pairs are **RX / TX from the host's perspective**. Only the first two data columns are configured on the monitors. The remaining columns reserve future I/O. No relay expander driver is enabled.

| Target | VE.Direct 19200 | JBD 9600 | I²C SDA / SCL plan | Probe / inverter proof plan |
|---|---|---|---|---|
| WROOM | 16 / 17 | 26 / 27 | 21 / 22 | 18 / 39 |
| Waveshare C6 | 19 / 18 | 20 / 23 | 0 / 1 | 2 / 3 |
| Pico 2 W | GP1 / GP0 | GP5 / GP4 | GP8 / GP9 | GP10 / GP11 |
| Duo S, candidate only | 13 / 11, UART2 | 22 / 18, UART1 | 5 / 3, I²C4 | TBD |

[Waveshare schematic](https://files.waveshare.com/wiki/ESP32-C6-LCD-1.47/ESP32-C6-LCD-1.47_schemetics.pdf) shows the display on 6/7/14/15/21/22, SD sharing SPI with CS 4 and MISO 5, LED 8, BOOT 9 and USB 12/13. Leave UART0 boot pins 16/17 off the equipment connectors. USB CDC is required. Verify power-up and reset behavior with a scope before connecting equipment. Check actual text placement, colors and blanking on this ST7789 revision.

[Milk-V J3](https://milkv.io/docs/duo/getting-started/duos) is 3.3 V. J4 is 1.8 V. Confirm pinmux, console assignment and enabled Linux devices on the installed image before use. Alternate UART2 pin pairs share one peripheral. Do not assume a Raspberry Pi HAT pinout. The initial use is a Linux bridge with wired Ethernet and a USB Heltec. Verify Python dependencies and serial permissions on that distribution. Two simultaneous USB devices may need a powered hub.

### Wiring boundaries

Follow [the isolation diagram](Build.md#wiring) for the signal barrier on each UART. Keep the JBD, Victron and MCU returns separate at the interfaces. Treat both ports as unisolated. A floating supply cannot isolate one UART from the other. Do not assume USB grounds float. Never use a resistance range on a live board, including one still powered through cell taps. The [Victron FAQ](https://www.victronenergy.com/live/vedirect_protocol:faq) assigns isolation to its adapters. The [Overkill data sheet](https://overkillsolar.com/Public_Domain_Photos/4S_BMS_Data_Sheet.pdf) gives a TTL level, not an isolation rating. The exact internal ground paths remain unverified.

For the full WROOM app allocate relay board inputs 1–4 to inverter interface, heater driver, Aux 1 and Aux 2. Leave 5–8 spare. Confirm board voltage, input polarity, required sink/source current and jumper/ground arrangement before specifying a driver. Test with disconnected loads and indicators through boot, reset, update and loss of supply. Avoid 5 V pullups on GPIO. Retain a hardware thermostat and thermal fuse. Use rated DC switching for heater current. Never switch the inverter's DC feed with a board relay.

For eight independently addressable coils, reserve the I²C pair for an eight-bit expander plus a compatible interface with inactive bias and an independent hardware inhibit. A latched expander can hold its last state through a host reset or bus failure. No output is approved for use until release on failure is proven. The Al-Zard boards are optional for verified discrete signals. The one feedback worth adding is isolated AC-present proof. A relay command cannot tell whether AC appeared or an inverter tripped.

The [NPA-POWALL2000+REM](https://www.newpowa.com/powall-2000w-pure-sine-wave-inverter-with-remote-control/) has a wired remote option. The modular socket does not establish contact type, pinout or a serial protocol. Do not bridge pins or attach a UART or RS485 module. Ask for the mating remote part number, connector view, pin functions, supply limits, required local switch position and protocol. If a matching remote becomes available, characterize it disconnected first. Only a verified maintained interface qualifies for the existing automatic restart logic.

## Temperature roles on WROOM

In maintenance Settings → Battery heater, select the **BMS cell temperature source**. Default group mode preserves prior behavior. For two reported probes, identify the one attached to the cells by following the wiring and comparing both readings with an independent reference. Selecting NTC 1 or NTC 2 then requires exactly two reported probes. The other remains visible but cannot call for heat or distort the cell spread calculation. BMS fault interlocks still apply. Recommission before downgrading because old firmware ignores this choice.

The [Victron register list](https://www.victronenergy.com/upload/documents/BlueSolar-HEX-protocol.pdf) defines 0xEDDB as internal temperature and 0xEDEC as sensed battery temperature. Neither drives heat. Use an independently identified DS18B20 on the protected 3.3 V side if required. A white case and OUT marking are insufficient identification.

## One-way Meshtastic bridge

Use a separate Linux host at the sending site. A stock Meshtastic node connects over USB. The bridge sends compact **text** snapshots rather than creating Meshtastic environmental telemetry packets. A second compatible Meshtastic radio with the same region, modem preset, frequency slot and private channel is needed at the receiver. No public MQTT service is required.

1. Start with preview only. From the repository root create a Python 3.12 virtual environment. Install `python -m pip install -r gateway/mesh-requirements.txt` inside it.
2. For the full app, set the [read-only broker connection](Integrations.md#optional-linux-companion) and run `python -m gateway.mesh`. For a monitor, use `python -m gateway.mesh --monitor /dev/serial/by-id/MONITOR` with its actual device path. No radio is opened in preview.
3. Confirm the radio hardware and antenna band. The [V3.2 data sheet](https://resource.heltec.cn/download/WiFi_LoRa_32_V3/datasheet/HTIT-WB32LA_V3.2.pdf) includes HTIT-WB32LAF in US915. The [older revision](https://resource.heltec.cn/download/WiFi_LoRa_32_V3/HTIT-WB32LA_V3%28Rev1.1%29.pdf) uses the suffix differently. Check device information before any firmware change.
4. Use an existing Meshtastic installation with its standard serial API, a **secondary** channel named Sunrail, a freshly generated random 256-bit key and both MQTT channel bridge flags off. The software checks name, role, key shape and flags but cannot verify key secrecy. Do not reconfigure channels during a session. Keep keys off GitHub.
5. Only when ready for RF, append `--radio /dev/serial/by-id/HELTEC --transmit` with the correct radio path. Use a distinct USB port. Do not run another serial client on the radio. The process does not configure or flash it.

The default interval is 15 minutes. Alarm, protection and charger fault changes are coalesced with at least two minutes between messages. Transient conditions may be missed. The bridge never sends retained MQTT snapshots. Unknown fields show a question mark. A fully silent source stops periodic reports. Radio reception and delivery are unconfirmed. This is supplemental indication, never a safety interlock. No received mesh packet controls any equipment.

Example with charge protection active:

    SR 77% 13.10V -2.0A PV 0W NTC -1.0/11.0C MPPT 7.2C EXT ?C Heat ON BMS 0020 Alarm 0008 VE 0

Run `python tests/mesh.py --sdk` for offline checks against the installed protobuf definitions and a simulated radio. No transmit flag, real channel keys or devices are required.
