# Wiring reference

## Sensor harness (Cat 5)

One Cat 5 cable runs to each SHT40 temperature/humidity sensor. The colours are the same for all three sensors.

| # | Wire colour | SHT40 pin | Controller end |
|---|---|---|---|
| 1 | Blue | VIN | 3V3 |
| 2 | Green | 3VO | Not connected (see note) |
| 3 | Green/White | GND | GND |
| 4 | Orange | SCL | I2C clock (see below) |
| 5 | Brown | SDA (marked SOA on the board) | I2C data (see below) |

Unused conductors: Blue/White, Orange/White, Brown/White.

Note: 3VO is a 3.3 V output from the sensor board's own regulator. Leave the green wire unconnected at the controller end and insulate it.

## Two-to-one combiner harness

Joins two sensor cables to the controller for the two-sensor wiring. Positions 1-5 carry sensor 1 and positions 6-10 carry sensor 2, in the same order as the sensor harness.

Power is shared: white and brown are short bridging wires inside the combiner, so only red (3V3) and black (GND) run to the controller for power. Six wires reach the controller in total: red, black, green, blue, orange and yellow.

| # | Wire colour | Signal | Goes to |
|---|---|---|---|
| 1 | White | VIN 1 | Bridge to position 6 (red) |
| 2 | Not connected | (3VO 1) | |
| 3 | Brown | GND 1 | Bridge to position 8 (black) |
| 4 | Green | SCL 1 | ESP32 GPIO 22 |
| 5 | Blue | SDA 1 | ESP32 GPIO 21 |
| 6 | Red | VIN 1 + 2 | ESP32 3V3 |
| 7 | Not connected | (3VO 2) | |
| 8 | Black | GND 1 + 2 | ESP32 GND |
| 9 | Orange | SCL 2 | ESP32 GPIO 14 |
| 10 | Yellow | SDA 2 | ESP32 GPIO 13 |

Caution: the colours do not carry the same meaning as on the Cat 5 sensor harness. Blue is VIN on the Cat 5 but SDA here, green is 3VO there but SCL here, and brown is SDA there but GND here. Match by position, not by colour.

## Where SCL and SDA land

### With the TCA9548A multiplexer (three sensors)

| Sensor | Orange (SCL) | Brown (SDA) |
|---|---|---|
| 1 | SC0 | SD0 |
| 2 | SC1 | SD1 |
| 3 | SC2 | SD2 |

Multiplexer to ESP32: VIN to 3V3, GND to GND, SDA to GPIO 21, SCL to GPIO 22.

### Without the multiplexer (two sensors)

| Sensor | Orange (SCL) | Brown (SDA) |
|---|---|---|
| 1 | GPIO 22 | GPIO 21 |
| 2 | GPIO 14 | GPIO 13 |

## Battery monitor (INA226)

On the second I2C bus, address 0x40 (A0/A1 pads as supplied). Battery voltage on VBS and battery current from the shunt RS1 on IN+/IN−. Remove the breakout's R100.

| INA226 pin | Goes to |
|---|---|
| VCC | 3V3 |
| GND | ESP32 GND and battery − (straight from the battery terminal, not the solar controller's load output) |
| SCL | GPIO 14 |
| SDA | GPIO 13 |
| VBS | Battery +, through a 1 A fuse near the battery |
| ALE | Not connected |
| In+ | RS1 sense screw on the battery side (pin 3), through the 1 A fuse F5 at the shunt end |
| In− | RS1 sense screw on the bus side (pin 4) |

## DHT22 sensor (electronics box)

One DHT22 (AM2302) in the electronics box with the battery, data on GPIO 4. It does not use I2C or the multiplexer; its readings are for display and MQTT only. (It was outside, standing in for the SHT40 now on multiplexer channel 0.)

| DHT22 pin (left to right, grille facing you) | Goes to |
|---|---|
| 1 VCC | 3V3. Not 5 V: the data line is pulled up to the supply, and 5 V would damage the ESP32 pin |
| 2 DATA | GPIO 4, with a 4.7 kΩ pull-up from DATA to 3V3 at the ESP32 end |
| 3 | Not connected |
| 4 GND | GND |

The DHT22s in use are on small black three-pin modules labelled **−, out, +**: + to 3V3, out to the GPIO, − to GND. The module has two SMD parts fitted, most likely a 10 kΩ pull-up (out to +) and a decoupling capacitor, plus an empty footprint (usually a power LED). Check before relying on it: about 10 kΩ between out and + confirms the pull-up, and about 0 Ω between the + pin and the sensor's own VCC leg rules out a series diode (a diode would drop 0.3-0.7 V, below the DHT22's 3.3 V minimum on the ESP32's 3V3). The module's pull-up is enough in the box.

Do not move it to GPIO 34/35: they are input-only, and the ESP32 has to pull the data line low to start each reading.

## XY-MOS fan modules

One module per output (left bank, right bank, mixing fans). VIN+ to +12 V through the fan fuse, VIN− to battery −, OUT+ to the fans' +, OUT− to the fans' −. The module switches the − side, so OUT− is not ground. TRIG/PWM to the output's GPIO (below) and the GND beside it to ESP32 GND. Rated for a 3.3-20 V trigger and up to 20 kHz PWM, but at 20 kHz the module switches too slowly to hold the duty: 5 kHz (the firmware default) tracks the speed setting best.

- Fit a fast diode across OUT+ / OUT− (stripe to OUT+): SS34, 1N5819, 1N5822 or UF4007. It takes the spike from the fan cable's inductance each time the MOSFET turns off. Do not put a capacitor across the output: the MOSFET would short it at every pulse.
- A 100-470 µF, 25 V or higher electrolytic across VIN+ / VIN− at the modules steadies the supply.
- Leave the fans' tach wires unconnected: with the − side switched, the fan ground floats while the MOSFET is off.

## Proto boards and plugs

Three double-sided proto boards with JST-XH headers (drawn in `hardware/kiln.kicad_sch`; hole-by-hole layouts and checklists in `hardware/board_a.md`, `board_b.md` and `board_c.md`). Modules sit in female header strips. Every I2C plug uses the same order: 3V3, GND, SCL, SDA.

Board A (5 × 7 cm): the ESP32, antenna past the top edge, USB-C (power from the buck) at the bottom.

| Header | Pins | Goes to |
|---|---|---|
| A1 | PWM (GPIO 26), GND | XY-MOS vent left, XH-2 soldered in its J1 holes |
| A2 | PWM (GPIO 25), GND | XY-MOS vent right |
| A3 | PWM (GPIO 32), GND | XY-MOS mixing |
| A4 | 3V3, DATA (GPIO 4), GND | Box DHT22 |
| A5 | 3V3, GPIO 23, GND | Spare (mixing-fan 4th wire) |
| A6 | 3V3, GND, SCL (GPIO 22), SDA (GPIO 21) | B1 |
| A7 | 3V3, GND, SCL2 (GPIO 14), SDA2 (GPIO 13) | K1 (board C) |

Board B (4 × 6 cm): the TCA9548A.

| Header | Pins | Goes to |
|---|---|---|
| B1 | 3V3, GND, SCL, SDA | A6; multiplexer SCL/SDA |
| B2-B4 | 3V3, GND, SCL, SDA | SHT40 ch 0 (outside), 1 (kiln), 2 (hotbox), from SC0/SD0, SC1/SD1, SC2/SD2 |
| B6 | 3V3, GND, SCL, SDA | Spare, main bus |

Board C (3 × 7 cm, can be cut after column U): the INA226, mounted near the battery so the sense leads stay short.

| Header | Pins | Goes to |
|---|---|---|
| K1 | 3V3, GND, SCL, SDA | A7; INA226 |
| K2 | VBS, IN+, IN− | VBS to battery + through F3 (1 A); IN+/IN− to the shunt RS1's sense screws, with the 1 A inline fuse F5 in IN+ at the shunt end (the INA226's small pins, not its big current holes) |

Sensor Cat 5 at the plug: blue to 3V3, green/white to GND, orange to SCL, brown to SDA; green (3VO) cut back and insulated. Unused multiplexer pins (RST, A0-A2, SC3-SD7) and the INA226's ALE stay unconnected.

The TCA9548A row spacing (7 holes, 17.8 mm) was estimated from a photo: check it drops into two columns with 6 empty holes between before soldering its strips.

Fuses (all blade fuses, inline holders): F4 15 A main fuse in the battery + lead, close to the battery terminal, ahead of the shunt and the battery bus; from the bus F1 2 A (buck), F2 10 A (fans; 7.5 A if that wire is thinner than 1.5 mm²) and F3 1 A (VBS sense). The two sense-lead fuses are there for the thin wire, not the INA226.

The 12 V side (battery bus, fuses, buck, XY-MOS power, diodes, fans) is on the mounting plate, not on a proto board: ferrules on stranded wire into the screw terminals, JST-SM for the vent fan leads, the mixing fans hard-wired.

## ESP32 pin assignments

Pin numbers are defined in `src/config.h`.

| Function | GPIO | Status |
|---|---|---|
| Status LED (onboard) | 2 | In use |
| Reset button (BOOT) | 0 | In use |
| Fan bank left (XY-MOS TRIG/PWM) | 26 | In use; pulsed for speed |
| Fan bank right (XY-MOS TRIG/PWM) | 25 | In use; pulsed for speed |
| Mixing fans (XY-MOS TRIG/PWM) | 32 | In use; pulsed for speed |
| Mixing fans 4th (PWM) wire, optional | 23 | Only with `mix_speed_wire` 1, through an open-drain transistor (2N7000/BSS138: gate via 100 Ω, drain to the blue wires, source to GND) |
| I2C main bus SDA / SCL | 21 / 22 | In use |
| I2C second bus SDA / SCL | 13 / 14 | In use (battery monitor; sensor 2 in two-sensor wiring) |
| DHT22 electronics box (data) | 4 | In use |
| Spare analog inputs | 34 / 35 | Free (battery voltage moved to the INA226) |
| Fan tach mux select S0-S3 | 16, 17, 18, 19 | Reserved |
| Fan tach mux signal | 27 | Reserved |
| External reset button | 33 | Reserved |
