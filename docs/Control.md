# Charger, BMS and inverter control

Sunrail 0.5.0 keeps writes off during ordinary monitoring. Operators can use the physically opened maintenance AP or explicitly enable [signed MQTT requests](MQTT-Control.md). The write list is limited to the Victron software switch, JBD charge and discharge FETs, and an external inverter relay. Charger limits, protection thresholds, profiles and calibration remain untouched.

**Bench candidate.** Test with an isolated interface on a supervised spare system. Keep independent protection, a way to check and restore the charger locally, and sufficient battery reserve. Disabling charging can deplete a battery supplying an inverter. The software switch does not isolate PV or battery terminals. Ending the maintenance window does not undo a command.

## Try it without equipment

Open the [simulation](https://dustpan95.github.io/Sunrail/) and go to **Settings → Solar charger**. Disable charging and observe the output current and battery power. Select Night, enable charging and observe an enabled switch with an idle stage. Select Sunny to see power flow resume. Try a lost BMS link with the switch disabled. Reload the tab to reset it. No simulated command leaves the browser.

Under **Settings → Inverter relay**, try Maintained or Momentary. Select **Allow BMS switching** under Command permissions. Apply to demo and scroll back to Battery switches and Inverter remote. The public preview never contacts a broker or accepts a signing key.

## BMS identification and power

The [Overkill 120 A listing](https://overkillsolar.com/product/bms-100a-8s-lifepo4-12-2/) matches the 12-inch, 8-gauge option. [Overkill support](https://overkillsolar.com/support-downloads/) identifies the legacy 4S as JBD-SP04S020. The [data sheet](https://overkillsolar.com/Public_Domain_Photos/4S_BMS_Data_Sheet.pdf) labels battery negative B− and protected output C−. Treat the advertised 9600 baud UART as 5 V TTL. Verify logic levels and isolation before connecting the 3.3 V ESP32. Keep Bluetooth and any other UART master off the shared lines during control.

Run the gateway from an appropriately fused protected supply independent of inverter USB. A raw cell-side supply bypasses discharge cutoff. If continuous access during a trip is required, provide a separate protected supply and isolate the interfaces. Avoid any bridge between B− and C− through UART, converter, inverter USB, PC or relay. Verify a local way to restore discharge without the ESP32. Remove charging sources and loads as appropriate before bench switching. Do not use the discharge FET as a routine inverter remote.

Sunrail reads the hardware name (05) after initial status and again before switching. It expects SP04S020 with optional JBD- prefix and optional suffix separated by a dash, space or underscore. A generic or missing name leaves writes locked. A fresh 03 status must report four cells and no protection flags. The [vendor library](https://github.com/FurTrader/Overkill-Solar-BMS_2-Arduino-Library) uses E1 with both inhibit bits. Sunrail preserves the other observed bit, sends at most one write, waits 300 ms and requests another 03 status to verify both bits. Only one master may control the pack. A report of the FET state cannot establish whether a separate external load is running.

## Inverter remote

Verify the inverter model and remote schematic first. Only use this design for an input documented to accept an isolated voltage-free contact. Do not short unknown pins or connect the ESP32 to a remote data bus. Use an isolated 3.3 V compatible relay driver, separate suitable coil supply, suppression and hardware bias to the inactive level through reset. Do not drive a coil or switch inverter power directly with a GPIO. Verify COM/NO operation on the disconnected contact using a meter before attaching a remote cable.

The relay defaults to disabled. GPIO25 is the proposed pin and all UART collisions are rejected when enabled. Active-low selects the driver polarity. Maintained holds the output until changed or reset, including during a network outage. Momentary pulses for 100–5000 ms (default 500 ms) with an independent ESP timer and one-second cooldown. Software timing is not a safety-rated maximum. Use a hardware one-shot if duration is critical. Boot and restart release the output. No last output is stored. A switch pulse can toggle either direction. There is no inverter feedback input. The UI displays relay drive, never inferred inverter power.

## Before connecting

Read [Build](Build.md). The ESP32 may already connect battery negative to inverter negative through USB and a non-isolated BMS UART. Determine the reference of every interface from the exact hardware documents. Verify isolation with all energy sources disconnected. A non-isolated 12 V to 5 V buck can create the same path. Use an isolated BMS interface when the UART references B− and the gateway supply references C− or P−. Isolate VE.Direct separately. Never rely on a small signal ground to carry load current.

Verify the controller identity and firmware under Diagnostics. Sunrail accepts product IDs 0xA056 and 0xA07E and application firmware 1.44 or later. Other devices remain telemetry-only. Use a standalone controller with normal VE.Direct serial pin functions. Do not change an existing interlock to make a command work.

## Operate a commissioned gateway

1. After startup hold BOOT for three seconds and release. Join the protected Sunrail maintenance network. This disconnects station Wi-Fi and MQTT. Ordinary provisioning, automatic fallback and the LAN cannot authorize web commands.
2. Open **http://192.168.4.1/** and sign in. Use **Settings → Solar charger**. Check the stage, output current and battery before confirming a change. Disabling BMS polling removes its extra status check.
3. Wait for **Verified** and compare the result with VictronConnect. If a result is unknown, inspect the actual switch before issuing another command. An enabled charger may remain idle without sunlight or if another condition inhibits charging.
4. Restore the intended operating state before leaving. The maintenance window closes after ten minutes. Sunrail does not replay commands at startup or after reconnection.

## Victron transaction checks

Each request gets a fresh product ID, firmware, remote permission mask, switch position and operating state. Repeated requests for the current position finish without writing. Blocked, externally controlled and unavailable states are rejected. Enabling also requires idle state, zero charger error and no off reasons except the software switch or missing sunlight. With BMS polling enabled, the most recent basic status must be less than six seconds old, show no protection flags and report the charge FET on. Sunrail checks again just before sending.

The only writable Victron register is 0x0200. The two fixed values are 4 (disabled) and 1 (enabled). The gateway requires a matching SET acknowledgement and a separate GET of the switch. Each reply has a 350 ms deadline and the whole transaction has three seconds. A missing acknowledgement can mean that the switch did change. There is no automatic retry. The separate stage register 0x0201 describes actual operation. The status line shows the last request since boot.

See [Victron's HEX protocol](https://www.victronenergy.com/upload/documents/BlueSolar-HEX-protocol.pdf), especially the product ID table and generic device controls, and the [local API](Telemetry.md). The commissioning limits above are project choices.
