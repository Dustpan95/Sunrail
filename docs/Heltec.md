> **Historical Bluetooth and radio reference** · The Bluetooth and mesh build commands below apply to the [original field-bench snapshot](https://github.com/Dustpan95/Sunrail/tree/c31b3d2b17d69d6f0fef31efa0d5a92d456cd26f). Use that revision for `heltec_v3_ble` and `heltec_v3_mesh`. These experimental environments are outside the rc5 release. For the current wired target use [heltec-v3](Heltec-Wired.md).

# One-board Sunrail on Heltec WiFi LoRa 32 V3

The older Bluetooth monitor is now built with `pio run -e heltec_v3_ble`. For the default Heltec target see [Wired controller](Heltec-Wired.md).

This experimental build uses one ESP32-S3, the built-in OLED, the original JBD Bluetooth adapter and a SmartSolar VE.Direct pigtail with a bidirectional ADuM1201 interface. It needs no Linux host, external radio, I/O expander or second MCU at the station. The two device links are **read-only**. The browser can save station settings. There is no relay control, BMS switching, charger setting change or OTA upload. The WROOM firmware, pin assignments and update packages are incompatible.

## First bench test

1. Confirm a WiFi LoRa 32 V3 with ESP32-S3, 8 MB flash, SX1262 and SSD1306. The HTIT-WB32LAF marking alone cannot settle the radio variant. Keep all external wiring disconnected. Back up existing firmware, configuration and any Meshtastic identity and channel information privately. Installing Sunrail replaces the board's existing application and may replace its partition map.
2. Use PlatformIO from this branch. Build with `pio run -e heltec_v3_ble`. For a confirmed spare V3 board only, use the PlatformIO upload target for the same environment over USB. Do not mix binaries from different builds or use the WROOM installer. Never flash through the charger or BMS harness.
3. Open the V3 USB serial console at 115200. Save the generated setup network key and separate admin password privately. If missed, send `RESET-LOGIN` on a line by itself to replace both access keys. Join the Sunrail access point and visit **http://192.168.4.1/** as admin. Only use a trusted network. The local console uses HTTP.
4. With the installation safely shut down per its manuals, remove the old ESP32 BMS serial harness completely, including ground. Restore the original matching plug-in Bluetooth module in its intended orientation. Never parallel a second host with it. No BMS wire, including battery negative, goes to a Heltec GPIO or its ground. Follow the manufacturer's sequence for restoring power.
5. Close other BMS apps. In **Settings → JBD Bluetooth**, scan for nearby modules advertising service FF00. Explicitly select the correct address, verify the address type and save. Manual entry supports public and static random addresses. The monitor never selects the closest pack. Discovery is available on the setup AP with polling disabled. To change modules, first turn polling off and save. Hold BOOT for three seconds after startup to reopen the AP.
6. Check pack voltage, current sign, four cell voltages, both NTC readings and the protection mask against independent readings. Opening the phone app may require disabling polling temporarily. A module requiring a vendor unlock or rotating addresses needs additional compatibility work. Stale battery values expire in six seconds and a detected disconnect clears them. Unplug USB before connecting VE.Direct.

## Isolated SmartSolar 100/30 port

Use **one ADuM1201** with independent supplies for each side. It replaces the common-ground level converter. Verify the [isolator package and pinout](https://www.analog.com/media/en/technical-documentation/data-sheets/adum1200_1201.pdf) and [Victron connector drawing on page 2](https://www.victronenergy.com/upload/documents/VE.Direct-Protocol-3.34.pdf). Map the disconnected pigtail by continuity, accounting for the mating view. Ignore wire colors. Follow manufacturer shutdown and startup procedures. Verify both pins use normal UART operation before connecting anything. Alternate remote on/off or PWM functions must be ruled out.

| Heltec V3 | ADuM1201, side 1 | ADuM1201, side 2 | Victron pin |
|---|---|---|---|
| 3V3 | 1 VDD1 | 8 VDD2 | 4 verified +5 V |
| GPIO4 RX | 2 VOA | 7 VIA | 3 TX |
| GPIO5 TX | 3 VIB | 6 VOB | 2 RX |
| GND | 4 GND1 | 5 GND2 | 1 GND |

The two sides of each supply row are separate. **Do not jumper the grounds or supply rails together.** Fit a 100 nF ceramic capacitor at each supply pair and a 10 kΩ pull-up to 3V3 on the Heltec TX line. Check for components or shared grounds on assembled modules. Pin 4 of VE.Direct only powers the charger side of the isolator. Check the total including any LEDs against [Victron's limit](https://www.victronenergy.com/live/vedirect_protocol:faq) of 10 mA average and 20 mA for 5 ms. Never power the Heltec from that port.

Check for advancing valid frame counters in Diagnostics. Compare PV voltage, power, charger output current and available temperature data with VictronConnect. History fills incrementally. The second ADuM1201 is a spare with this Bluetooth build. The [wired build](Heltec-Wired.md) uses both modules after verifying the BMS interface supply and logic levels.

## Eight optional feedback inputs

Enable **Settings → Discrete feedback** only with a dedicated 3.3 V MCP23017 installed. Strap A2, A1 and A0 low for address 0x20, hold RESET high and verify the board's I²C pull-ups go to 3.3 V. Connect Heltec 3V3 and GND to logic power, GPIO47 to SDA, GPIO48 to SCL. The expansion bus runs at 100 kHz separately from the OLED. No interrupt wire is needed. Keep I²C inside the enclosure.

| MCP23017 | Use |
|---|---|
| GPA0, GPA1, GPA2, GPA3 | DI 1, 2, 3, 4 |
| GPB0, GPB1, GPB2, GPB3 | DI 5, 6, 7, 8 |
| GPA4–7, GPB4–7 | Reserved for future outputs, leave field wiring disconnected |

GPA7 and GPB7 are output-only per the [Microchip data sheet](https://ww1.microchip.com/downloads/aemDocuments/documents/APID/ProductDocuments/DataSheets/MCP23017-Data-Sheet-DS20001952.pdf). The monitor leaves the chip at power-on defaults and only selects register addresses for reading. Power-cycle a previously configured expander with external wiring disconnected before commissioning. Provide defined levels on unused floating inputs too.

* For a **local isolated dry contact** rated for low-level switching, pull the input to 3V3 through 10 kΩ and connect the contact from input to logic ground. Closed reads active. Use a separate resistor for each channel. Fit pull-ups on all eight inputs, including spares. A bussed resistor array can save space.
* For **powered DC feedback**, keep field return isolated from logic ground. A [Toshiba TLP291-4](https://toshiba.semicon-storage.com/us/semiconductor/product/isolators-solid-state-relays/detail.TLP291-4.html) fits four phototransistor channels in a 10.3 × 7 mm package. Put each collector on its pulled-up input and each emitter on logic GND. On the field side use a current-limiting resistor per LED. For clean, fixed-polarity 12–14.6 VDC use 1.8 kΩ, ¼ W per channel as a bench starting point, about 6–7.4 mA with a 1.2 V LED drop. Provide reverse protection across each LED and appropriate field surge protection for the installation. Verify source drive, off-state leakage, temperature margins and logic levels before use. These values do not cover 24 V, long exposed runs or AC.
* For **inverter AC proof**, use the isolated low-voltage dry contact of a suitably rated AC voltage monitor. Never bring mains onto the expander or DC optocoupler circuit. The inverter modular remote jack has no verified pin assignment. Do not bridge its pins. Heater thermostat and thermal fuse protection must remain independent of software. Feedback is indication only.

The dashboard shows active, open or unknown. The firmware polls every 20 ms with 50 ms per-contact debounce. These are status inputs, unsuitable for pulse counting or safety trips. A failed read clears validity. After a gap over 250 ms, readings must settle again. MQTT publishes to the base topic plus `/inputs` on changes (limited to four attempts per second) and periodically. The same information appears under `d.inputs` in `/api/live`. A valid mask uses bit 0 for DI 1. Lost I²C produces `ok=false`, a null mask and null channel values. An open wire can look like an open contact. Monitor gateway availability and message age separately.

## Power and outputs

For independent power later, check the exact label against the [Mornsun data sheet](https://www.mornsun-power.com/public/uploads/pdf/URB_YMD-10WR3.pdf). URB2405YMD-10WR3A4S has a 9–36 V input and an isolated 5 V, 2 A output. Use a properly protected branch on the protected system bus and verify the converter, polarity, isolation and board power input before use. Keep input and output returns separate. Check for paths through USB shields, antennas, bench equipment, relay supplies and chassis. Disconnect field wiring before USB programming.

Leave the eight-relay board, inverter jack and heater disconnected. Future relay work depends on the actual trigger circuit, supply, idle state, contact rating and independent safety cutoffs. No inference about an unknown remote input can be made from the connector shape.

## Local telemetry

The existing dashboard, [MQTT telemetry](Telemetry.md), energy estimates, configurable NTP server, history and diagnostics run on the V3. For the battery the station only polls JBD status (03) and cells (04) via FF02 and FF01 notifications. Only VE.Direct identification and GET requests are emitted. MQTT is publish-only on this target. Use a private local network and a dedicated publish-only account. Browser setup for this build does not offer broker TLS. Keep keys and device addresses out of version control and support logs.

No physical wiring, BLE pairing, display, RF range or electrical behavior has been verified on a real board.

## Optional onboard Meshtastic reports

The mesh environment now uses the [wired controller](Heltec-Wired.md). Its wiring supersedes the Bluetooth monitor instructions above.

There is a second source build for this same board, `pio run -e heltec_v3_mesh`. It runs the web and MQTT monitor plus [libmeshtastic-leaf](https://github.com/Meshtastic-Solutions/libmeshtastic-leaf) on the same ESP32-S3 and uses the built-in SX1262 over SPI. The CI workflow compiles this variant without distributing the combined binary. The optional dependency is GPL-3.0-only. Review its license and all dependencies before redistribution. The plain heltec_v3_ble artifact has no mesh transmitter.

* This is a leaf station. It sends compact text reports on a private channel. There is no routing, phone client, inbound command path or support for the stock Meshtastic configuration app on this firmware. A compatible receiving node is still needed at the other end.
* The radio is disabled on first use. Confirm the high-band board and matching antenna before enabling RF. Mount the antenna first. Use a compatible receiver configured for US LongFast, an explicit matching frequency slot and a channel named Sunrail with a fresh random 32-byte private key and standard channel encryption. Disable MQTT bridging on that channel. Generate the key privately. Never put it into source, CI, screenshots, logs or chat.
* With the equipment wiring disconnected, use the local 115200 USB serial console without logging. Enter `MESH-US <slot> <64 hexadecimal characters>` as one line with the angle-bracket fields replaced. The slot is the receiver's one-based frequency slot (1–104), independent of its channel index. The last field is the exact 32-byte channel key in hexadecimal, not base64. The command stores the settings locally and restarts. The key is in device flash. There is no automatic public-channel fallback. Send `MESH-OFF` to disable and restart. Settings persist across power cycles. Disconnect USB before reconnecting the bench harness.
* The output is limited to a 10 dBm request, two hops, 15-minute reports and a two-minute minimum between attempts after protection or fault changes. Both sources stale suppresses reports. Missing individual readings show a question mark. Diagnostics counts messages accepted for sending or refused locally. Only reception by another node confirms delivery. A lost message or transient alarm can go unnoticed. Never rely on this link for protection or unattended switching.
