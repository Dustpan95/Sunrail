# Sunrail • Heltec V3 wired controller

The **WiFi LoRa 32 V3** profile targets ESP32-S3 with 8 MiB flash. Both serial links poll by default. Guarded writes require commissioning. Use the LAN dashboard to commission [command controls](Control.md) from rc6. From rc5 onward, [firmware updates](Updates.md#install-an-update) also work over normal Wi-Fi. With outputs off, sign in from the same subnet and select **Settings → Firmware & updates**. Choose `Sunrail-heltec-v3.sru`. Keep the maintenance AP for recovery. [Modbus TCP](Integrations.md#modbus-tcp) is optional. External meters, FRAM and discrete expansion are unavailable on this profile.

Run `pio run -e heltec-v3`. Disconnect any legacy MCP23017 and JBD Bluetooth dongle before converting. Keep the stock IPEX antenna. The radio starts disabled. See [Meshtastic setup](Heltec.md#optional-onboard-meshtastic-reports) for the high-band board. Use the PDF for physical connections. Earlier firmware annotations, enclosure dimensions and assembly notes apply only to the revision shown there.

[Wiring diagram and 1:1 mounting template (PDF)](wiring/Sunrail-V3-Wiring.pdf) · [Rev B enclosure and assembly guide](../enclosure/) · [Diagram source](wiring/draw.py)

Use sheet 1 for the two UARTs, sheet 2 for physical header orientation and supply checks, sheet 3 for relay commands, switch and sensors, and sheet 4 for the relay drilling pattern and commissioning. Read the Heltec from the OLED side with USB-C at the bottom. J3 is on the left, J2 on the right. Pin 1 is at the USB end of each header. The ADuM numbers below are **IC pins**. Trace the actual breakout pads with no power connected.

| Heltec header | Function | Isolator path | Equipment terminal |
|---|---|---|---|
| J3.15 | GPIO4 RX | ISO-A pin 2 ← 7 | VE.Direct 3 TX |
| J3.16 | GPIO5 TX | ISO-A pin 3 → 6 | VE.Direct 2 RX |
| J3.17 | GPIO6 RX | ISO-B pin 2 ← 7 | JBD 2 TX |
| J3.18 | GPIO7 TX | ISO-B pin 3 → 6 | JBD 3 RX |
| J3.02, J3.01 | 3V3, GND-L | Both ICs pins 1 and 4 respectively | No field jumper |
| Field side A | Check power first | ISO-A pin 8, pin 5 | VE.Direct 4 Power +, 1 GND |
| Field side B | Hold VDD until verified | ISO-B pin 8, pin 5 | Local matched supply, JBD 4 GND |

See [Overkill manual D.1.2](https://www.soaringtasmania.org.au/wp-content/uploads/2022/08/Overkill_Solar_BMS_Instruction_Manual-4.pdf#page=68). The Bluetooth dongle socket uses the reverse numbering. Identify the BMS end before tracing the harness. The [4S datasheet](https://overkillsolar.com/Public_Domain_Photos/4S_BMS_Data_Sheet.pdf) describes 5 V TTL. This does not confirm the voltage on BMS pin 1. Keep it disconnected until the actual revision, current budget and logic levels are known. Check for a 100 nF bypass at pins 1–4 and 8–5 of each IC. Use a separate 10 kΩ pull-up on each controller TX line to logic 3V3.


## Fixed wiring

| Connection | GPIO from the Heltec perspective | At the equipment |
|---|---|---|
| Serial2 · VE.Direct 19200 8N1 | 4 RX, 5 TX | MPPT TX to RX, RX to TX through isolator A |
| Serial1 · JBD 9600 8N1 | 6 RX, 7 TX | BMS TX to RX, RX to TX through isolator B |
| DS18B20 · one shared bus | 2 | Data pull-up 4.7 kΩ to 3V3. Power each from 3V3 and logic GND |
| K1 · inverter request | 47 | Active LOW, maintained or timed contact, disabled by default |
| K2 · heater request | 48 | Active LOW, thermostat only |
| K3 / K4 · Aux 1 / 2 | 39 / 42 | Active LOW, automatic rule, Off, timed Hand |
| Maintained heater enable | 41 | Active LOW, 10 kΩ to 3V3, SPST closes to logic GND |

GPIO39/41/42 use external JTAG pad functions as GPIO. Use a stock board without an external JTAG probe or eFuse remapping. This allocation leaves USB D−/D+ 19/20 alone, avoids battery sense GPIO1 and keeps OLED and LoRa pins dedicated. Check the [board guide](https://wiki.heltec.org/docs/devices/open-source-hardware/esp32-series/lora-32/wifi-lora-32-v3/Pin-diagram-guidance).

Use two separate ADuM1201 modules. Each has 3V3 and logic GND at the controller and its own correctly matched, independently referenced supply at the field side. Follow [the VE.Direct pin map](Heltec.md#isolated-smartsolar-10030-port) for isolator A. For B, check the [Overkill manual](https://overkillsolar.com/support-downloads/) against the exact revision. JBD connector 1 VDD, 2 TX, 3 RX, 4 local ground. Do not connect JBD VDD directly to VDD2 without measuring it first. The header may supply a voltage above the isolator rating. Verify logic swing, idle levels and current budget. Use a regulator referenced only to the BMS side if required. See [ADuM1201 Table 16](https://www.analog.com/media/en/technical-documentation/data-sheets/adum1200_1201.pdf). A TTL designation does not establish VDD. Never put pack voltage on an isolator or bridge B− to C− through ground, USB, test leads or a power converter. Keep the ESP32 on a separately fused, BMS-protected supply independent of the inverter. Disconnect bench power paths before wiring.

## Heater permissive

An **open switch or broken signal wire inhibits heating**. A closure must settle for 100 ms. The 10 s ready interval, 30 s minimum off interval, reserve, protection and sensor checks still apply. Closing can resume Auto when demand exists. The switch leaves other outputs alone. A timer checks for opening every 10 ms while outputs are configured. The control loop checks again before driving K2. A stalled control loop over 2.2 seconds latches an I/O fault and releases outputs. These software timings are nominal.

The GPIO is an operating permissive, never an emergency disconnect. A short to ground can falsely permit. To make the same SPST interrupt the **physical enable** as well, use a heater driver with a verified 3.3 V active-low, pulled-up logic enable sharing controller logic ground. Connect SPST between logic ground and the GPIO41 sense node. Connect K2 COM to that node and K2 NO to the driver's enable. Either opening removes the ground path. Ensure the driver stays off with its input open and keeps the sense node within 0–3.3 V even during power sequencing. This circuit is for logic current only. Do not route coil current or heater power through GPIO41. For a 12 V control loop use a separate isolated sense stage or a second switch pole. Always use a separately fused heater branch, a DC-rated driver and independent series thermostat and thermal fuse.

## Commissioning

1. Start with every load disconnected. The wired profile has a separate NVS key. On first import it reads legacy Heltec network, energy and login settings while leaving the old record intact. It disables migrated battery polling until wiring is checked. Fresh installs poll both UARTs. Use 115200 baud for provisioning. Check both good-frame counters, current signs, reported cells, protection word and pack NTC assignments.
2. Use a 5 V relay board verified to accept 3.3 V logic and release with the input HIGH. Power coils separately from the GPIOs. Verify inactive bias even when the controller is unpowered. Never permit 5 V backfeed. Test boot, brownout, restart and contact operation using indicators only. Leave K1 disconnected from the Newpowa jack until the electrical interface is identified. A relay state is a command, not proof of AC.
3. Open Settings at the gateway address on the local subnet. Configure the number of probes first with heat disabled. Compare IDs and warm one probe by hand. ROM IDs sort in ascending byte order at boot. An unexpected count or changed ID inhibits external readings. Recommission after replacing probes. Configure Probe 2 as ambient only if the second ID is outside the pack. In that mode it is excluded from both heating and auxiliary temperature rules. A missing configured device invalidates the shared set. Select only sensors attached to cells for heat control.
4. Assign the heater source, allowable limits and auxiliary rules. Keep the optional JBD cold exception disabled until the exact protection bit and discharge path are confirmed. Only isolated 0x0020 with discharge enabled and charge disabled can use the exception. Test opening the switch during heat, a disconnected sensor, a lost BMS and a failed discharge permissive. Check a separate high-limit cutoff with the controller disconnected. Commission one output at a time.
5. Check Settings, OLED, `/api/live` and MQTT `<base>/plant`. The physical state is `heat_switch`, the supply interlock is `heater_permit`, and actual command is `heater`. Check `heat_state`, `probe1_c`, `probe2_c`, `probe1_id`, `probe2_id`, `aux1` and `aux2`. K1 is `d.relay.contact` in live JSON. Use [signed commands](MQTT-Control.md) for inverter, plant, heater Off/Auto and auxiliaries only. No command bypasses the switch. A maintained inverter schedule requires a verified maintained remote, time sync and BMS permission. Never automatically toggle a momentary input.

Physical pin levels, relay behavior, sensors, RF and thermal protections still require bench testing.
