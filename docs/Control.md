# Charger, BMS and inverter control

Sunrail keeps writes off during ordinary monitoring. Operators can sign in on the same trusted LAN, use the recovery AP or explicitly enable [signed MQTT requests](MQTT-Control.md). The [RC7 SmartSolar editor](Victron.md) covers local charger configuration on the A056 running 1.74. Separate commands cover the charger switch, full-profile charge limit, JBD FETs and inverter relay. Battery protection programming, calibration and factory-mode programming stay outside this interface.

**Bench candidate.** Test with an isolated interface on a supervised spare system. Keep independent protection, a way to check and restore the charger locally, and sufficient battery reserve. Disabling charging can deplete a battery supplying an inverter. The software switch does not isolate PV or battery terminals. Closing the dashboard or leaving maintenance does not undo a command.

## Try it without equipment

Open the [simulation](https://dustpan95.github.io/Sunrail/) and go to **Settings → Solar charger**. Disable charging and observe the output current and battery power. Select Night, enable charging and observe an enabled switch with an idle stage. Select Sunny to see power flow resume. Try a lost BMS link with the switch disabled. Reload the tab to reset it. No simulated command leaves the browser.

Under **Settings → Inverter relay**, try Maintained or Momentary. Select **Allow BMS switching** under Command permissions. Apply to demo and scroll back to Battery switches and Inverter remote. The public preview never contacts a broker or accepts a signing key.

## BMS identification and power

The [Overkill 120 A listing](https://overkillsolar.com/product/bms-100a-8s-lifepo4-12-2/) matches the 12-inch, 8-gauge option. [Overkill support](https://overkillsolar.com/support-downloads/) identifies the legacy 4S as JBD-SP04S020. The [data sheet](https://overkillsolar.com/Public_Domain_Photos/4S_BMS_Data_Sheet.pdf) labels battery negative B− and protected output C−. Treat the advertised 9600 baud UART as 5 V TTL. Verify logic levels and isolation before connecting the 3.3 V ESP32. Keep Bluetooth and any other UART master off the shared lines during control.

Run the gateway from an appropriately fused protected supply independent of inverter USB. A raw cell-side supply bypasses discharge cutoff. If continuous access during a trip is required, provide a separate protected supply and isolate the interfaces. Avoid any bridge between B− and C− through UART, converter, inverter USB, PC or relay. Verify a local way to restore discharge without the ESP32. Remove charging sources and loads as appropriate before bench switching. Do not use the discharge FET as a routine inverter remote.

Sunrail reads the hardware name (05) after initial status and again before switching. It expects SP04S020 with optional JBD- prefix and optional suffix separated by a dash, space or underscore. A generic or missing name leaves writes locked. A fresh 03 status must report four cells and no protection flags. The [vendor library](https://github.com/FurTrader/Overkill-Solar-BMS_2-Arduino-Library) uses E1 with both inhibit bits. Sunrail preserves the other observed bit, sends at most one write, waits 300 ms and requests another 03 status to verify both bits. Only one master may control the pack. A report of the FET state cannot establish whether a separate external load is running.

## Inverter remote

Verify the inverter model and remote schematic first. Only use this design for an input documented to accept an isolated voltage-free contact. Do not short unknown pins or connect the ESP32 to a remote data bus. Use an isolated 3.3 V compatible relay driver, separate suitable coil supply, suppression and hardware bias to the inactive level through reset. Do not drive a coil or switch inverter power directly with a GPIO. Verify COM/NO operation on the disconnected contact using a meter before attaching a remote cable.

The relay defaults to disabled. GPIO25 is the proposed pin and all UART collisions are rejected when enabled. Active-low selects the driver polarity. Maintained holds the output until changed or reset, including during a network outage. Momentary pulses for 100–5000 ms (default 500 ms) with an independent ESP timer and one-second cooldown. Software timing is not a safety-rated maximum. Use a hardware one-shot if duration is critical. Boot and restart release the output. No last output is stored. A switch pulse can toggle either direction. Optional isolated feedback on GPIO39 reports actual run indication separately from the drive command.

See [local automation](Automation.md) for the optional independent heater, two auxiliary channels, inverter feedback, load guard and battery reserve.

## Daily inverter schedule

This is a local daily timer. It works without an MQTT broker, a home automation service or an Internet connection after an NTP sync. For a LAN-only installation use a local NTP server. On every boot the inverter starts released. The timer needs a fresh NTP sync or a valid optional RTC.

1. Verify independent, protected gateway power and a documented maintained contact where closing means ON and opening means OFF. The [Newpowa listing](https://www.newpowa.com/powall-2000w-pure-sine-wave-inverter-with-remote-control/) alone does not establish that interface. A remote with a toggle button or data link is unsuitable. Keep the load disconnected during initial testing.
2. In Settings on the LAN dashboard, select **Maintained**, set the NTP server and time zone, enable BMS polling and choose **Daily inverter schedule**. Set off and restart times and minimum restart SOC. The defaults are 01:00–04:00 and 25%. Save and restart. Automatic power restoration can start connected equipment unattended.
3. Once commissioned, explicitly energize the relay via the dashboard or signed MQTT. When scheduling is enabled, normal maintenance timeout returns to station Wi-Fi without reboot. Saving configuration or rebooting always releases the output and requires manual rearming. In the demo, use the Simulate buttons after energizing.
4. Check **Inverter remote**, `d.relay` on the live API or `relay` in MQTT diagnostics. Without the optional feedback input the gateway only knows the commanded contact state.

The local window includes the off minute and excludes the restart minute. Midnight crossings are allowed. On a repeated hour, the first occurrence wins. A skipped boundary is evaluated at the next observed local minute. A manual ON within an already observed quiet period overrides it until the next shutdown. Manual OFF cancels a pending restart. A cold boot never closes the relay, even during daytime. If a relay is already energized at first sync inside the window, it releases.

Only an actual scheduled release can trigger one restart. Maintenance and firmware updates suppress transitions and cancel pending restarts. Missing time or a UTC sampling jump over 90 seconds forward or over two seconds backward cancels a pending restart. At restart, the four-cell BMS status must be under six seconds old, discharge allowed, protection clear and SOC at or above the configured threshold. A busy write or failed check cancels restart with no late retry. Check locally and rearm manually. These checks govern the scheduled restart only. They cannot enforce continuous battery protection or detect active AC loads.

At 0.75 A idle and 12.8 V, three hours saves at most 2.25 Ah or 28.8 Wh per ordinary night. Measure ON and OFF currents at the battery with the same other loads and include relay, converter and controller consumption. A continuously energized coil can materially reduce the net benefit.

## Device settings

Use the [settings editor](Victron.md) for the local A056 curve, temperature, current and timer controls. Charger-only builds require a ceiling for maximum current but have no JBD checks. The older whole-amp command below remains restricted to full profiles.

- **Maximum charge current** uses [Victron HEX](https://www.victronenergy.com/upload/documents/BlueSolar-HEX-protocol.pdf) register 0xEDF0, unsigned little-endian tenths of an amp. Set a ceiling in Command permissions on the local dashboard, from 1 to 30 whole amps for a commissioned 100/30. Zero locks editing. Saving the ceiling never writes to the charger or changes its existing limit. Choose a value appropriate to the actual battery, conductors and installation. MQTT additionally needs charger write permission.
- The operator requests a whole-amp limit up to that ceiling. Sunrail checks identity, firmware, mask, mode, state, charger error, standalone network mode (0x200E equals zero) and fresh four-cell battery charge permission. It reads the existing value, skips unchanged settings and checks a matching SET followed by independent GET. Unconfirmed data is invalidated. Leave at least 60 seconds between actual writes. The charger stores this value in flash. Never run periodic writes or a feedback loop against it.
- **Battery switches** offers individual FETs plus Charge only (charge ON, discharge OFF), Discharge only (charge OFF, discharge ON) and Both on. These paired requests set both bits in one E1 transaction and require fresh identity, protection checks and status verification. They can disconnect the gateway or energize loads. Use an independent recovery method. No preset writes battery EEPROM or overrides active protection.

## Before connecting

Read [Build](Build.md). The ESP32 may already connect battery negative to inverter negative through USB and a non-isolated BMS UART. Determine the reference of every interface from the exact hardware documents. Verify isolation with all energy sources disconnected. A non-isolated 12 V to 5 V buck can create the same path. Use an isolated BMS interface when the UART references B− and the gateway supply references C− or P−. Isolate VE.Direct separately. Never rely on a small signal ground to carry load current.

Verify the controller identity and firmware under Diagnostics. Switching recognizes product IDs 0xA056, 0xA07E and 0xA058 with firmware 1.44 or later. The legacy whole-amp command requires a full build, a live compatible BMS, a commissioned ceiling and ID 0xA056 or 0xA07E. Other devices remain telemetry-only. Use a standalone controller with normal VE.Direct serial pin functions. Do not change an existing interlock to make a command work.

## Operate a commissioned gateway

1. From the same trusted subnet, open the normal gateway IP or its advertised .local name and use the existing admin login. No BOOT press, network switch or second login is required. Local access leaves Wi-Fi, MQTT and commissioned schedules running.
2. Use **Settings → Solar charger** for the software switch and **Command permissions** to configure the supported controls. On C6, select **RX & TX** and restart before attempting a charger command. Check the stage, output current and battery before confirming a change. Disabling BMS polling removes its extra status check.
3. Wait for **Verified** and compare the result with VictronConnect. If a result is unknown, inspect the actual switch before issuing another command. An enabled charger may remain idle without sunlight or if another condition inhibits charging.
4. Verify the final equipment state. Sunrail does not replay writes after a disconnect or reboot. An interrupted command may have reached the equipment. Check readback before trying again.

If you lose LAN access, [open the recovery AP](Updates.md#maintenance-ap-on-all-boards) for ten minutes. An automatic setup AP does not authorize equipment commands, control-enabling edits, CA installation or OTA. The dashboard obtains a one-use challenge automatically. [API clients](Telemetry.md#local-api) use that same challenge. Signed MQTT is independent. Only MQTT clients need a signing key.

## Victron transaction checks

Each request gets a fresh product ID, firmware, remote permission mask, switch position and operating state. Repeated requests for the current position finish without writing. Blocked, externally controlled and unavailable states are rejected. Enabling also requires idle state, zero charger error and no off reasons except the software switch or missing sunlight. With BMS polling enabled, the most recent basic status must be less than six seconds old, show no protection flags and report the charge FET on. Sunrail checks again just before sending.

The switch uses 0x0200. The two fixed values are 4 (disabled) and 1 (enabled). The gateway requires a matching SET acknowledgement and a separate GET of the switch. Each reply has a 350 ms deadline and the whole transaction has three seconds. A missing acknowledgement can mean that the switch did change. There is no automatic retry. The separate stage register 0x0201 describes actual operation. The status line shows the last request since boot.

See [Victron's HEX protocol](https://www.victronenergy.com/upload/documents/BlueSolar-HEX-protocol.pdf), especially the product ID table and generic device controls, and the [local API](Telemetry.md). The commissioning limits above are project choices.
