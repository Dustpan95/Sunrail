# Local automation and commissioning

The full WROOM profile targets classic ESP32-WROOM-32 with the standard 4 MiB partition layout. All new hardware, control permissions and network listeners start disabled. Existing configuration and energy records are retained. Sign in to the gateway IP from its local subnet. Use Settings to configure hardware and save. This restarts the gateway. Power the gateway independently from a protected, appropriately fused supply.

**Automatic outputs can energize after boot.** Start with loads disconnected. A relay status bit reports software demand. A stuck output or welded contact requires independent protection. No commissioning on actual equipment has been performed for this build.

## Relays on the dashboard

Use **Relays** for live commands and the reason each output is on, off or inhibited. Use **Settings → Relays & thermostat** to change assignments, parameters and permissions. The edit buttons open the associated settings. Review before saving. Settings changes restart the controller. Output commands take effect without saving settings. Check the [Heltec wiring](Heltec-Wired.md) or [full WROOM pins](../README.md#hardware) before enabling anything.

| Output | Function | Commissioning |
|---|---|---|
| K1 | Inverter request | Disabled, maintained with optional schedule, or momentary. Verify contact polarity and pulse duration. Contact state alone cannot prove inverter operation. |
| K2 | Battery heater | Select temperature inputs, start and stop thresholds (defaults 4 and 9 °C), high and disagreement trips, runtime and reserve. Off and Auto only. No forced heat. |
| K3 and K4 | Independent auxiliary rules | Give each a label (24 UTF-8 bytes maximum). Start with a fan, surplus load or low SOC template, disable the rule or edit conditions and delays. Off, Auto and timed Hand retain interlocks. |

These are fixed wiring roles. A template fills the form for review and does not itself command the output. The heater still needs its selected sensors, discharge permission and on Heltec the physical heater permissive. Test trips and loss of sensors with loads disconnected and use an independent thermal cutoff. Both Victron-only profiles explain the absent outputs. BLE telemetry cannot satisfy a wired BMS permissive.

## Add-on build list

These fixed assignments are for a WROOM with the default UART pins. Configuration rejects collisions with either UART and an enabled inverter relay. Use 3.3 V logic and inactive hardware bias through reset. Check each board's pin availability before building.

| Function | Interface | Required hardware when enabled |
|---|---|---|
| Heater permissive | GPIO13 input, pulled high | Maintained SPST to logic GND. Open inhibits heat, closed permits Auto. Use independent overtemperature protection. |
| Battery heater | GPIO32, active high | Isolated driver controlling a DC-rated switching device, independent thermostat and non-resetting thermal cutoff appropriate to the heater and pack, branch fuse, disconnect and suitable wiring |
| Auxiliary 1 and 2 | GPIO33 and GPIO23, active high | Isolated drivers, correctly rated switching devices, inactive pull-downs and suppression for inductive coils |
| External probes | GPIO18, then GPIO19 | One externally powered DS18B20 per pin, 3.3 V supply and a pull-up on each data line, typically 4.7 kΩ to 3.3 V. No parasite power. |
| Inverter feedback | GPIO39, high means AC present | Isolated AC presence detector with a 3.3 V logic output and external pull-down. This input-only pin needs external bias. |
| Measured AC and DC power | GPIO34 AC, GPIO35 DC | Two isolated linear **power** transducers with conditioned 0.5–2.5 V outputs. Set each full-scale wattage separately. Current-only transducers cannot measure AC real watts. |
| Clock | I²C GPIO21 SDA, GPIO22 SCL | DS3231 at 0x68, battery backed, 3.3 V pull-ups |
| Display | Same I²C bus | SSD1306 128 × 64 at 0x3C |
| Historian | Same I²C bus | Dedicated blank 32 KiB 16-bit-addressed I²C FRAM at 0x50, e.g. MB85RC256V. Do not share that address with an EEPROM. |

Never feed mains, pack voltage or a heater directly into a GPIO. Check isolation and ground paths in [Build](Build.md). The inverter relay is separate. A Newpowa remote connector has **no established dry-contact pinout** in this project. A toggle-only remote cannot be scheduled. Verify the interface independently before connecting anything.

## Heater

Use a temperature-controlled heater suitable for the specific battery. Place probes in good thermal contact with representative cells. Identify which BMS probes actually measure cells before selecting them. Keep the BMS's own cold-charge cutoff active. The heater never changes the BMS charge permission or overrides protection. A separate hardware cutoff must stop heat even if the ESP32, a probe or an output fails.

Select the first N BMS probes (default two) and zero, one or two external probes. The coldest reading in each selected group starts demand at or below **4 °C** and releases demand at or above **9 °C** by default. Setpoints use Celsius regardless of display preference.

| Source | Heat request |
|---|---|
| BMS only | BMS group calls |
| External only | External group calls |
| BMS OR external | Either group calls |
| BMS AND external | Both groups call |

Every selected probe must be valid, including both groups in OR mode. A missing probe blocks heating. External samples expire at 3.5 s and JBD status at 6 s. External readings require a valid ROM and scratchpad CRC. Readings outside −40…80 °C are invalid. External-only control still requires healthy battery telemetry for SOC, discharge permission and protection.

The default hottest-probe limit is 18 °C. A warm idle pack inhibits heat. Reaching the limit during heating, a selected spread of at least 10 °C or 30 minutes of continuous operation latches a trip. After inspection and correction, reset from the local dashboard. Acknowledging the alarm alone leaves the trip set. Trips and operator overrides are in RAM and do not survive reset. Invalid or stale data inhibit output. A stable permissive for ten seconds and a 30-second minimum off interval precede startup. The defaults are commissioning examples, not battery ratings.

### Cold-charge recovery

On the LAN dashboard, open **Settings → Battery heater · GPIO32**, select a temperature source and check **Allow heat during JBD charge under-temperature only (0x0020)**. Save and restart. This permission (`plant.heatCold`) defaults to **off**, including upgrades. Confirm your particular firmware uses the [JBD V4 status register 03 mapping](https://emotion-e.com/mediafiles/Datenblatt/JBD%20BMS/RS485%20Datenprotokoll.pdf) and verify the Battery page against a known status before enabling it.

| Fresh JBD protection word | Charge / discharge FETs | Heater supply permission |
|---|---|---|
| 0x0000 | Either / ON | Normal |
| 0x0020, charge too cold only | OFF / ON | Only with the option checked |
| 0x0020 | Any other state | Blocked |
| 0x0080, 0x00A0 or any other nonzero word | Any | Blocked |

All other interlocks still apply. Temperature demand starts heat. A latched charge warning alone cannot force the output. Check the heater stop point against the actual BMS charge release temperature and probe placement. If heating stops below that temperature, the BMS may stay locked out. When charge protection clears, the normal thermostat can finish the cycle. Sunrail never clears the fault, changes FETs or sends a charger command as part of recovery.

The protection alarm remains active. Aux outputs, inverter shedding, scheduled restart and charger commands keep their original guards. Supply the heater from a fused, BMS-protected discharge circuit with an independent thermal cutoff. Bench-test with an indicator in place of the heater before connecting a load.

## Output priorities and inverter

1. The three automation outputs release for a blocked update, reboot, stalled loop, battery protection (subject to the heater-only exception above), invalid four-cell status, disabled discharge or SOC at/below reserve. An independent ESP timer requests release after a loop stall over 2.2 s and inhibits further operation until reboot. This software guard is not a safety-rated cutoff.
2. Heater OFF overrides automatic demand. There is no force-heat command. Aux Off overrides Hand and Auto. Timed Hand can bypass the comparison result only. Valid sensors, the output permissive, on delay and minimum rest still apply. At expiry the channel returns to Auto and releases immediately if the rule is false. Modes revert to Auto at boot.
3. Each auxiliary has up to two comparisons, AND/OR, hysteresis, on/off delays and minimum run/rest times. The deadband applies separately in each comparison's units. An invalid required source inhibits even an OR rule. The optional diversion rule can use SOC ≥ 95% AND net charge ≥ 150 W. Allow for the load's own draw when selecting deadband and minimum run time. Net battery charging watts are a proxy for surplus, not an estimate of curtailed PV.
4. Optional inverter shedding releases a maintained relay after the configured low-SOC delay or immediately on unsafe or missing battery status. It cancels an outstanding restart. Manually restart after recovery. The [daily timer](Control.md#daily-inverter-schedule) can also defer shutdown until measured AC watts stay below the threshold for the quiet interval. Missing meters defer shutdown. If the window expires, the shutdown is skipped. Optional feedback checks actual run status before each scheduled transition. A mismatch lasting five seconds raises an alarm. A single input cannot distinguish a disconnected wire from OFF.

## Measurement limits

The dashboard retains estimated AC power and adds independent AC and DC meter watts. Efficiency is reported when input is at least 5 W and AC does not exceed DC. Verify sensor zero, scale, polarity and isolation against known loads. The analog input acceptance range is 475–2525 mV. A broken sensor that still outputs a plausible voltage cannot be detected reliably.

With confirmed run feedback and AC ≤ 2 W, integrate measured inverter DC watts as idle Wh. During a scheduled off interval with feedback low, saved Wh uses configured idle watts. It excludes coil losses and residual standby drain. These two estimates, discharged Ah and equivalent cycles cover this boot. The energy ledger remains separate. Time estimates use smoothed pack current, BMS remaining Ah and capacity. Below 0.25 A magnitude or with bad data the relevant estimate is unavailable. Charging taper makes time-to-full optimistic. Capacity percentage compares the BMS-reported capacity with the configured Ah rating. It cannot establish capacity fade by itself. Load-step mΩ includes leads and connections and needs a discharge increase of at least 5 A.

## Alarms and records

The overview, Settings and MQTT plant topic expose the active mask, unacknowledged bits and first-out bit. Acknowledge clears notification memory, never a live fault. If multiple bits appear in the same scan, the lowest bit wins first-out. SOC and cell spread use the configured delay. Low SOC resets above the threshold plus its deadband. Spread clears below 90% of the configured limit.

| Mask | Meaning |
|---|---|
| 1 / 2 | Low SOC / high cell spread |
| 4 / 8 | Invalid battery status / BMS protection |
| 16 / 32 | Invalid heater sensor / latched heater trip |
| 64 / 128 | Feedback mismatch / inverter shed condition |
| 256 | I/O watchdog, probe, meter or accessory fault |
| 512 / 1024 | VE.Direct unavailable / charger error |

GET /api/events returns the newest 32 RAM events with sequence, UTC seconds (zero before time sync), uptime seconds, event and value. The optional FRAM journal runs without Wi-Fi or MQTT and keeps 1,023 one-minute records. GET /api/journal?offset=0 returns up to 16 newest-first readings. Increment the offset by 16 for older records. Rows contain sequence, UTC, SOC %, centivolts, deciamps, PV W, load W, coldest selected tenths °C, AC W, DC W, alarm mask and commanded output mask (inverter, heater, aux1, aux2 from bit 0). Missing values are null. CRC failures stop the read. A damaged header inhibits logging rather than formatting storage. Use dedicated media. This is not a crash-proof audit trail.

DS3231 stores UTC. A plausible clock without an oscillator-stop flag can seed the ESP32 offline. Successful NTP refreshes update it. The OLED mirrors station state. All three accessories are optional.

## Bench checklist

- Save a redacted configuration backup. Independently record credentials and BMS settings. Review the configured pins with disconnected loads.
- Exercise the demo at both temperature thresholds, disconnect an external probe, then simulate a high reading. The demo previews demand immediately and skips timers. Firmware tests cover the delays.
- With isolated indicator loads, verify every physical output stays inactive through reset, boot, lost BMS, missing probe, heater limits, watchdog and OTA. Compare every reading to a reference. Test independent hardware cutoffs before attaching a heater.
- Verify feedback states, actual standby drain and loss of both metering inputs. Test the RTC after complete power loss, watch the journal wrap, and measure minimum free heap during TLS reconnects, dashboard activity and OTA.
- Keep a physical means to stop heating and restore power. Do not use automatic restart on loads that cannot safely start unattended.

References include the [DS18B20 data sheet](https://www.analog.com/media/en/technical-documentation/data-sheets/DS18B20.pdf), [DS3231 data sheet](https://www.analog.com/media/en/technical-documentation/data-sheets/ds3231.pdf) and [Watlow independent limit discussion](https://www.watlow.com/-/media/documents/white-papers/when-to-select-a-limit.ashx).
