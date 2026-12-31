# Integration guide

## Device

Settings → Configuration backup & restore exports saved configuration to JSON without passwords, AP keys, command keys or CA material. The file can contain SSIDs, hostnames, broker usernames and topics. Keep it private. Import previews changed fields in the current form. Verify all outputs, credentials and destinations before explicitly saving. In rc6, the existing admin login authorizes hardware and automation settings on the local subnet. A normal compatible OTA upgrade preserves NVS. After enabling new features keep a 0.7-compatible recovery image. Older builds can reject records larger than 2,048 bytes.

The local HTTP API remains authenticated and unencrypted. Use a trusted LAN. For MQTT TLS install a single public CA PEM (up to 3,000 bytes) under backup and restore on the LAN dashboard. This restarts the gateway. Never upload a key. Then configure the certificate's matching broker hostname and TLS port, usually 8883, and enable TLS. Install the CA before enabling automation. The client waits for NTP or RTC and a CA. A failed validation never falls back to plaintext. The command client accepts `--ca /path/to/ca.pem --port 8883`. Use individual device credentials, topic ACLs and signed commands even over TLS.

The existing authenticated GET /api/live now includes `plant`. GET /api/config exposes the full public configuration, including `plant.a` and `plant.b` for the two rules. Use the form or POST the complete configuration, preserving types. Use the live HTTP challenge at POST /api/output for operator commands. See [Telemetry](Telemetry.md), [signed MQTT](MQTT-Control.md) and [alarm and history fields](Automation.md#alarms-and-records).

MQTT publishes the plant object on `<base>/plant` on its normal interval and on event changes when queue space is available. Messages are snapshots with no retained commands. Inspect `alarm`, `unacked`, `first`, `seq`, `heat_state`, `heater`, `probe1_c`, `probe2_c`, `cold_c`, `hot_c`, `permit`, `aux1`, `aux2`, `inverter_on`, `ac_w`, `dc_w`, `eff_pct`, `idle_wh`, `saved_est_wh`, `to_full_h`, `to_reserve_h`, `capacity_pct`, `sag_mohm`, `equiv_cycles` and `discharged_ah`. Auxiliary mode numbers are Auto 0, Off 1 and timed Hand 2. `on` is commanded state, `demand` is the rule result.

On the plant topic and in the live API, `charge_cold_only` means fresh four-cell status with the exact protection word 0x0020. `permit` remains the common auxiliary permissive. `heater_permit` covers the heater supply interlocks, including the [optional charge-cold exception](Automation.md#cold-charge-recovery). Sensor validity, thermostat settings, trips, timers and OFF mode still govern `heat_state` and the actual command `heater`. The companion exports all three permissives/status flags as read-only tags.

## Modbus TCP

Disabled by default. Use a protected control VLAN. Port 502, unit 1, one TCP peer, three-second idle timeout. FC03 and FC04 share the same zero-based word map. Signed measurements are two's complement, 0x8000 means unavailable. Masks are unsigned. With a separate explicit permission, FC06 writing exactly 1 to address 100 acknowledges alarms. No raw register can energize outputs. This listener has no encryption or authentication. Do not expose it publicly.

| Address | Value |
|---|---|
| 0 | Map version 1 |
| 1–4 | SOC %, pack V × 100, net A × 100, PV W |
| 5–8 | Coldest selected, hottest selected, external 1 and external 2 in tenths °C |
| 9–10 | Metered AC W, DC W |
| 11–12 | Alarm mask, unacknowledged mask |
| 13–17 | Heater, aux 1, aux 2, inverter command, inverter feedback |
| 18–19 | Tenths of hours to reserve and full |
| 20–21 | Cell spread mV and first-out bit |

## Optional Linux companion

Use Python 3.12 on the broker host or another trusted machine. No Home Assistant dependency. This companion never issues device commands. Start from the repository root.

```sh
python3 -m venv .venv
.venv/bin/pip install -r gateway/requirements.txt
.venv/bin/python -m gateway.service
```

Use a protected environment file or service manager for deployment. No credentials are required for fixture tests. Keep all private files outside the checkout.

| Environment variable | Default and purpose |
|---|---|
| MQTT_HOST / MQTT_PORT / BASE_TOPIC | localhost / 1883 / solar |
| MQTT_USER / MQTT_PASSWORD | Optional read-only broker account |
| MQTT_CA | Optional path to a CA PEM. Set the TLS port separately. |
| STALE_SECONDS | 20. Set at least three times the ESP32 publish period. |
| DB_PATH | sunrail.sqlite. Use a dedicated path per installation. |
| ARRAY_KWP | Unset disables forecasting and all weather requests. Set array nameplate kW to opt in. |
| LATITUDE / LONGITUDE | Required with forecasting. The service sends these coordinates to Open-Meteo. |
| SITE_ZONE / PERFORMANCE | auto / 0.75. Use the station's IANA time zone and a 0–1 initial performance factor. |

The [WebSocket dashboard](http://127.0.0.1:8765/) updates each second. GET /history provides the last 1,440 recorded minutes. SQLite retains 90 days of minute snapshots plus daily yield for forecast calibration. Subscription scope is availability, victron/live, bms/live, energy and plant. Stale values become null, or NaN over OPC UA. Check freshness and reject NaN in downstream logic. No stale value triggers an output.

Browse `opc.tcp://127.0.0.1:4840/sunrail/` → Objects → Sunrail. Resolve namespace `urn:sunrail:telemetry` and use the field name as the string node ID. Tags are read-only doubles, including Boolean values as 0 or 1. Both services are deliberately loopback-only without transport security or credentials. For remote clients use an authenticated tunnel, for example SSH forwarding local ports 8765 and 4840 to the same loopback ports on the Linux host. Keep the ESP32 and broker on an isolated network.

With forecasting enabled the service requests [Open-Meteo daily radiation](https://open-meteo.com/en/docs) at startup and every three hours. Weather data by [Open-Meteo](https://open-meteo.com/), subject to the provider's terms. Tomorrow's horizontal irradiation in MJ/m² divided by 3.6 estimates peak sun hours. Multiply by array kWp and the performance factor. The median observed site factor replaces the initial factor after at least three qualifying days in the last 14 with ≥22 hours of measured energy, positive yield and ≥1 peak sun hour. Tilt, snow, battery curtailment and partial days affect accuracy. This is an advisory estimate. Weather service failure leaves forecasting unavailable.
