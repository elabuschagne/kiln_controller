---
name: kiln-control-design
description: How the solar wood kiln works physically and why its fan control is designed the way it is, with the user's decisions and measured results. Use before proposing or changing fan logic or settings, when explaining why the fans are on or off, when reasoning about heat, humidity, condensation or mould in the kiln, or when weighing a design idea.
---

# Kiln physics and fan control design

## What it dries

**Firewood, not lumber.** Only fast water removal matters. Never raise wood
quality concerns (checking, cracking, gentle schedules, species, thickness).
The real limits: heat, power, condensation and mould, and protecting the
hardware.

## The building and the air path

- Air path: outside → vent fans (left and right banks) → hotbox (inlet at the
  low end of the sloped roof) → enters the kiln at the ridge → down through
  the wood → into the bottom of a "chimney" duct on the tall wall → up to a
  high outlet vent. Hot air enters high; exhaust is drawn from low.
- **The hotbox is the heater:** a ~5 cm air gap between the transparent
  twin-wall polycarbonate roof and a black bitumen inner roof. The bitumen
  absorbs the sun (over 100 C measured in autumn with still air); the wood
  never sees direct sun. The kiln is heated only by hotbox air and heat from
  the inner roof. Never suggest insulating or covering the roof: it is the
  sun's way in.
- Still air in the hotbox collects condensate on cold nights (the roof
  radiates to the sky) and gives it back as the sun warms it: hotbox water can
  run far above the outside air's (19 Dec 2026: ~7.5 g/m3 against 4.3 still,
  falling fast once the fans ran).
- Mixing fans: two ~1.5 A water-cooling fans inside the kiln below a tarp
  baffle (no use against roof condensation), on GPIO 32.
- `hot_max` 60 C: above it the vent fans always run, to protect the roof and
  the sensor cable.

## Sensors (SHT40 on a TCA9548A mux; role = channel)

| Role | Channel | Where | Notes |
|---|---|---|---|
| 0 outside | 0 | fan inlet | needs shade; a sensor in sun reads far too warm |
| 1 kiln | 1 | mid-pile, near the wood | lags and reads smooth (thermal mass); cold pockets at the bottom of the pile go unmeasured |
| 2 hotbox | 2 | in the hotbox air gap | hottest point; cable runs mostly through the kiln |

Fan logic must keep working with the hotbox sensor absent.

## Fan rules every build keeps

- Both vent banks always switch together (they are the two sides of the
  kiln, not speed stages). Separate outputs only for wiring tests.
- On/off control with hysteresis on the water-content gap, not PID (speed
  loops on the solar build were PI on battery voltage).
- The decision is always computed and logged; it drives the fans only while
  `fan_auto` is 1 (`mix_auto` for the mixing fans). Never set either without
  the user's say-so. Forced on/off overrides the decision.
- Fan speed floor: 30 %. Below that they barely turn but still draw ~0.4 A.

## Mains build (live from 2026-12-19, branch `elabuschagne/kiln-mains`)

Small mould spots appeared, so the user fitted a 12 V / 20 A mains supply
(extension lead to the kiln) and disconnected the charge controller and
battery. Under the solar rules the kiln had sat at 90 % RH or more all day on
17-19 Dec with the vent fans off 21-24 h a day while the outside air was
drier: the likely cause.

0.37.2-mains rules (see the top of `src/control.h`):
- Vent fans run by default. They stop only when the outside air holds
  `wet_stop_gap` (1.0 g/m3) more water than the kiln air, or the hotbox is
  `cold_stop_dt` (3 C) colder than the kiln **and** the outside air is not at
  least `fan_off_gap` (0.2) drier. The user prefers cold dry air over keeping
  heat. Each stop clears at half its threshold; `fan_min_run` /
  `fan_min_rest` 300 s apply. No readings → fans run.
- Mixing fans run all the time; every fan at full speed. No battery logic,
  no condensation bursts, night radio off. The condensation risk is still
  shown on the page and in Home Assistant but drives nothing.
- No heaters or driers: the extension lead can't carry them. Cold outside air
  warmed a little by the pile has very low RH (-10 C at 90 % warmed to 0 C is
  about 40 %), at the cost of pile heat; below freezing, drying slows but
  mould stops.
- **Open decision (the user's):** how to weigh pile heat against lower
  humidity. Until the user decides, report the trade-off; do not move
  `cold_stop_dt` or `fan_off_gap`.
- Power path: the INA226 still sits in the supply path, so "battery" readings
  are the bus: 12.09 V idle, 11.63 V at 3.8 A with every fan on (~0.12 ohm in
  the wiring, ~4 % fan voltage lost; not serious).

## Solar build history (to 0.36.1, branch `elabuschagne/Kiln`), lessons kept

- Battery first: a tired 12 Ah AGM (~6-7.5 Ah usable, cold) must not be cycled
  deep. Free solar power could move any heat; on battery only a worthwhile
  hotbox lead (`hot_off_bat_dt`). Goal was net charge >= 0 on sunny days.
- `bat_hard_v` absolute limit (0.24.0) came after a forced-on bank, its Off
  lost on spotty WiFi, flattened the battery overnight.
- Night condensation bursts barely moved kiln water content or the dew margin
  (the wood refills the air within ~10 minutes) yet cost much of the battery;
  turned off (`dew_relief` 0, `dew_night` 0). Daytime bursts needed the panel
  carrying them (`dew_day_a`).
- PWM on XY-MOS modules: 20 kHz barely cut current; 5 kHz works (one fan
  ~130 mA at 100 %, ~30 mA at 50 %). Current is far from linear in duty.
- Mixing fans flapped ~40 times per weak-sun afternoon; `mix_rest` went to 900 s.
- Nightly budget: 75 % of the day's net charge (never "of the battery"),
  floor = charge above 80 % at dusk. Night radio off saved under 5 mA.
- The user spotted that a "dry, sunny, fans idle" day meant the heat rules
  were too strict (hot_on_dt 8 → 3, mild dry air rule `out_close_dt`).

## Ideas raised but not built

- Slow, low-speed condensation flush from first light, to stop the hotbox
  holding dew every morning (6 Nov: a strong-heat start blew in hotbox air at
  ~17 g/m3 against kiln ~13 as collector dew burnt off). Judge by the hotbox
  water peak.
- Dampers against natural convection at night, if measured overnight heat
  loss justifies them.
- A low-battery cutoff that adapts to the electronics-box temperature (solar).
- A fourth SHT40 low in the pile, to measure the cold pocket the kiln sensor
  misses (mains, 19 Dec).
- Solar verdict: the real fix for the solar build is a bigger, healthy battery.

## Solar-era details worth knowing

- Charge controller: Wanderer, battery type set to Sealed.
- The board itself draws ~0.04 A (~0.5 Ah a night), which ate small night
  budgets whole.
- Live values at the change to mains (stored on the board, still listed in
  `/api/params`): hot_on_dt 3, out_close_dt 2, hot_off_bat_dt 6, mix_on_v
  14.3, mix_off_v 13.6, mix_spd_v 14.4, mix_rest 900, spd_v 14.4, spd/mix
  floors 30 %, bat_cut_soc 50, bat_cut_v 12.3, bat_ah 7.5, night_frac 0.75,
  night_soc 80, dew_run 600, dew_relief 0, dew_night 0, night_radio 0,
  fan_on_gap 1.0 (0.4 since mains; unused by the mains rules).

## Working with the user on design

The user often thinks aloud ("spitballing"). Treat observations and
hypotheses as discussion: answer with numbers and caveats, offer a change at
most. Act only on clear asks. Decisions are made from a few days of data.
