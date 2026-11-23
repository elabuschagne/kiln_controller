# Hardware

Everything the kiln controller uses, what is installed and what is still to come. Pin assignments and harness colours are in `WIRING.md`.

## Solar power

| Part | Model | Notes |
|---|---|---|
| Solar panel | ECO-WORTHY 12V 100W, N-type bifacial, 16BB | Vmp 21.6 V, Imp 4.69 A, Voc 25.2 V, Isc 4.92 A (all ±3 %). 905 × 585 × 30 mm, 5.4 kg, MC4 connectors, 4 mm² × 900 mm leads |
| Charge controller | Renogy Wanderer 10 A, PWM | Holds the battery at about 14.0–14.1 V once charged (absorption), throttling the panel. A PWM controller ties the panel to battery voltage while charging, so the panel delivers at most about Imp × 14 V ≈ 65 W, not its 100 W rating |
| Battery | 12 V 12 Ah AGM (lead-acid) | Resting about 12.4 V at 70 %. Sags about 0.45 V with all vent fans running. Low-battery cutoff set for lead-acid (`bat_cut_v` 12.0 V under load, about 12.45 V resting or 70 %, so it does not sit run down through cold nights; `bat_resume_v` 12.8 V) |
| Fuse holders | Nilight blade fuse holders | F1 buck feed (2 A), F2 fans (10 A), F3 VBS sense (1 A), F4 main battery fuse (15 A), plus a 1 A one in the shunt's IN+ lead. Only 5 A and up on hand: the 1 A and 2 A fuses and the extra holders are still to buy |
| Main power bus | Close to the battery terminals | The INA226's VBS sense wire and the fan feed both come from here |

## Controller

| Part | Model | Notes |
|---|---|---|
| Microcontroller | ESP32 dev board (ESP32-D0WD-V3, 4 MB flash, `esp32dev`), USB-C | Bought as a two-pack; one spare. On the bench USB port COM3; at the kiln reachable as `kiln.local` / 192.168.2.131 |
| Power supply | 12 V → 5 V buck converter with a USB-C plug into the ESP32 | Bought as a two-pack; one spare. Fed from the battery side through a fuse, not the charge controller's load output, so the ESP32 stays up when the controller disconnects the load |
| I2C multiplexer | TCA9548A breakout | Address 0x70 on GPIO 21/22. Channels 0–2 carry sensors 1–3; RST and A0–A2 unconnected |
| Battery monitor | INA226 breakout (generic, pins In+, In−, VBS, ALE, SCL, SDA, GND, VCC) | Address 0x40 on the second I2C bus (GPIO 13/14). Voltage on VBS (to the main power bus through a 1 A fuse) and battery current from the external shunt on IN+/IN−. Ships with an **R100** shunt, which must be removed: left on, it sits across the sense leads and the reading comes out far too low |
| Battery shunt | 20 A / 75 mV (3.75 mΩ), RS1 | In the battery + lead between the main fuse F4 and the bus, IN+ (through a 1 A fuse) on the battery side. Firmware 0.29.0 and later read it (`shunt_mohm`, `shunt_flip`, `cal amps`). Checked on the bench at 0.9 A against a bench supply and a multimeter |

## Sensors

| Part | Model | Qty | Notes |
|---|---|---|---|
| Temperature and humidity | SHT40 breakout (pins VIN, 3VO, GND, SCL, SDA) | 3, all installed | Address 0x44, so they need the multiplexer. Each on its own Cat 5 cable (colours in `WIRING.md`) |
| Temperature and humidity, electronics box | DHT22 / AM2302 | 1 | In the electronics box with the battery, on GPIO 4 (it was the outside stand-in until the outside SHT40 was fitted on channel 0). For a temperature-adjusted battery cutoff later. −40 to 80 °C, about ±0.5 °C, ±2-5 % RH; older units tend to read humidity high and can stick near 99 % after fog. Wiring in `WIRING.md` |
| Temperature and humidity, unused | DHT11 | Spare | 0-50 °C only, so no use in a Canadian winter |

Sensor roles follow the multiplexer channel:

| Channel | Role | Status |
|---|---|---|
| 0 | Outside air at the fan inlet | Installed |
| 1 | Kiln air, near the wood stack | Installed |
| 2 | Hotbox air, between the transparent roof and the bitumen inner roof | Installed (the former outside sensor) |

Sensors in direct sun or touching the bitumen read far above the air temperature. Both the hotbox and the outside sensor need shade or a radiation shield (a short white tube open at both ends, or stacked white plates).

## Fans and switching

| Part | Model | Qty | Notes |
|---|---|---|---|
| Vent fans | 120 × 120 × 25 mm 12 V 3-pin PC case fans, hydro bearing: rated 0.12 A ±10 %, 1200 RPM ±10 %, 43.28 CFM (73.5 m³/h) free air, 24.18 dBA, operating 10.8–13.2 V, starting 7 V max, 40,000 h life | 12 | All twelve: about 1.44 A (17 W) and at most 880 m³/h in free air, less against the hotbox and outlet restriction. While the battery is held at about 14 V during charging they run above their 13.2 V maximum. Two banks, left (GPIO 26) and right (GPIO 25), six fans each, wired in parallel. They push outside air into the hotbox, then the kiln; the kiln air leaves through a chimney duct to a high outlet vent. Tach wires unconnected for now |
| Mixing fans | 2 × 12 V water-cooling case fans, labelled about 1.5 A each, measured 0.84 A each at 12 V | Fitted below the baffle | Output on GPIO 32. Measured 1.7 A together at 100 %, about the same as all twelve vent fans (1.85 A), so they run only with the vent fans and only on solar power (`mix_on_v` / `mix_off_v`). `mix_auto` off by default |
| Switching, temporary | 8-channel 5 V relay board with optocouplers, Songle SRD-05VDC-SL-C relays (pins VCC, GND, IN1–IN8) | 1 | IN1 left bank, IN2 right bank. Switches on when the input is pulled high (`fan_low_trig` 0). Powered from the ESP32's 5V pin; 5 V coils, so never 12 V |
| Switching, final | MOSFET switch modules, trigger high = on | 4 bought, on the way | Replace the relay board: left bank, right bank, mixing fans, one spare |

## Kiln structure

- **Load:** firewood. Wood quality (checking, cracking) does not matter, so the control is tuned only for removing water quickly, within the limits of heat, battery and condensation.

- **Hotbox:** about a 5 cm air gap between the transparent outer roof and a black bitumen inner roof. The bitumen has been measured at over 100 °C with no airflow, so the controller runs the fans above `hot_max` (60 °C) to protect the roof and the sensor cable.
- **The wood never sees direct sun.** The bitumen inner roof absorbs all of it, and heats the kiln through warm air from the hotbox and by radiating down onto the stack.
- **Air path:** outside → fans → hotbox (in at the low end of the sloped roof) → into the kiln at the ridge → down through the stack → bottom of the chimney duct on the tall wall → up to the high outlet vent.
- **Outlet vent:** smaller than the fans' total area, so the fans work against back pressure. A second outlet, drawing from low in the kiln, is planned.

## Cabling

| Cable | Used for | Notes |
|---|---|---|
| Cat 5 | Each SHT40 sensor | Blue VIN, green 3VO (insulated), green/white GND, orange SCL, brown SDA; see `WIRING.md` |
| High-temperature wire, silicone or PTFE, about 26 AWG, four cores | The short section of a sensor cable inside the hotbox | Only needed where a cable passes through the hotbox; the hotbox sensor cable otherwise runs through the kiln |
| Two-to-one sensor combiner | Two sensors without a multiplexer | No longer used |

## Planned

| Part | Purpose | Notes |
|---|---|---|
| Second INA226 (optional) | Panel or fan current | Needs a different address (bridge A0: 0x41). The panel's 25.2 V Voc is within the INA226's 36 V limit. Check which wire the Renogy controller switches before measuring on the panel side |
| Second outlet vent, with a gravity backdraft flap | More airflow; no heat loss through the chimney at night | Draws from low in the kiln, away from where the air comes in |
| Dead-fan detection (optional) | Fan tach monitoring | CD74HC4067 16-channel analogue multiplexer (select GPIO 16–19, signal GPIO 27), one 1N4148 per tach wire, one 10 kΩ pull-up |
| External reset button (optional) | Reset WiFi from outside the enclosure | Any momentary button on GPIO 33; the BOOT button does the same now |

## Still unknown

- Real airflow through the kiln (the fans' 880 m³/h is free air; back pressure from the hotbox and the small outlet reduces it).
- Where the 0.45 V sag with the fans running comes from: at 1.44 A a healthy 12 Ah AGM should drop only a few hundredths of a volt, so most of it is probably wiring, fuses or connections between the battery and the main bus, or a tired battery.
- Which wire the Renogy Wanderer switches (panel positive or negative).
