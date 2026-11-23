# Schematic references

What each reference in `kiln.kicad_sch` is, and where it lives. Header pinouts are in `WIRING.md`. Every I2C plug uses the order 3V3, GND, SCL, SDA.

Letters: **A** board A header, **B** board B header, **K** board C header, **J** plug fitted on a module, **U** module or board, **F** fuse, **D** diode, **C** capacitor, **M** fan bank, **P** lead, **BT** battery, **PV** panel. **#PWR** and **#FLG** are power symbols and power flags, which are drawing aids only: nothing to buy or solder.

## Board A (5 × 7 cm proto board)

| Ref | What | Notes |
|---|---|---|
| U1 | ESP32 DevKit, 30 pins | In two 15-pin female header strips, rows 25.4 mm apart; antenna past the board edge |
| A1 | JST-XH 2-pin header | GPIO 26 to XY-MOS vent left (lead to J1) |
| A2 | JST-XH 2-pin header | GPIO 25 to XY-MOS vent right (lead to J2) |
| A3 | JST-XH 2-pin header | GPIO 32 to XY-MOS mixing (lead to J3) |
| A4 | JST-XH 3-pin header | Box DHT22: 3V3, DATA (GPIO 4), GND |
| A5 | JST-XH 3-pin header | Spare: 3V3, GPIO 23, GND (mixing-fan 4th wire, if ever used) |
| A6 | JST-XH 4-pin header | Main I2C (GPIO 22/21) to B1 |
| A7 | JST-XH 4-pin header | Second I2C (GPIO 14/13) to K1 (board C) |

## Board B (4 × 6 cm proto board)

| Ref | What | Notes |
|---|---|---|
| U2 | TCA9548A I2C multiplexer, 0x70 | In female header strips |
| B1 | JST-XH 4-pin header | Main I2C from A6, to U2 |
| B2 | JST-XH 4-pin header | SHT40 channel 0, outside air |
| B3 | JST-XH 4-pin header | SHT40 channel 1, kiln air |
| B4 | JST-XH 4-pin header | SHT40 channel 2, hotbox air |
| B6 | JST-XH 4-pin header | Spare, main I2C bus |

## Board C (3 × 7 cm proto board, near the battery)

| Ref | What | Notes |
|---|---|---|
| U6 | INA226 battery monitor, 0x40 | In a female header strip; use the small IN+/IN− pins, not the big current holes |
| K1 | JST-XH 4-pin header | Second I2C from A7 |
| K2 | JST-XH 3-pin header | Battery sense: VBS (from F3), IN+ (from RS1 pin 3 through F5), IN− (from RS1 pin 4) |

## 12 V side (mounting plate, no proto board)

| Ref | What | Notes |
|---|---|---|
| PV1 | Solar panel, 100 W | Voc 25.2 V |
| U8 | Renogy Wanderer 10 A PWM charge controller | LOAD output unused |
| BT1 | Battery, 12 V 12 Ah AGM | |
| F1 | Blade fuse, 2 A | Battery bus to the buck converter |
| F2 | Blade fuse, 10 A | Battery bus to the fans (+12V_FAN) |
| F3 | Blade fuse, 1 A | Battery bus to the INA226 VBS sense lead (K2 pin 1) |
| F4 | Blade fuse, 15 A, inline holder | Main fuse in the battery + lead, close to the battery terminal: battery to the shunt RS1, then the battery bus (charge controller, F1-F3) |
| RS1 | Shunt, 20 A / 75 mV (3.75 mΩ) | In the battery + lead between F4 and the battery bus, so all current in and out passes through it. Pin 1 (I+) big bolt on the battery side, pin 2 (I−) big bolt on the bus side, pin 3 (S+) and pin 4 (S−) the small sense screws at each end. Firmware `shunt_mohm` 3.75; `shunt_flip 1` if charging reads negative |
| F5 | Blade fuse, 1 A, inline holder | In the IN+ sense lead, at the shunt end: RS1 pin 3 to K2 pin 2. Protects the thin lead, not the INA226 |
| U9 | Buck converter, 12 V to 5 V | |
| P1 | The buck's USB-C lead | Plugs into the ESP32 (U1) |
| C1 | Electrolytic, 470 µF 25 V | Across the fan supply at the XY-MOS modules; mind the polarity |
| U10 | XY-MOS module | Vent fans left |
| U11 | XY-MOS module | Vent fans right |
| U12 | XY-MOS module | Mixing fans |
| J1 | JST-XH 2-pin header, soldered in U10's J1 holes | Lead from A1 |
| J2 | Same, on U11 | Lead from A2 |
| J3 | Same, on U12 | Lead from A3 |
| D1 | Diode SS34 (or 1N5819, 1N5822, UF4007) | Across U10's OUT+ / OUT−, stripe to OUT+ |
| D2 | Same | Across U11's output |
| D3 | Same | Across U12's output |
| M1 | Vent fan bank left, 6 fans | JST-SM lead |
| M2 | Vent fan bank right, 6 fans | JST-SM lead |
| M3 | Mixing fans, 2 | Hard-wired (3 A is at the JST-SM's limit) |

## Off the boards (not drawn as parts)

| What | Plugs into |
|---|---|
| SHT40 outside, kiln and hotbox, each on Cat 5 | B2, B3, B4 |
| DHT22 module in the electronics box | A4 |
