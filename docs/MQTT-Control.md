# Signed MQTT controls · Sunrail

The charger-only profile permits just `victron.read`, `victron.enable` and `victron.disable`. The remaining operations below apply to full profiles with the relevant hardware and permissions.

The gateway publishes telemetry without any command subscription by default. Enabling signed requests adds one subscription and two non-retained response topics. This is a bench candidate. No controller, BMS or inverter has been switched during development.

## Configure once

1. Review [power, isolation and the relay interface](Control.md). Confirm a separate recovery path. Verify telemetry first. Set a unique base topic for each gateway.
2. On a trusted machine generate a dedicated signing key with `python -c "import secrets; print(secrets.token_hex(24))"`. Keep it in a local password manager. Use a different key per gateway. The 48 characters are used as ASCII, without hex decoding.
3. After startup hold BOOT for three seconds and release. Join the protected maintenance AP and sign in at **http://192.168.4.1**. In Settings configure a broker, the signing key and **Accept signed MQTT commands**. Leave the individual write permissions off for the first test. Save and restart. The AP disconnects MQTT while open.
4. Allow the gateway to subscribe only to its own `command` topic. Allow it to publish its own telemetry, availability, control and response topics. Only authorized operators should publish commands. Block retained command publishes at the broker if supported.
5. Set the client environment variables `SUNRAIL_KEY`, `MQTT_USER` and `MQTT_PASSWORD` through your secret manager. Only the signing key is mandatory for the client. Do not put secrets into command payloads, Git, shell history or dashboard exports.
6. For writes, return to the maintenance AP. Select the corresponding permission for each device. BMS switching authorizes the local UI and, when signed MQTT is enabled, the broker. MQTT inverter control also requires a configured relay mode. Enabling outputs or changing active control destinations requires physical maintenance access. Normal monitoring credentials and UART settings survive an upgrade from 0.3.0.

## Reference client

Run from the repository root with Python 3.12. Replace BROKER and the base topic. The example write is for an isolated bench with a verified remote interface. Check the consequences before confirming.

```sh
python -m pip install 'paho-mqtt>=2,<3'
python tools/sunrail.py --host BROKER --root solar victron.read
python tools/sunrail.py --host BROKER --root solar bms.read
python tools/sunrail.py --host BROKER --root solar inverter.read
python tools/sunrail.py --host BROKER --root solar inverter.pulse --confirm
```

| Operation | Result |
|---|---|
| plant.read | Snapshot of automation, meter and alarm state |
| plant.ack | Acknowledge alarms. Does not clear active faults. |
| heater.off / heater.auto | Inhibit heat or return to the thermostat. There is no forced ON. |
| aux1.off / aux1.auto / aux1.hand | Off, automatic or timed Hand for auxiliary 1 |
| aux2.off / aux2.auto / aux2.hand | Same modes for auxiliary 2 |
| victron.read | Latest controller snapshot including freshness, PV, output and charger mode |
| victron.enable / victron.disable | Change the software switch and verify the mode |
| victron.limit.N | Set whole amps from 1 to the locally commissioned ceiling, e.g. `victron.limit.15` for 15 A. Both the ceiling and MQTT charger permission are required. Verify `limit_a`. |
| bms.charge_only / bms.supply_only / bms.both_on | Set both FETs together. Expected `fets` values are 1, 2 and 3 respectively. Charge only can cut power to the gateway. |
| bms.read | Latest basic pack and cell measurements, model when available |
| bms.charge_on / bms.charge_off | Request one charge FET state, preserving the observed discharge state |
| bms.discharge_on / bms.discharge_off | Request one discharge FET state, preserving the observed charge state |
| inverter.read | Relay mode, readiness, contact, pulse length, schedule state, times, minimum SOC and pending restart |
| inverter.on / inverter.off | Energize or release the maintained relay. OFF cancels scheduled restoration |
| inverter.pulse | One momentary press with automatic release |

Enable signed auxiliary commands separately on the maintenance AP. The local-only heater trip reset uses `plant.reset`. MQTT cannot reset the trip. HTTP and MQTT operator modes apply in RAM. A reboot restores commissioned Auto logic. An accepted output request can still be blocked by interlocks. See [Integrations](Integrations.md) for TLS and telemetry.

Reads return the latest acquisition snapshot. Check `data.ok` for the charger and BMS. Individual values expire as described in [Telemetry](Telemetry.md). There is no unrestricted register write, protection reset or settings upload over MQTT.

## Implement a client in Node-RED or another system

All three topics below are relative to the configured base, default `solar`. Use QoS 0 and retain false. Subscribe to both outbound topics before sending a request.

| Topic | Direction | Payload |
|---|---|---|
| control | Gateway → operator | Fresh `nonce`, `valid_ms` and write permissions. Repeated every three seconds while idle |
| command | Operator → gateway | JSON containing exactly `id`, `op`, `nonce` and `mac` as strings |
| response | Gateway → operator | Matching `id`, `op`, `result`, `detail` and a device snapshot in `data` |

Choose a new request ID of 1–24 ASCII letters, digits, dots, underscores or hyphens. Use an operation from the table. Sign the ASCII string `nonce + "\n" + id + "\n" + op` using HMAC-SHA256 with the signing key. Each separator is one LF byte. There is no trailing newline. Put the 64 lowercase hex characters into `mac`. Limit the complete JSON to 240 bytes. See [the Python implementation](../tools/sunrail.py).

Each 128-bit nonce expires after 15 seconds or one authenticated request. Reconnecting replaces the nonce. A signed request consumes it even if the operation is rejected. Wait for a new nonce after each operation. Invalid signatures, expired or duplicate requests are ignored. Monitor `refused` in diagnostics. The MQTT library does not expose the retain flag on delivery. Session rotation prevents old retained requests from executing on reconnect. A newly published retained command can still be delivered live. Never retain commands.

A `snapshot` completes a read. For a serial write, `accepted` starts checks and `verified` confirms the requested state. `rejected` or `unverified` needs local review. An `output` response reports an operator request. Check subsequent plant data for commanded state and optional inverter feedback. A timeout or missing response can occur after a physical change. Inspect the actual device before acting again. Never automatically retry a toggle.

HTTP and default MQTT are unencrypted. Enable broker TLS with a CA certificate. The HMAC authenticates requests only. It does not encrypt broker credentials or authenticate replies. Use an isolated private network, trusted broker, per-topic ACLs and VPN for off-site access. The signing key is stored in ordinary NVS. Protect physical access, backups and the maintenance AP.
