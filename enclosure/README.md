# Sunrail V3 · printable enclosure · Rev B

A 182 × 118 × 48 mm indoor desktop case for the [wired Heltec controller](https://github.com/Dustpan95/Sunrail/blob/hardware/field-bench/docs/Heltec-Wired.md). The dimension excludes projecting hardware, the toggle, cables and antenna. Keep the DC converter and power switching outside. Use only low-voltage signal and control wiring here. This vented prototype has no environmental or electrical enclosure rating.

![Rendered case and open base, wiring omitted](Preview.jpg)

The render uses the printable geometry with a simulated display, filled lettering and simplified components. Wiring, strain relief and the lid-mounted processor are omitted from the open base view. The eight main 3MF files are single-part geometry in mm. Use your own printer and material profiles.

**Rev B changes only the full-size base.** Keep existing lid and retainer prints. The 73 mm relay footprint and short isolators have separate fit prints. See the [four-sheet wiring and template PDF](../docs/wiring/Sunrail-V3-Wiring.pdf) for header numbers, signal paths, field supply checks, heater input and printable 1:1 templates.

This base has a solid wall where earlier prints had a 6.65 mm round opening. If you already printed the earlier base, you can keep it. The optional [rear plug](Sunrail-Rear-Plug.3mf) prints wide face down. Test the loose fit from outside, then secure the rim with a small dab of adhesive compatible with your filament.

## Start with fit checks

1. Print [Fit-base](Fit-base.3mf) and [Fit-cap](Fit-cap.3mf). Deburr the 7.45 × 3.75 mm side-entry pocket. Clear the 0.2 mm bridge membrane through the 4.6 mm bolt bore before inserting the nut. Seat a regular M4 hex nut with parallel flats against the pocket walls. Check an M4 × 25 mm screw through the test cap. Also try the switch in the 6.45 mm hole and cut an M3 thread in the small 2.75 mm pilot with your tap or a spare M3 screw. The test piece is disposable.
2. Print [Fit-Heltec](Fit-Heltec.3mf) and the final [Retainer](Retainer.3mf). Check the board, buttons, display and harness as described below. Check the standoff height, thread engagement and plug fit with your actual hardware before the long prints.
3. Print [Fit-relay](Fit-relay.3mf) and [Fit-ADuM](Fit-ADuM.3mf) at 100%. Overlay the four holes with the unpowered relay PCB. Check the short isolator sits without solder tails touching the floor. The paper alternative on sheet 4 must be printed at actual size on US Letter. Confirm its 50 mm scale bar.
4. Print one [Base](Base.3mf) and one [Lid](Lid.3mf). Start with a 0.4 mm nozzle, 0.20 mm layers, four perimeters, five top and bottom layers, 20% gyroid, PETG, normal bridge detection and no automatic supports. The lid prints face down. Keep the supplied orientations. Centre the two large pieces on separate plates. Both fit the MK4S bed. Review the nut slots and 11 mm underside recess bridges in the slicer. The lid lettering is recessed about 0.5 mm. A contrasting paint fill is optional.

## Fasteners and assembly

| Quantity | Item | Use |
|---|---|---|
| 4 each | M4 × 25 mm screw and standard M4 nut, 7 mm across flats | Lid |
| 4 | M3 × 10 mm button head | H retainer, 7 mm engagement into printed posts |
| 4 sets | M2.5 × 5 + 6 male/female standoffs, nuts and short screws | Relay board |
| 1 | Maintained SPST with nominal 6 mm threaded bushing, washer and nut | Heater Auto / Off |
| As needed | Thin nonconductive foam pads, 2.5 mm nylon ties, edge protection, sleeving | Board support, wiring and strain relief |

The [52Pi T-0008](https://wiki.52pi.com/index.php/T-0008) includes M2.5 standoffs, nuts and screws. Confirm the screw depth on the actual parts. No heat-set inserts are used.

### Base

- Orient the six front slots towards you. Clear all four M4 membranes, then slide in the nuts from the interior before fitting electronics. Hold loose nuts in place during assembly with a small piece of tape. Snug by hand. Do not crush the printed bosses.
- The right bay fits a **73 × 50 × 18.5 mm** module with four Ø3.1 mm PCB holes. Terminals face front. Centre at X127 Y51 mm from the front left outside corner. A [matching module listing](https://www.walmart.com/ip/19883113589) gives **67 × 44.5 mm** centre spacing. Verify on your board. Slot centres are X93.5/160.5 and Y28.75/73.25 mm. Each 3.1 × 4.1 mm slot allows ±0.5 mm adjustment along Y. No drilling is needed for the nominal pattern. If it differs, change PITCH in build.py and regenerate. Never modify the PCB.
- Thread each 5 + 6 standoff down through the 3.8 mm web. Secure from below with an M2.5 nut. Check full nut engagement and clear threads. Attach the PCB from above with short M2.5 screws. Check underside solder clearance. Keep metal away from tracks. K1 through K4 run left to right. Route to the marked opening even if the module numbers run the other way.
- Both [short ADuM1201 boards](https://electropeak.com/adum1201-digital-isolator-module-for-usb-can) use a **15.3 × 10.5 mm** nominal footprint. Each pocket measures 16.1 × 11.3 mm internally and has 3.1 mm relief for underside solder tails under the two header rows. Mount the long axis front to back, ISO-A at VE and ISO-B at JBD. Face the field ends forward, logic ends back. Only use insulating support under the PCB. Secure with thin dielectric mounting tape on the central land or a lightly tensioned nylon tie through the tunnel with an insulating spacer that keeps pressure off the chip and leads. Leave each isolation barrier clear. Restrain the harness separately.
- Route sleeved cables through the lay-in slots before closing. The lid fingers leave 10 mm high openings, 10 mm wide for the UARTs and 11 mm wide for each relay, power and temperature. Fit strain relief and chafe protection. The printed openings alone cannot restrain cables.

### Lid

- Keep the original LoRa antenna connected directly to the [Heltec V3 IPEX socket](https://heltec.org/project/wifi-lora-32-v3). The two rear slots are for power and sensor cables. There is no separate antenna connector on the enclosure. Leave slack in the coax for lifting the lid, and keep it clear of the retainer, posts and lid seam. If the antenna stays outside, lay its lead through a spare gap in a rear cable slot with chafe protection. Check the fit before tightening. The exact antenna and coax shape have not been modeled.

- The [Heltec V3.2 drawing, page 13](https://resource.heltec.cn/download/WiFi_LoRa_32_V3/datasheet/HTIT-WB32LA_V3.2.pdf) gives a 50.2 × 25.5 × 10.2 mm bare assembly. Place it display down on the inside of the face-down lid, with the USB end at the nearest short edge. The two small holes give recessed access to the buttons. Check which one is BOOT on your board. Use a blunt insulating tool. The 19 × 14 mm side opening assumes a slim USB plug.
- Support the long PCB margins with thin, compliant insulation, allowing for solder bumps. The target front PCB plane is 6.6 mm below the lid interior, 1.35 mm beyond the support rails. Fit the H retainer across the back with four M3 × 10 button heads. Use a soft pad only on a suitable flat area to remove play. The retainer plane is 13.6 mm below the lid interior. Do not clamp glass, components, a connector or antenna coax. Keep the header rows open and route the coax before fitting the retainer. Check actual clearances without force.
- Install the SPST in the 3 mm panel. Allow 16 × 17 × 28 mm behind it, including insulated terminals. Use continuity to orient the closed position toward AUTO. The switch closes GPIO41 to controller ground. Fit 10 kΩ to 3.3 V. Opening inhibits K2. AUTO permits automatic starts when the other conditions pass. Never put heater current or external voltage on the switch input.
- Leave a service loop between lid and base. Unplug USB before lifting the lid. Confirm wiring, isolation and relay polarity with all loads disconnected. Keep the inverter jack disconnected until characterized. Use an independent thermostat and thermal fuse in the heater power path. The software switch cannot interrupt a welded relay or a shorted sense wire.

## Regenerate and inspect

Install Python 3.12, DejaVu Sans Bold and the dependencies below. Run from this directory.

```sh
python -m pip install cadquery==2.7.0 numpy==2.3.5
python build.py /tmp/sunrail-case
```

The script generates eight oriented STLs, eight 3MFs, an assembled three-solid STEP, reference meshes in assembly coordinates and a check report. Use the oriented files for printing. The STEP contains the printed case parts only. If editing layout constants, check locations of lettering, harness slots and keep-outs too. Model checks include closed edge pairs and positive mesh volume, valid individual CAD solids, interference between printed parts, and clearance to simplified board, switch and connector envelopes. Actual boards, solder, cables, screw heads, switch dimensions, temperature rise, radio performance and print tolerance need a physical check.
