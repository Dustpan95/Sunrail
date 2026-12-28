# Manual solar charger control

Sunrail 0.3.0 adds one operation to the authenticated local dashboard. An operator can disable or enable the SmartSolar 100/30 software switch. Polling remains read-only unless a person requests this operation. MQTT stays publish-only and JBD stays read-only. No battery parameters, BMS switches, protection thresholds, remote-control masks or charge profiles are written.

**Bench candidate.** Test with an isolated interface on a supervised spare system. Keep independent protection, a way to check and restore the charger locally, and sufficient battery reserve. Disabling charging can deplete a battery supplying an inverter. The software switch does not isolate PV or battery terminals. Ending the maintenance window does not undo a command.

## Try it without equipment

Open the [simulation](https://dustpan95.github.io/Sunrail/) and go to **Settings → Solar charger**. Disable charging and observe the output current and battery power. Select Night, enable charging and observe an enabled switch with an idle stage. Select Sunny to see power flow resume. Try a lost BMS link with the switch disabled. Reload the tab to reset it. No simulated command leaves the browser.

## Before connecting

Read [Build](Build.md). The ESP32 may already connect battery negative to inverter negative through USB and a non-isolated BMS UART. Determine the reference of every interface from the exact hardware documents. Verify isolation with all energy sources disconnected. A non-isolated 12 V to 5 V buck can create the same path. Use an isolated BMS interface when the UART references B− and the gateway supply references P−. Isolate VE.Direct separately. Never rely on a small signal ground to carry load current.

Verify the controller identity and firmware under Diagnostics. Sunrail accepts product IDs 0xA056 and 0xA07E and application firmware 1.44 or later. Other devices remain telemetry-only. Use a standalone controller with normal VE.Direct serial pin functions. Do not change an existing interlock to make a command work.

## Operate a commissioned gateway

1. After startup hold BOOT for three seconds and release. Join the protected Sunrail maintenance network. This disconnects station Wi-Fi and MQTT. Ordinary provisioning, automatic fallback and the LAN cannot authorize commands.
2. Open **http://192.168.4.1/** and sign in. Use **Settings → Solar charger**. Check the stage, output current and battery before confirming a change. Disabling BMS polling removes its extra status check.
3. Wait for **Verified** and compare the result with VictronConnect. If a result is unknown, inspect the actual switch before issuing another command. An enabled charger may remain idle without sunlight or if another condition inhibits charging.
4. Restore the intended operating state before leaving. The maintenance window closes after ten minutes. Sunrail does not replay commands at startup or after reconnection.

## Transaction checks

Each request gets a fresh product ID, firmware, remote permission mask, switch position and operating state. Repeated requests for the current position finish without writing. Blocked, externally controlled and unavailable states are rejected. Enabling also requires idle state, zero charger error and no off reasons except the software switch or missing sunlight. With BMS polling enabled, the most recent basic status must be less than six seconds old, show no protection flags and report the charge FET on. Sunrail checks again just before sending.

Only register 0x0200 can be written. The two fixed values are 4 (disabled) and 1 (enabled). The gateway requires a matching SET acknowledgement and a separate GET of the switch. Each reply has a 350 ms deadline and the whole transaction has three seconds. A missing acknowledgement can mean that the switch did change. There is no automatic retry. The separate stage register 0x0201 describes actual operation. The status line shows the last request since boot.

See [Victron's HEX protocol](https://www.victronenergy.com/upload/documents/BlueSolar-HEX-protocol.pdf), especially the product ID table and generic device controls, and the [local API](Telemetry.md). The commissioning limits above are project choices.
