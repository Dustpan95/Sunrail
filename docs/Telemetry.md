# Telemetry contract · Sunrail

The charger-only build has no battery and combined energy data. Use `<base>/victron/live` and check Diagnostics for the running profile.

See [signed commands and response topics](MQTT-Control.md) for optional control. Use a unique base topic per gateway. The default is `solar`. All data messages are non-retained QoS 0. The status marker is retained, with a QoS 1 Last Will. A successful local send does not prove that a subscriber received the message. Expire data at the consumer after at least three publish periods and check each payload's quality. Broker reconnect immediately schedules current live data and diagnostics, followed by a history pass. There is no persistent real-time queue.

The five-entry queue is nonblocking. Before sending, the publisher drops messages from a previous connection or queued for at least three seconds. This limits the queue delay, not end-to-end delivery time. A full queue drops a live snapshot and retries an unqueued history day on the next available history interval. The diagnostic `drops` counter includes failed enqueues, serialization failures, discarded messages at dequeue and failed publishes. A queue reset on reconnect discards buffered entries without counting them.

If either serial link expires, its live topic continues to report `ok: false` while MQTT is online. The other link keeps polling. Cached totals and history are withheld from MQTT while charger telemetry is stale. Publishing daily records also requires a valid day 00 read within two minutes. A changed day sequence or a recovered day 00 after that timeout invalidates the other offsets and restarts history acquisition and publishing. The local history API can still show cached records during an outage. Check `history_age_s` in diagnostics.

| Suffix below the base topic | Cadence | Contents |
|---|---|---|
| plant | Configured interval and event changes | [Outputs, alarms, temperature and energy analytics](Integrations.md) |
| availability | On broker connect or unexpected disconnect | Plain text online or offline for the gateway |
| victron/live | 1–300 seconds, default 5 | Live values, controller parameters, output and load estimates, quality |
| energy | Same, with BMS polling enabled | Calculated watts, inverter efficiency, time quality and five energy periods |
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

## Energy totals

Subscribe to `solar/energy` (or `<base>/energy`) for a complete snapshot. The same object is available under `energy` in `GET /api/live` and dashboard JSON exports. The broker interval controls publishing only. Do not sum consecutive snapshots.

| Field | Meaning |
|---|---|
| `load_ok` | Fresh charger output and BMS samples paired within 2.5 seconds |
| `load_w` | Original signed estimate, omitted when unavailable |
| `dc_load_w` | Nonnegative DC demand in watts |
| `solar_direct_w` | Smaller of DC demand and solar supplied to the bus, in watts |
| `inverter_eff_pct`, `ac_est_w` | Configured whole percent and DC demand scaled by that efficiency |
| `clock_ok`, `recording`, `storage_error` | Usable clock, active paired sampling and last checkpoint error |
| `utc`, `local_time`, `zone`, `zone_id`, `week_start` | Unix seconds, device local display time, POSIX rule, settings index and first weekday |
| `last_60m`, `today`, `yesterday`, `week`, `month` | Each period is a JSON object or null when no intervals were measured. Periods and timestamps are omitted while the clock is invalid. |

Each period contains `dc_wh`, `ac_est_wh`, `solar_bus_wh`, `solar_direct_wh`, `solar_self_pct` and `metered_s`. Self-consumption here is **immediate** solar use as a percentage of available charger output during the same metered intervals. It excludes energy sent to storage, even if discharged later. With zero generation this percentage is null. A 240 W charger feeding 120 W of loads and 120 W into storage for one hour gives 120 Wh DC, 108 Wh estimated AC at 90%, and 50% direct self-consumption.

Use pack voltage for both solar bus power and total demand. DC demand includes inverter losses and every other load on the bus. The AC estimate assumes all of that demand feeds the inverter. An ESP32 supply, lighting or other DC load biases the estimate high. No inverter measurements or remote are required. Assume a single charger and the correct current sign. A negative balance is preserved for troubleshooting but contributes zero consumption. The charger’s independent PV yield and controller-defined day can differ from local DC bus totals.

**Time and persistence**

- Under **Settings → Energy estimates**, set `ntp` to a reachable hostname or IPv4 address (default `pool.ntp.org`, standard NTP on UDP 123). Use a trusted LAN server for an isolated installation. Station join starts background time sync. A valid device clock continues during network loss. On a cold start without time, live power works and energy waits. Check Wi-Fi, DNS and NTP reachability if the clock stays unavailable.
- The default is US Central with DST and Sunday at 00:00. Zone indices 0–7 select US Central, Eastern, Mountain, Pacific, Arizona, Alaska, Hawaii and UTC. Changing zones starts new calendar totals. Switching Sunday/Monday resets only the week. Today and yesterday follow local midnight, including 23- and 25-hour days. The month starts on the first. The last 60 minutes use UTC minute bins and prorate the oldest partial bin over its recorded span.
- Integration uses monotonic elapsed time and trapezoids between fresh pairs. Missing inputs, gaps over 3.5 seconds and large clock steps break continuity. Totals cover only recorded time. Compare `metered_s` with elapsed time to detect partial periods. No historical consumption is inferred from controller yield.
- Defaults for old configurations are 90% efficiency and the clock settings above. Set `inverterEfficiency` to 1–100 for future samples. The earlier AC energy remains unchanged. A versioned NVS record is checkpointed every 15 minutes when dirty and before normal firmware restarts. Abrupt power loss can lose the uncheckpointed interval. Storage failure leaves in-memory readings available and sets `storage_error`. A clock behind a stored UTC minute suspends calendar reporting until it catches up.

## Polling and diagnostics

For HEX polling, Sunrail uses the product ID, application version from the ping reply, and the capability word when reported. See [Victron BlueSolar HEX rev 18](https://www.victronenergy.com/upload/documents/BlueSolar-HEX-protocol.pdf) pages 4–14 and 19. Reads are filtered before a UART request is issued. Firmware numbers use packed decimal digits.

| Register | Polling rule |
|---|---|
| `0x0205` | SmartSolar 1.29 through 1.43, 8-bit off reason |
| `0x0207` | SmartSolar and MPPT RS from 1.44, 32-bit off reason |
| `0xEDFC` | Bulk time limit only before 1.42 |
| `0xEDCA` | Voltage compensation from 1.42 except for PID `0xA056` application 1.74. That combination returned flag 1 in the field. This exception is based on observation. |
| `0xEDEC` | Battery temperature from 1.30. A raw `0xFFFF` gives null with status −2. Polling continues. |

The scheduler also checks introduction dates for tracker, charging settings and history. It considers history, equalisation, BMS, adaptive mode and panel current capabilities. The 10/15/20 A chargers use estimated PV current when possible. MPPT RS uses its signed DC channel voltage/current registers. These read rules do not expand the command allowlist. C6 RX only sends no GET or SET requests.

An unexpected flag 1 or 2 on an optional GET remains visible and suspends that ID for the current attachment. A reconnect, identity change or explicit rescan allows another check. Version and model exclusions still apply. Core link and fault reads continue. Parameter errors, timeouts and missing data do not disable polling. A missing daily history record can return flag 4. Device counters apply since boot. Check `d.rejected`, `d.last_reject`, `d.last_reject_flag` and the per-register counts. A skipped read adds nothing to these counters.

## Local API

From rc6, use the existing HTTP Basic login as **admin** on the gateway's own subnet at its IP, advertised node name or .local name. HTTP is unencrypted. Keep the network trusted and the gateway off the public internet. All requests require authentication. Browser requests must use the device origin. A native client may omit Origin for ordinary API requests. LAN OTA requires a matching Origin. The maintenance AP is available for recovery. Automatic setup mode cannot operate equipment.

### SmartSolar editor

RC7 adds [GET and POST /api/victron](Victron.md#http-api) on all four profiles. A read starts a fresh snapshot. A separate POST with a valid command challenge submits an explicit set of named changes. Check the transaction result and verified values before doing anything else. The editor is local HTTP only.

### Read operations

| Path | Body |
|---|---|
| /api/live | Object with v (controller), b (pack), energy (totalizers), d (diagnostics) and control (manual charger request status) |
| /api/config | Station settings with password fields omitted |
| /api/history | Total summary and populated daily rows |
| /api/registers | Rows of ID, field, value, flag and last reply age in ms. Add `?counts=1` to append the cumulative flagged reply count for each scalar. |
| /api/events | Local event records |
| /api/journal | Supported full profiles. Optional offset selects the FRAM page. |

Register flags are −4 skipped by device policy, −1 waiting, −2 no value or wrong width, −3 timeout, 0 accepted, 1 unknown ID, 2 unsupported, and 4 parameter error or empty day. Check value age as well. Positive flags on optional registers are expected on some versions.

### Administration

POST requests require the custom header `X-Sunrail: 1`. Use the dashboard to submit a complete configuration to /api/config (restart required) or request a fresh history pass via /api/rescan. Blank passwords keep the stored value unless the matching clear checkbox is selected. Use JSON for settings and commands. To rotate credentials set `admin` and/or `apKey` in the complete configuration. The signed MQTT key only applies when enabling that protocol. POST /api/ca accepts one public broker CA (PEM, text/plain, up to 3000 bytes) and restarts the gateway. No endpoint accepts arbitrary serial commands.

POST /api/scan starts or polls a Wi-Fi scan (202 while pending, then up to 24 SSIDs with RSSI and open status). POST /api/restart restarts without saving. POST /api/ota accepts the complete .sru file as the raw request body with `Content-Type: application/octet-stream` and a matching Content-Length. On the LAN, first POST /api/ota/prepare with JSON fields `bytes` (total length) and `digest` (lowercase hex of header bytes 16 through 47). Include the same HTTP Origin on both requests. Pass the returned single-use value in `X-Sunrail-OTA` within 30 seconds from the same address. The dashboard handles this automatically. The recovery AP accepts the authenticated raw upload during its ten-minute window. See [Updates](Updates.md). Firmware diagnostics include version, slot, image_bytes, slot_bytes, pending, maintenance and ota_open.

### Charger switch

See [command interlocks](Control.md). In GET /api/live, `control.local` indicates an eligible local session. When the gateway is ready for commands it returns `control.challenge` to the authenticated LAN or recovery client. C6 RX only never issues one. The dashboard sends a JSON POST to `/api/charger` with exactly a Boolean `enable` and unsigned integer `challenge`. The challenge expires after 30 seconds and is consumed on acceptance. There is a five-second interval between accepted requests. The control object is excluded from dashboard exports and MQTT.

HTTP 202 starts checks. Only the subsequent `control.status` reports the outcome. Inspect `control.busy`, `v.mode`, `v.stage` and `v.out_a` before proceeding. A 400 indicates malformed input, 403 indicates missing authorization or wrong interface and 409 indicates a stale challenge, unavailable telemetry, battery block, busy transaction or cooldown. Never automatically retry. Only a verified readback confirms a serial write.


POST /api/output accepts a commissioned `victron.limit.N`, supported BMS, inverter, heater, alarm or auxiliary operation in `op` and the numeric `challenge` under the same local access checks. Local operator commands include `plant.ack` and `plant.reset`. No general-purpose equipment writer is exposed. It uses a different challenge from MQTT. Check `control.bms_status`, `b.fets` and `d.relay` after submission. With BMS polling enabled, `b.model` is the last queried hardware name when available. A new identity check is mandatory before switching.

The [operation table](MQTT-Control.md) applies to the existing shared operations. The new editor never accepts MQTT requests. Check `control.status` and `v.limit_a` after a current change. The MQTT control announcement adds `limit_cap_a`. HTTP configuration uses `limitCap`, `schedule`, `offMinute`, `onMinute` and `restartSoc`. Times are local minutes from midnight (0–1439), with distinct endpoints. The restart threshold is 1–100 percent. The live diagnostics relay object reports `schedule`, `schedule_state`, `restart_pending`, `off_minute`, `on_minute`, `restart_soc` and, when enabled, `synced`. This flag records a valid sync this boot, including offline holdover. See [schedule behavior](Control.md#daily-inverter-schedule).
