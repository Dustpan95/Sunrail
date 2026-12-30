# One-board Sunrail on Heltec WiFi LoRa 32 V3

This experimental build uses one ESP32-S3, the built-in OLED, the original JBD Bluetooth adapter and a SmartSolar VE.Direct pigtail. It needs no Linux host, external radio, I/O expander or second MCU at the station. The two device links are **read-only**. The browser can save station settings. There is no relay control, BMS switching, charger setting change or OTA upload. The WROOM firmware, pin assignments and update packages are incompatible.

## First bench test

1. Confirm a WiFi LoRa 32 V3 with ESP32-S3, 8 MB flash, SX1262 and SSD1306. The HTIT-WB32LAF marking alone cannot settle the radio variant. Keep all external wiring disconnected. Back up existing firmware, configuration and any Meshtastic identity and channel information privately. Installing Sunrail replaces the board's existing application and may replace its partition map.
2. Use PlatformIO from this branch. Build with `pio run -e heltec_v3`. For a confirmed spare V3 board only, use the PlatformIO upload target for the same environment over USB. Do not mix binaries from different builds or use the WROOM installer. Never flash through the charger or BMS harness.
3. Open the V3 USB serial console at 115200. Save the generated setup network key and separate admin password privately. If missed, send `RESET-LOGIN` on a line by itself to replace both access keys. Join the Sunrail access point and visit **http://192.168.4.1/** as admin. Only use a trusted network. The local console uses HTTP.
4. With the installation safely shut down per its manuals, remove the old ESP32 BMS serial harness completely, including ground. Restore the original matching plug-in Bluetooth module in its intended orientation. Never parallel a second host with it. No BMS wire, including battery negative, goes to a Heltec GPIO or its ground. Follow the manufacturer's sequence for restoring power.
5. Close other BMS apps. In **Settings → JBD Bluetooth**, scan for nearby modules advertising service FF00. Explicitly select the correct address, verify the address type and save. Manual entry supports public and static random addresses. The monitor never selects the closest pack. Discovery is available on the setup AP with polling disabled. To change modules, first turn polling off and save. Hold BOOT for three seconds after startup to reopen the AP.
6. Check pack voltage, current sign, four cell voltages, both NTC readings and the protection mask against independent readings. Opening the phone app may require disabling polling temporarily. A module requiring a vendor unlock or rotating addresses needs additional compatibility work. Stale battery values expire in six seconds and a detected disconnect clears them. Unplug USB before connecting VE.Direct.

## VE.Direct bench wiring

A shared-ground shifter converts logic levels. It provides **no galvanic isolation**. Victron recommends isolated interfaces because its UART has little protection. This limited bench test uses only one wired reference. Start with the Heltec running on its own charged board battery, no USB, grounded test leads, other supplies, relays or other signal connections. Keep the BMS wireless. If those conditions cannot be maintained, leave VE.Direct unplugged. This is not a permanent isolation design.

Use the [Victron connector drawing on page 2](https://www.victronenergy.com/upload/documents/VE.Direct-Protocol-3.34.pdf) to identify the socket and map the unplugged pigtail by continuity. The mating view can appear reversed. Ignore wire colors. Only measure resistance on disconnected, unpowered parts. Check that the converter is the common BSS138 type with shared GND and 10 kΩ pull-ups. Identify LV and HV supply pads separately from the numbered signal pads. Confirm normal UART functions on both Victron pins. Configurable remote or PWM functions must be ruled out before connecting anything.

| SmartSolar 100/30 socket | Shifter high side | Shifter low side | Heltec V3 |
|---|---|---|---|
| Pin 1 GND | GND | GND | GND |
| Pin 3 TX | HV1 | LV1 | GPIO4 RX |
| Pin 2 RX | HV2 | LV2 | GPIO5 TX |
| Pin 4 verified +5 V | HV supply only | LV supply | Board 3V3 |

The last row lists **two separate supplies**. Never jumper HV and LV together. Pin 4 only feeds the verified high-side pull-ups. The [Victron limit](https://www.victronenergy.com/live/vedirect_protocol:faq) is 10 mA average and 20 mA for 5 ms. Two 10 kΩ pull-ups at 5 V draw at most 1 mA together. Count any board LEDs or other loads. Never power the Heltec from that pin. Never connect pack voltage to the shifter or 5 V to a GPIO. Avoid driving an unpowered device through the signal lines. Follow the equipment shutdown and startup instructions before rewiring.

Keep the harness short. Verify logic levels, idle high, edges and framing at 19200 8N1 with appropriately isolated instrumentation. A USB scope can introduce another ground. Inspect **Diagnostics** for advancing valid frame counters. Check PV volts, power, output current, temperatures when supported and daily history against VictronConnect. Unsupported readings stay unavailable. The first ten readings are prioritized and the history fills incrementally.

## Power and outputs

For independent power later, check the exact label against the [Mornsun data sheet](https://www.mornsun-power.com/public/uploads/pdf/URB_YMD-10WR3.pdf). URB2405YMD-10WR3A4S has a 9–36 V input and an isolated 5 V, 2 A output. Use a properly protected branch on the protected system bus and verify the converter, polarity, isolation and board power input before use. Keep input and output returns separate. Check for paths through USB shields, antennas, bench equipment, relay supplies and chassis. Never attach a computer or a second supply while testing this shared-ground link.

Leave the eight-relay board, inverter jack and heater disconnected. Future relay work depends on the actual trigger circuit, supply, idle state, contact rating and independent safety cutoffs. No inference about an unknown remote input can be made from the connector shape.

## Local telemetry

The existing dashboard, [MQTT telemetry](Telemetry.md), energy estimates, configurable NTP server, history and diagnostics run on the V3. The station only polls JBD status (03) and cells (04) via FF02 and FF01 notifications. Only VE.Direct identification and GET requests are emitted. MQTT is publish-only on this target. Use a private local network and a dedicated publish-only account. Browser setup for this build does not offer broker TLS. Keep keys and device addresses out of version control and support logs.

No physical wiring, BLE pairing, display, RF range or electrical behavior has been verified on a real board.

## Optional onboard Meshtastic reports

There is a second source build for this same board, `pio run -e heltec_v3_mesh`. It runs the web and MQTT monitor plus [libmeshtastic-leaf](https://github.com/Meshtastic-Solutions/libmeshtastic-leaf) on the same ESP32-S3 and uses the built-in SX1262 over SPI. The CI workflow compiles this variant without distributing the combined binary. The optional dependency is GPL-3.0-only. Review its license and all dependencies before redistribution. The plain heltec_v3 artifact has no mesh transmitter.

* This is a leaf station. It sends compact text reports on a private channel. There is no routing, phone client, inbound command path or support for the stock Meshtastic configuration app on this firmware. A compatible receiving node is still needed at the other end.
* The radio is disabled on first use. Confirm the high-band board and matching antenna before enabling RF. Mount the antenna first. Use a compatible receiver configured for US LongFast, an explicit matching frequency slot and a channel named Sunrail with a fresh random 32-byte private key and standard channel encryption. Disable MQTT bridging on that channel. Generate the key privately. Never put it into source, CI, screenshots, logs or chat.
* With the equipment wiring disconnected, use the local 115200 USB serial console without logging. Enter `MESH-US <slot> <64 hexadecimal characters>` as one line with the angle-bracket fields replaced. The slot is the receiver's one-based frequency slot (1–104), independent of its channel index. The last field is the exact 32-byte channel key in hexadecimal, not base64. The command stores the settings locally and restarts. The key is in device flash. There is no automatic public-channel fallback. Send `MESH-OFF` to disable and restart. Settings persist across power cycles. Disconnect USB before reconnecting the bench harness.
* The output is limited to a 10 dBm request, two hops, 15-minute reports and a two-minute minimum between attempts after protection or fault changes. Both sources stale suppresses reports. Missing individual readings show a question mark. Diagnostics counts messages accepted for sending or refused locally. Only reception by another node confirms delivery. A lost message or transient alarm can go unnoticed. Never rely on this link for protection or unattended switching.
