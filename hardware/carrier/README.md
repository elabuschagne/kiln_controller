# Carrier board (draft 0.1)

One through-hole PCB to replace proto boards A, B and C and the screw-terminal 12 V bus. It can be ordered bare from JLCPCB or PCBWay and soldered by hand, with no assembly service.

The ESP32 DevKit, the TCA9548A and the INA226 plug into sockets as now. The XY-MOS modules, the buck converter and the shunt stay off the board.

## Files

| File | What |
|---|---|
| `make_carrier.py` | Defines the parts and nets. It writes the schematic (`carrier.kicad_sch`), the symbols, the custom footprints (`carrier.pretty`) and the library tables, then checks KiCad's netlist against its own table |
| `make_carrier_pcb.py` | Placement: writes `carrier.kicad_pcb` with every footprint placed, the nets taken from KiCad's netlist of the schematic, the outline, ground planes on both sides, the antenna keep-out and the silkscreen labels |
| `route_carrier.py` | Autoroutes the board with Freerouting 1.9.0 (runs on Java 17; download the jar from its GitHub releases) and fills the ground planes |
| `export_gerbers.py` | Runs DRC and stops unless it is clean, then writes the Gerbers and drill files to `gerbers/<board>/` and zips them as `gerbers/<board>.zip` for upload |
| `carrier.kicad_dru` | One custom design rule, written by `make_carrier_pcb.py`: ground pads may have no thermal spokes where tracks crowd them out, since every ground pad also has a routed ground track |
| `carrier.pdf`, `carrier_ato.pdf` | The schematics |
| `layout.pdf`, `layout_ato.pdf` | The routed boards, one page per layer: front copper, back copper, silkscreen, outline |
| `gerbers/carrier.zip`, `gerbers/carrier_ato.zip` | Fabrication files to upload |

**Two variants:** they differ only in the fuse holders, and each is its own KiCad project.

| Variant | Project | Fuse holders | Fuses |
|---|---|---|---|
| Mini | `carrier.*` | Keystone 3568 | Mini (ATM) blade |
| Standard | `carrier_ato.*` | Littelfuse FLR 178.6165 | Standard (ATO) blade |

Add `--ato` to each script for the standard variant. The ATO holders are 4.5 mm wider; the PWM headers move along to make room, and the board size stays the same. The silkscreen title says which fuses the board takes.

Run them in this order. The board scripts need KiCad's own Python. Add `--ato` to each for the standard variant (and give `export_gerbers.py` the `carrier_ato.kicad_pcb` file):

```
python make_carrier.py
"C:/Program Files/KiCad/10.0/bin/python.exe" make_carrier_pcb.py
"C:/Program Files/KiCad/10.0/bin/python.exe" route_carrier.py path/to/freerouting-1.9.0.jar
python export_gerbers.py carrier.kicad_pcb
```

`make_carrier_pcb.py` also writes the net classes and the custom design rule into the project, so a copy KiCad saved over them can't drift.

**Close the project in KiCad before running these.** KiCad does not reload files changed behind its back, and saving from an open session overwrites them.

The board scripts overwrite the `.kicad_pcb`. Once you change anything on the board by hand in KiCad, stop running them and use **Tools > Update PCB from Schematic** instead; the board matches the schematic exactly (DRC's schematic parity check is clean), so that works.

## What is on it

**Power:**
- **12 V in:** one XT30 (male, J1) from the battery bus, which is fused 10 A there.
- **Protection:**
  - **D1 (1N5408):** across the input. It blows that fuse if the feed is ever reversed, and drops no voltage in normal use.
  - **D2 (P6KE20A):** clamps surges.
  - **C1 (470 µF):** the bulk capacitor that used to sit on the fan bus.
- **Fan supplies:** four outputs, each with a 3 A mini blade fuse (F1–F4) and a female XT30 (J2–J5): left, right, mixing and spare. They feed the XY-MOS modules' VIN+/VIN−. The flyback diodes stay at the modules' outputs.
- **Buck:**
  - **Feed:** the 2 A fuse F5 feeds the existing buck. Its leads solder into W1 (12 V in) and W2 (5 V out), with zip-tie holes for strain relief.
  - **Drop-in replacement:** fit U4 instead, a 7805-pinout switching regulator (Recom R-78E5.0-1.0 or Traco TSR 1-2450) with a low standby draw.
- **5 V to the DevKit:** through D3 (1N5817) into VIN, so a laptop on the DevKit's USB and the buck can be connected at the same time.

**XT30 polarity:** pad 1 is − and pad 2 is +, as KiCad's AMASS footprints mark them on the silkscreen.

**Logic:**
- **U1 ESP32 DevKit V1, 30-pin:** antenna end over the top edge, with no copper under it on either side. A clear area in front of its USB-C end leaves room for a cable.
- **U2 TCA9548A and U3 INA226:** the same pin rows and orientation as on proto boards B and C.

**Ports (JST-XH):** the silkscreen names every pin.

| Ref | Port | Pins |
|---|---|---|
| J6–J9 | XY-MOS triggers: left, right, mixing, spare | PWM (GPIO 26, 25, 32, 27), GND |
| J10–J14 | Sensors on multiplexer channels 0–4: outside, kiln, hotbox, spare, spare | 3V3, GND, SCL, SDA |
| J15 | Second I2C bus (for a second INA226, for example) | 3V3, GND, SCL2, SDA2 |
| J16 | Shunt sense, as the K2 harness today | VBS, IN+, IN− |
| J17 | Box DHT22, with a 10 k pull-up (R1) | 3V3, DATA, GND |
| J18 | GPIO 23 (the mixing fans' 4th wire) | 3V3, IO23, GND |
| J19 | GPIO 33 (external reset button) | 3V3, IO33, GND |
| J20 | Analog inputs | 3V3, A34, A35, GND |
| J21 | Expansion or fan tach | 3V3, IO16–19, GND |

The analog inputs have 1 k series resistors (R2, R4) and room for divider resistors (R3, R5), not fitted. R6 and R7 are I2C pull-ups for the main bus, not fitted, since the breakouts have their own.

Close JP1 only if there is no separate VBS lead: the INA226 then reads the bus voltage at the shunt's IN− screw.

## Board

- **Size and layers:** 140 × 105 mm, 2 layers, 1 oz copper, with four M3 holes.
- **Track widths:** they come from the net classes:

  | Net class | Nets | Track |
  |---|---|---|
  | Power12 | 12 V nets | 2 mm |
  | Power5 | Buck and 5 V nets | 1 mm |
  | Ground | GND | 1 mm |
  | Signals | Everything else | 0.3 mm, 0.2 mm clearance |

- **Ground:** routed as tracks to every pin, with ground planes poured on both sides over the top.
- **Silkscreen:** only the labels. Reference and value fields are hidden; the values stay on the fab layer.
- **Checks:** DRC is clean, with 0 violations, 0 unconnected items and 0 schematic parity issues.

## Before ordering

- **DevKit size:** measure the DevKit: body length and how far the antenna end reaches past pin 1. The footprint assumes 28.3 × 51.5 mm, with about 10 mm past pin 1.
- **TCA9548A orientation:** check it against your module. The footprint copies board B, with the module turned round and VIN at the top left.
- **XT30 polarity:** check the + and − marks against your connectors and the leads you will make up.
- **Fit check:** print `layout.pdf` at 100 % and set the modules, fuse holders and XT30s on it.
- **Ordering:** upload the zip from `gerbers/`, with 2 layers, 1.6 mm, 1 oz copper and HASL.
