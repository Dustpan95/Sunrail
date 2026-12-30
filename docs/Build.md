# Build list and commissioning

Sunrail WROOM profiles · ESP32-WROOM-32 development board · SmartSolar MPPT 100/30 · optional JBD UART BMS

Monitoring is read-only by default. Review the [manual charger control procedure](Control.md) before using maintenance mode. Keep all charger, BMS, fuse and disconnect protections independent of the ESP32. First test with the two data cables unplugged. Back up the existing application and flash before replacing firmware. Do not publish a board backup because it can contain credentials.

## Parts for one gateway

| Qty | Part | Selection and use |
|---:|---|---|
| 1 | ESP32-WROOM-32 development board | Reuse an original ESP32 board with 4 MB flash, a USB serial bridge and four free GPIOs. The pin map targets WROOM, not WROVER with PSRAM, C3 or S3. |
| 1 | Four-wire VE.Direct cable | Use one connector as a pigtail. A short straight cable such as the 0.3 m size works if it reaches. Identify pins by continuity, never by wire color. |
| 1 | Analog Devices ADuM1201ARZ | SOIC-8, 1 Mbps, one signal each direction. The ADuM1200 has the wrong direction arrangement. An assembled bidirectional module is fine if it keeps both grounds and both supply rails independent. |
| 1 | SOIC-8 breakout or PCB | Separate copper on both sides of the barrier. Omit if using an assembled board. |
| 2 | 100 nF, X7R ceramic, 16 V or higher | Put one directly at each supply pair. Check for existing bypass caps on a module. |
| 1 | 10 kΩ resistor | Bias the ESP32 TX line to 3.3 V while the MCU starts. |
| 1 | Existing JBD/Overkill serial harness | Confirm TTL levels and grounding on the particular BMS. If the interface is not already 3.3 V safe and isolated, add a second appropriately powered isolated UART interface. Do not connect RS-232 or RS-485 directly. |
| 1 | Regulated 5 V supply, ≥1 A continuous | Existing isolated USB adapter or a DC/DC converter rated over the entire battery operating range. See isolation check below. |
| 1 set | Enclosure, terminals, strain relief, insulated wire, standoffs, data USB cable | Nonmetallic around the onboard antenna. Use a suitably protected low-voltage branch with source-side overcurrent protection sized for the wire and converter. |

For inverter control add a compatible isolated dry-contact relay driver, supply, suppression and inactive bias. Read [inverter remote requirements](Control.md#inverter-remote) first. The optional GPIO defaults to 25 with relay operation disabled.

See the [add-on parts, pin assignments and heater commissioning procedure](Automation.md) for probes, automation outputs, metering, RTC, display and FRAM.

## Wiring

Disconnect sources following the equipment manuals before wiring. The only Victron connection is the low-voltage communications port. Never land PV wiring on the gateway. Check the connector orientation against the [VE.Direct specification, page 2](https://www.victronenergy.com/upload/documents/VE.Direct-Protocol-3.34.pdf) or the current revision on the [technical documents page](https://www.victronenergy.com/support-and-downloads/technical-information). Use pin numbers, not a guessed left-to-right order.

| ESP32 side | ADuM1201 pin | Direction through isolator | ADuM1201 pin | VE.Direct side |
|---|---|:---:|---|---|
| 3V3 | 1 VDD1 | separate supplies | 8 VDD2 | 4 Power + (5 V on standard MPPT) |
| GPIO16, UART2 RX | 2 VOA | ← | 7 VIA | 3 TX |
| GPIO17, UART2 TX | 3 VIB | → | 6 VOB | 2 RX |
| ESP GND | 4 GND1 | keep separate | 5 GND2 | 1 GND |

Place C1 across pins 1–4, C2 across 8–5 and the 10 kΩ from pin 3 to pin 1 of the isolator. The VE.Direct power pin supplies only the charger-facing isolator electronics. Its limit is 10 mA average and 20 mA for 5 ms. Never feed the ESP32 from it. Confirm the actual supply before plugging in. The isolated domains must not be bridged by the PCB, a USB shield, a grounded oscilloscope clip or another accessory.

**Battery return check.** The BMS serial ground may reference cell negative (B−). A non-isolated converter supplied from protected pack negative (C− on the SP04S020, sometimes P−) can bridge a low-side BMS through the UART ground. Check the vendor wiring and isolation with all sources removed. If uncertain, isolate the BMS UART as well. A VE.Direct isolator alone does not break that other path. Keep the gateway supply on the protected side. Avoid paralleling USB power and an external 5 V input unless the board specifically permits it.

| ESP pin | JBD interface, through appropriate isolation |
|---|---|
| GPIO26, UART1 RX | BMS TX |
| GPIO27, UART1 TX | BMS RX |
| 3V3 and ESP GND | Logic-side power and return only |
| GPIO1 and GPIO3 | Reserved for USB diagnostics and flashing |

## First start

1. With both serial harnesses disconnected, back up the working ESP32. Check the actual flash size with esptool. For a verified 4 MB board using esptool 4, one example is `python -m esptool --chip esp32 --port PORT read_flash 0 0x400000 original.bin`. Save privately. Keep your source and broker mapping as well.
2. Install PlatformIO and follow the README. Open the 115200 baud serial monitor. On first boot, record the randomly generated admin password and separate setup network password. If the first message was missed, send `RESET-LOGIN` followed by a newline over USB. This rotates both passwords and restarts. Record both keys. They survive normal restarts.
3. Join the printed sunrail network. Open **http://192.168.4.1** with username **admin**. Select **Scan Wi-Fi** or enter the Wi-Fi details manually, MQTT host, topic and port. For an initial controller-only test, disable BMS polling. Choose four distinct GPIOs even when BMS polling is off. Configure the exact pins before connecting a prewired board. Saving restarts the gateway.
4. Find the LAN address in the serial monitor or DHCP leases. Try the printed mDNS address. If station Wi-Fi stays down for 45 seconds the setup AP reappears with the saved setup key. It turns off after reconnect. HTTP Basic and MQTT are unencrypted, so restrict access to a trusted network.
5. With power isolated, install the verified interface. Set the controller's VE.Direct TX to normal communication and RX to normal serial operation. Do not override an existing hardware interlock or remote-off input. The VE.Direct port must be free. Restore power using the controller manual.
6. Expect a live reading within several seconds and allow up to a minute for background records. Compare PV voltage, PV power and output current with VictronConnect. Confirm only one client is transmitting on each serial bus.
7. Reconnect the verified BMS interface with power removed and enable it. Compare pack voltage, temperature, individual cells, net current sign and protection flags with the BMS display. Verify the sign under both load and charge.
8. Subscribe to the configured root plus `/#`. Verify the correct fields, unplug only the telemetry link under suitable safe bench conditions, and confirm stale values clear. Stop the broker to check that the local page remains usable. Repeat after a power cycle before putting the gateway in service.

## Fault isolation

| Symptom | Check |
|---|---|
| Timeouts with no valid VE.Direct frames | UART2 RX/TX direction, port settings, isolated 5 V and 3.3 V supplies, 19200 8N1, free VE.Direct connector |
| Valid frames but flagged registers | Check the product ID and firmware. Legacy fields, auxiliary equipment and unused history slots often give flags. Look at individual rows before diagnosing a wiring fault. |
| No actual panel current | Check capability register 0x0140 bit 13 and register 0xEDBD. The dashboard adds an approximation sign when using power divided by voltage. |
| Invalid JBD frames | Check for a competing Bluetooth module, baud rate, signal levels, frame variant and serial polarity. |
| No data after changing network | Read USB output, verify host and credentials, inspect Diagnostics. Broker codes 4 and 5 indicate login or authorization failure. |
| Board restarts during radio traffic | Check supply dips at the board, converter current rating, and ESP32 reset output on USB. |
| History appears incomplete | Inspect history age and run Read history again. An empty day record may be normal. Historical rows are cached in RAM. |
| Browser keeps asking for credentials | Close the authenticated session and use a fresh browser window after changing the password. Use USB login recovery if needed. |

## References

- [Victron VE.Direct FAQ, electrical levels and bus behavior](https://www.victronenergy.com/live/vedirect_protocol:faq)
- [ADuM1201 data sheet, Table 16 and PCB layout](https://www.analog.com/media/en/technical-documentation/data-sheets/adum1200_1201.pdf)
- [SmartSolar 100/30 manual](https://www.victronenergy.com/media/pg/Manual_SmartSolar_MPPT_100-30__100-50/en/configuration-and-settings.html)
- [Overkill Solar JBD serial register map](https://gitlab.com/Overkill-Solar-LLC/overkill-solar-bms-tools/-/blob/master/JBD_REGISTER_MAP.md)
