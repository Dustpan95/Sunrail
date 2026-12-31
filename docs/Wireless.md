# Optional wireless integrations

All new options start off. Use the existing admin session on a trusted local network. These are read-only sensors. They do not enable new command paths, bypass interlocks or replace the wired data used for equipment decisions. Normal LAN management and MQTT remain available. The C6 can monitor a JBD over BLE even though its Victron-only profile has no wired BMS.

## Choose one OTA image

| Board | Standard image | Alternatives in the release ZIP under `radio/` |
| --- | --- | --- |
| ESP32-C6 Victron | MQTT discovery and BLE | `Sunrail-esp32-c6-victron-zigbee.sru` or `Sunrail-esp32-c6-victron-matter.sru` (Wi-Fi or Thread) |
| Heltec WiFi LoRa 32 V3 | MQTT discovery, BLE and [Meshtastic](Heltec.md#optional-onboard-meshtastic-reports) | `Sunrail-heltec-v3-matter.sru` (Wi-Fi and Meshtastic) |
| ESP32-WROOM Victron and Full | MQTT discovery | None with the current 4 MiB layout |

All alternative images support MQTT discovery. The separate builds keep both OTA slots and the existing storage layout. A combined image would strain flash and RAM. The C6 shares its 2.4 GHz radio between Wi-Fi, BLE and 802.15.4. Only the C6 has native Thread and Zigbee here. Even the smaller WROOM BLE prototype exceeded the 1,310,720-byte slot. Both WROOM profiles keep LAN OTA.

Install the standard image first on a new board. To switch, use **Settings → Firmware & updates** with the matching board's `.sru`. Check the ZIP's internal SHA256SUMS first. Under **Settings → Wireless integrations**, enable the desired mode, save and let the board restart. Only supported options appear. Return to the standard image to use BLE monitoring again. Review selections after changing images. Stored credentials may survive a switch.

## Home Assistant

1. Set up [Home Assistant MQTT](https://www.home-assistant.io/integrations/mqtt/) and configure the same broker in Sunrail. Grant publish access to the device's telemetry and `homeassistant/sensor/+/config` topics. Use the default Home Assistant discovery prefix.
2. Enable **Home Assistant MQTT discovery** and save. Check MQTT devices in Home Assistant. Retained configuration lets later subscribers discover each sensor. The source must provide fresh data for live readings.
3. Before replacing the broker, turn discovery off while connected to the original broker and let the device clear its retained entries. Check removal in Home Assistant.

The wired charger has 11 sensor definitions. Wired BMS adds four, JBD BLE four and Victron BLE six where enabled. Unavailable readings depend on model and serial mode. Sources use separate `victron/live`, `bms/live`, `jbd_ble/live` and `victron_ble/live` suffixes under your configured base. Avoid double counting wireless and wired measurements in energy dashboards.

## Bluetooth LE

Use **Scan for BLE devices** (10 seconds) and check the address against your equipment. Enable either monitor or both and save. Scan presence alone cannot prove protocol compatibility.

- **JBD** uses FF00 service, FF01 notifications and FF02 requests for basic and cell data (03/04). Close other apps holding the BLE connection. Use the discovered address type or select Public or Random manually. Modules requiring a proprietary unlock or rotating private addresses may not work.
- **Victron solar charger** uses passive [Instant Readout](https://www.victronenergy.com/media/pg/VictronConnect_Manual/en/instant-readout.html) advertisements (record 01). Enable it in VictronConnect and copy the 32 hexadecimal characters from Product info → Encryption data. Select the charger's Bluetooth address. The advertisement key differs from the pairing PIN. The dashboard masks saved keys. Use **Forget advertisement key** to remove it with monitoring disabled. Protect the LAN and device storage. Local HTTP and ordinary NVS do not provide end-to-end secret protection.

## Zigbee end device on C6

1. Select **Zigbee end device**, save and reconnect to the dashboard. Sunrail joins an existing Zigbee network and does not route other devices.
2. For Zigbee2MQTT, review and install [sunrail.mjs](../integrations/sunrail.mjs) as an [external converter](https://www.zigbee2mqtt.io/advanced/more/external_converters.html) if needed. The converter maps the two DC endpoints to six named measurements. Follow your version's policy for external JavaScript. ZHA may pair without exposing every DC value.
3. In Zigbee2MQTT open **Permit join** and optionally [select the nearby router](https://www.zigbee2mqtt.io/guide/usage/pairing_devices.html). In ZHA use **Add device**. A standard Wi-Fi access point cannot admit a Zigbee device.
4. Click **Join Zigbee network** in Sunrail. Watch the 120-second search (channels 11–26), then verify **Joined** and the channel. Close admission after joining. Router selection helps steer joining. The Zigbee network determines the final parent.
5. If the search expires, enable admission again and retry. A saved network rejoins after reboot. To move networks remove the device on the old coordinator, choose **Forget Zigbee network** and confirm. The gateway restarts and replaces old Zigbee credentials on the next deliberate join.

The device advertises Sunrail / Sunrail-DC. HA Electrical Measurement (0x0B04) exposes solar input on endpoint 1 and charger output on 2. Voltage is in 0.01 V, current in 0.1 A and power in W. Invalid values use -32768. The converter maps them to null. The converter binds, configures 5–60 second reporting and reads initial values.

## Matter

Choose **Matter over Wi-Fi** on a local IPv6-enabled LAN or **Matter over Thread** on C6 with a Thread border router and compatible controller. Save, reconnect and click **Show pairing code** during the commissioning window. Enter the temporary code in the controller. Keep a phone nearby for Bluetooth commissioning when required. Treat the code as private. Restart an uncommissioned board for a fresh window and code. Remove the accessory through the controller before changing networks. The management dashboard still requires Wi-Fi.

This experimental build exposes two read-only Matter contact sensors. Contact 1 closes on fresh, healthy charger telemetry with error zero. Contact 2 closes when fresh solar power is positive. Stale charger data opens both. Use MQTT or Zigbee for numeric readings. Controller acceptance of development credentials, Wi-Fi coexistence and real pairing still require bench testing.

## API and verification

The configuration response exposes `radioFeatures` as a mask (BLE 1, Zigbee 2, Matter Wi-Fi 4, Matter Thread 8). `radioMode` is a separate enum (off 0, Zigbee 1, Matter Wi-Fi 2, Matter Thread 3). Set `haDiscovery`, `jbdBle`, `jbdAddr`, `jbdType`, `vicBle`, `vicAddr` and write-only `vicKey` through the normal settings form. Authenticated local POST `/api/radio` accepts one action such as `{"action":"join"}`. Other actions are `forget`, `scan` and `code` where available. Use the dashboard's normal request protections. Status appears under `wireless` for active integrations.

CI builds all seven images. Tests use simulated devices, protocol samples, browser fixtures, a loopback broker and Zigbee2MQTT converter tests. Before relying on radio data, compare measurements against the charger and battery apps, check reconnect and stale readings, verify LAN OTA during normal use and test pairing with your coordinator or controller. No physical radio testing or certification is implied.
