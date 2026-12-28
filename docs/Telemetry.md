# Telemetry contract · v0.4.0

See [signed commands and response topics](MQTT-Control.md) for optional control. Use a unique base topic per gateway. The default is `solar`. All data messages are non-retained QoS 0. The status marker is retained, with a QoS 1 Last Will. A successful local send does not prove that a subscriber received the message. Expire data at the consumer after at least three publish periods and check each payload's quality. Broker reconnect immediately schedules current live data and diagnostics, followed by a history pass. There is no persistent real-time queue.

The five-entry queue is nonblocking. Before sending, the publisher drops messages from a previous connection or queued for at least three seconds. This limits the queue delay, not end-to-end delivery time. A full queue drops a live snapshot and retries an unqueued history day on the next available history interval. The diagnostic `drops` counter includes failed enqueues, serialization failures, discarded messages at dequeue and failed publishes. A queue reset on reconnect discards buffered entries without counting them.

If either serial link expires, its live topic continues to report `ok: false` while MQTT is online. The other link keeps polling. Cached totals and history are withheld from MQTT while charger telemetry is stale. Publishing daily records also requires a valid day 00 read within two minutes. A changed day sequence or a recovered day 00 after that timeout invalidates the other offsets and restarts history acquisition and publishing. The local history API can still show cached records during an outage. Check `history_age_s` in diagnostics.

| Suffix below the base topic | Cadence | Contents |
|---|---|---|
| availability | On broker connect or unexpected disconnect | Plain text online or offline for the gateway |
| victron/live | 1–300 seconds, default 5 | Live values, controller parameters, output and load estimates, quality |
| bms/live | Same, when enabled | Pack and cells, net current positive for charging |
| diagnostics | 30 seconds | Wi-Fi, broker, heap, uptime, product, last errors, VE and JBD counts |
| victron/total | 30 seconds when cached | Lifetime and resettable counters, extrema and fault list |
| victron/history/00 through victron/history/30 | On connect and every 15 minutes, staggered | Available cached day records, indexed by relative age |

Example listener, using a client already configured for the broker:

```sh
mosquitto_sub -h BROKER -t 'solar/#' -v
```

## Reading the numbers

- `ms` in live messages is a 32-bit uptime tick, not UTC. Use a receive timestamp in the historian. `ok` for the charger requires recent PV voltage and power plus output voltage and current. Internal sensor ages use a 64-bit monotonic clock so old readings cannot become fresh again after a 32-bit wrap. A charger with an active error can still report good data.
- See [the field map](../include/Registers.h) for IDs, widths and scaling. Each register is read independently, so an entire JSON message is not a simultaneous physical sample. One fast cycle is nominally 980 ms, longer on timeouts. Fast values expire at 8 seconds, background values at 150 seconds and JBD data at 6 seconds. A failed response invalidates its field. Missing, null or expired values must not be recorded as zero.
- `pv_a` is register 0xEDBD. When unavailable, `pv_a_est` can be calculated from PV watts divided by PV volts above 1 V. `out_w` is charger volts times output amps. `eff_pct` is the output-to-input ratio when input power is at least 10 W. Non-synchronous samples can temporarily exceed 100%.
- `load_w` is BMS volts times (charger amps minus net battery amps) with current reports within 2.5 seconds. Assumes a single charging source, common DC bus and the BMS seeing every battery amp. Includes inverter input losses. Negative estimates are not clamped. Compare at steady state before using for energy accounting.
- `stage` includes 0 idle, 2 fault, 3 bulk, 4 absorption and 5 float. `tracker` includes 0 off, 1 limited and 2 tracking. See [Victron's protocol](https://www.victronenergy.com/upload/documents/BlueSolar-HEX-protocol.pdf) for error and state definitions.
- JBD data uses basic status (03) and cell list (04). Cell values are millivolts. `fets` bits 0 and 1 report charge and discharge enables. `protect` and `balance` are raw masks. Verify your BMS revision before relying on decoded labels.
- History is cached in volatile memory. The controller sequence wraps at 365. Day 00 is today at the last successful read. Never use offset or sequence alone as a permanent date key. The daily record includes Wh, peak W, min/max battery V, maximum PV V and charge A, charge-stage minutes, and four error slots. Capture time and controller rollover matter when backfilling. Check history_age_s before using cached values. No per-second backfill is possible.

## Local API

All routes require the device login. The dashboard does not need an Internet connection. GET routes:

| Path | Body |
|---|---|
| /api/live | Object with v (controller), b (pack) d (diagnostics) and control (manual charger request status) |
| /api/config | Station settings with password fields omitted |
| /api/history | Total summary and populated daily rows |
| /api/registers | Arrays of ID, field, value, flag and last reply age in ms |

Register flags are −1 waiting, −2 no value or wrong width, −3 timeout, 0 accepted, 1 unknown ID, 2 unsupported, and 4 parameter error or empty day. Check value age as well. Positive flags on optional registers are expected on some versions.

POST requests require the custom header `X-Sunrail: 1`. Use the dashboard to submit a complete configuration to /api/config (restart required) or request a fresh history pass via /api/rescan. Blank passwords keep the stored value unless the matching clear checkbox is selected. No endpoint accepts arbitrary serial commands.

POST /api/scan starts or polls a Wi-Fi scan (202 while pending, then up to 24 SSIDs with RSSI and open status). POST /api/restart restarts without saving. POST /api/ota accepts the complete .sru file as the raw request body with `Content-Type: application/octet-stream` and a matching Content-Length. This replaces the 0.2.0 multipart API. Only the authenticated, physically armed maintenance AP accepts updates. Use the UI served by the installed firmware. See [Updates](Updates.md). Firmware diagnostics include version, slot, image_bytes, slot_bytes, pending, maintenance and ota_open.

### Charger switch

Use [the maintenance procedure](Control.md). An authenticated maintenance AP client receives a short-lived challenge under `control.challenge` in the live response. The dashboard sends a JSON POST to `/api/charger` with exactly a Boolean `enable` and unsigned integer `challenge`. The challenge expires after 30 seconds and is consumed on acceptance. There is a five-second interval between accepted requests. The control object is excluded from dashboard exports and MQTT.

HTTP 202 starts checks. Only the subsequent `control.status` reports the outcome. Inspect `control.busy`, `v.mode`, `v.stage` and `v.out_a` before proceeding. A 400 indicates malformed input, 403 indicates missing authorization or wrong interface and 409 indicates a stale challenge, unavailable telemetry, battery block, busy transaction or cooldown. Never automatically retry. The AP and physical button complement HTTP authentication. HTTP itself is unencrypted.


POST /api/output accepts a supported BMS or inverter operation in `op` and the numeric local challenge under the same maintenance and authentication checks. It uses a different challenge from MQTT. Check `control.bms_status`, `b.fets` and `d.relay` after submission. With BMS polling enabled, `b.model` is the last queried hardware name when available. A new identity check is mandatory before switching.
