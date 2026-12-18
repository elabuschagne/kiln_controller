# Controller API

The controller serves HTTP on port 80 at `http://kiln.local/` (`http://<name>.local/` once renamed) (or its IP address; in setup mode, `http://192.168.4.1/`). There is no authentication: anyone on the same network can use every endpoint.

## Reading

| Endpoint | Returns |
|---|---|
| `GET /api/status` | JSON: firmware version, uptime, WiFi state, current sensor readings, fan state, and the fan control decision with its reason |
| `GET /api/diag` | JSON: reset reason, the last crash (`lastCrash`: task, program counter, exception cause, backtrace and which build; decode with `xtensa-esp32-elf-addr2line -pfiaC -e firmware.elf <addresses>` against that build), build time, clock, heap, flash usage, WiFi channel/BSSID, per-sensor read error counts, next log line number |
| `GET /api/log` | Plain text: the last 80 log lines as `<seq> <uptime seconds> <text>` |
| `GET /api/log?since=N` | Only lines numbered N or later |
| `GET /api/saved-log` | Plain text: the log kept in flash, which survives restarts, as `<clock> <uptime seconds> <text>` |
| `GET /api/saved-log?old=1` | The previous saved log file, from before the last rotation |
| `GET /api/history?range=R` | JSON history; R is `1h`, `6h`, `12h`, `24h`, `3d`, `7d` or `30d`. Each row is temperature and humidity per sensor, then battery volts, then each fan's average speed, then battery current |
| `GET /api/name` | JSON: the controller name and whether it is the default (`kiln`) |
| `GET /api/params` | JSON list of tuning parameters: name, value, default, allowed range, unit and meaning |

The log is the same text that goes to USB serial. `/api/log` is held in RAM and is lost on restart. `/api/saved-log` holds the same lines in flash across restarts (up to 32 kB per file, written within 5 seconds of being logged); `<clock>` is Unix time, or 0 when the board had no internet to set its clock. Each boot starts with a `[kiln] firmware ...` line giving the reason for the restart.

History rows run oldest to newest, `interval` seconds apart, with the newest `age` seconds old. Each row is `[temp1, rh1, temp2, rh2, temp3, rh3, volts, left, right, mix, amps]`, with `null` where a sensor had no reading. `left`, `right` and `mix` are the fans' average speed in % over the row (off counts as 0), `null` before firmware 0.27.0. `amps` is the mean battery current over the row (A, + charging), averaged from every 2-second reading, `null` before firmware 0.29.2.

## Commands

`POST /api/cmd` with a form field `cmd`. The command runs in the main loop and its output goes to the log. The reply is `{"ok":true,"log":N}`; read the output with `GET /api/log?since=N`.

| Command | Effect |
|---|---|
| `help` | List commands |
| `i2c` | Scan the I2C buses and list the addresses that answer |
| `fan <left\|right\|all\|mix> <1-100>` | Set the speed in %, used whenever that output runs (see `pwm_hz` below). Putting the output back on auto drops it again: back to the automatic speed (vent banks under `spd_auto`) or 100 % |
| `fan <left\|right\|all\|mix> <on\|off\|auto>` | Force a vent fan bank (`all` is both banks) or the mixing fans on or off, or hand it back to auto. Forced overrides fan control, the hotbox limit and the low-battery cutoff, but not the absolute limit `bat_hard_v`; every output is back on auto after a restart. `/api/status` shows each output's mode under `fans.modes` |
| `get` | List the tuning parameters and their values |
| `set <name> <value>` | Change a tuning parameter |
| `unset <name\|all>` | Put a tuning parameter back to its firmware default |
| `cal amps <A>` | Calibrate the battery current: sets `shunt_mohm` so the current flowing now reads `<A>` (from a meter or a bench supply). Needs at least 0.01 mV across the shunt |
| `save` | Write history to flash now |
| `history trim` | Drop history points from before the first battery reading (under 5 V counts as not yet wired) and save |
| `wifi outage` | Behave as if the saved WiFi has disappeared, to test the fallback to the setup network; lasts until restart |
| `name [<name>]` | Show the controller name, or rename it and restart (see `POST /api/name`) |
| `reboot` | Save history and restart |

The same commands can be typed into the USB serial monitor (115200 baud).

## Tuning parameters

Tuning parameters are values the firmware reads while running, so they can be changed without a reflash. A change takes effect at once and is kept in flash across restarts and firmware updates. Values outside the allowed range are refused. The parameters are defined in `src/params.cpp`.

`fan_auto` decides whether the controller switches the fans. At 0 (the default) the fans stay manual; the controller still works out its decision, shows it in `/api/status` under `control` and logs each change as `[ctl] fans would start/stop`. At 1 it switches both banks itself, except for a bank forced on or off with the `fan` command or the toggles on the status page. `mix_auto` is the same switch for the optional mixing fans. The rules are described in `src/control.h`.

`flush_run` and `flush_rest` control test flushes, used only while there is no outside sensor and the water gap is judged from the hotbox air. Still hotbox air can hold water the outside air does not (condensate evaporating off the roof in the morning sun), which would keep the fans off for good. So when there is enough heat but the water gap says no, and the fans have been off for `flush_rest` (1800 s), the fans run for `flush_run` (180 s) to bring in fresh air; then the normal rules decide from the new reading. `flush_run` 0 turns this off. `/api/status` shows `control.flush` while one runs.

`heat_dry_dt` and `heat_dry_spare` control the strong heat rule (needs a hotbox sensor). Hot air dries wood by its low relative humidity even when it holds more water than the kiln air, and the kiln only warms once air moves through it. So the fans also start when the hotbox is `heat_dry_dt` (12 C) warmer than the kiln, whatever the water gap. After the minimum run time they keep running while the hotbox is at least `hot_off_dt` warmer and the kiln air is at least `heat_dry_spare` (1 C) above the incoming air's dew point. `heat_dry_dt` 0 turns this off.

`hot_off_bat_dt` (3 C) protects the battery. While the battery is below 13.0 V with the fans running, the panel is not covering them, so they stop once the hotbox is less than `hot_off_bat_dt` warmer than the kiln. At 13.0 V and above (charging; from firmware 0.36.1 judged on the voltage smoothed over `spd_tau`, as single readings dip under the charge controller) `hot_off_dt` applies, so free solar power still moves even a little heat. `/api/status` shows `control.heatDry` while the fans run on this rule, and `control.inletDew`, the incoming air's dew point.

`out_close_dt` (2 C, firmware 0.36.0 and later) is the mild dry air rule. With an outside sensor and the panel charging (13.0 V and up), the vent fans also start when the water gap reaches `fan_on_gap` and the outside air is at most `out_close_dt` colder than the kiln, however little the hotbox adds: air that dry and that warm takes water out without cooling the kiln, and the panel pays for the fans. Running, they keep going while the gap stays above `fan_off_gap` and the outside air is within `out_close_dt` + 1 C; on the battery the hotbox rules alone decide. A negative value turns it off. `/api/status` shows `control.mildDry` while the fans run on this rule; Home Assistant has it as a number entity.

`mix_on_v` (13.2 V) and `mix_off_v` (12.7 V) are the mixing fans' own battery limits. The mixing fans draw about as much as all the vent fans together (measured 1.7 A against 1.85 A at 100 %), so on `mix_auto` they only run on solar power: only while the vent fans run, starting once the battery reads at least `mix_on_v` (the panel charging), and stopping once it has stayed below `mix_off_v` for a minute, after which they rest `mix_rest` (600 s; fixed at 10 minutes before firmware 0.28.3). The low-battery cutoff stops them as well. Each change is logged as `[ctl] mixing fans start/stop`.

`dew_relief`, `dew_margin`, `dew_run`, `dew_rest` and `dew_min_v` control condensation relief. The coldest inside surface is estimated from the hotbox air (or outside air, or the kiln air itself); condensation counts as likely when it is less than `dew_margin` (3 C) above the kiln air's dew point. While likely, with the fans off, the vent fans run bursts of `dew_run` (600 s; 300 s before firmware 0.28.1, when bursts ran at full speed) at least `dew_rest` (1500 s) apart, as long as the incoming air is at least `fan_off_gap` drier than the kiln and the battery reads at least `dew_min_v` (12.2 V) with the fans off. From firmware 0.35.4, by day a burst also needs the panel to put at least `dew_day_a` (0.2 A) into the battery with the fans off (0 turns the check off), so bursts at dawn, in the fading afternoon and in the half hour before dusk wait for dusk and the night's budget instead of running on the battery. From 0.35.5, `dew_night` (default 0) turns bursts at night off altogether: measured over the first week of December, a night burst moved the kiln air's water content by under 0.1 g/m3 and the dew margin by under 0.1 C, back within the hour, as the wood refills the air; set it to 1 to run them again within the night's budget. A burst ends early once condensation is no longer likely. `/api/status` shows it under `control.dew`.

From firmware 0.35.0 the bursts after dusk have a nightly budget: everything drawn after dusk, the board's own ~0.04 A (about 0.55 Ah a night) included, may come to `night_frac` (0.75) of the net charge the day put in, as counted at the shunt, spread evenly over `night_h` (14 h) from dusk; the remaining quarter covers charging losses and leaves the battery a little ahead. A burst only starts while the night's spend, plus what one burst takes, is within the share of the budget due so far (from 0.35.3; `control.night.burst` gives the burst's cost in Ah, learnt from the last night burst, 0.75 A × `dew_run` until then), so none runs straight after dusk on credit or starts only to be cut short, and a running one ends once the whole budget is spent, so on a sunny day the battery keeps some of the charge and can work its way up to full, and a cloudy day buys few bursts. The day starts after 10 minutes of the panel charging (0.1 A in, or 13.0 V) and dusk comes after 30 minutes without; until the first dusk after a power loss there is no budget; from 0.35.2 the day's count and the budget carry over a software restart (a flash, a reboot, a crash), and the charge in during the first 10 minutes is counted once the day is confirmed. If the battery is too full to take much in by day, the budget is instead the charge above `night_soc` (80 %) at dusk, whichever is more (`night_soc 100` turns that off). `night_frac 0` turns the budget off. `/api/status` shows it under `control.night` (`day`, `dayAh`, `budget` in Ah or null, `used`, `allowed`, and from 0.35.1 the settings `frac` and `hours`); from 0.35.1 MQTT sends it to Home Assistant too (`daytime`, `day_charge`, `night_budget`, `night_used`, `night_allowed`, the last three null by day), with `night_frac` and `night_h` as number entities, and the status page shows it under the condensation line with a bar: used so far, and a mark for what is due by now.

`spd_auto` turns on automatic vent fan speed. While the vent banks run on auto, a PI loop on the battery voltage sets their speed: above `spd_v` (13.9 V) the panel has power to spare and they speed up, up to 100 %; below it they slow down to a floor that follows the battery, `spd_bat` (50 %) at 13.0 V and above, sliding down to `spd_min` (30 %) at `bat_cut_v`. `spd_kp` (30 %/V) and `spd_ki` (1 %/V/s) are the vent loop's gains; the mixing fans' loop has its own, `mix_kp` (10 %/V) and `mix_ki` (1 %/V/s) (before firmware 0.28.3 both loops used `spd_kp` and `spd_ki`). P that is too high makes a loop hunt: the speed swings up and down every 5 s as each step's current change moves the battery voltage. Each run starts at the floor, after the `fan_kick_s` start at full speed. The mixing fans have their own loop, holding the battery at `mix_spd_v` (14.0 V) between `mix_spd_min` (30 %) and 100 %: they draw the most, so they slow down first when the sun weakens and only speed up once the vent banks are at full speed. They speed up no faster than `mix_ramp` (0.2 %/s, about 8 minutes from 5 % to 100 %; slowing down is not limited), since a quick step in their large current drops the battery voltage enough to set both loops hunting against each other and the charge controller (before firmware 0.28.3 they followed the loop at once). Their start and stop voltages (`mix_on_v`, `mix_off_v`) still apply; from firmware 0.33.0, under automatic speed they only start alongside the vent banks once those are at 100 %. Also from 0.33.0 they can run alone (`mix_alone_dt`, 5 °C): while the vent fans are off, for example because the outside air is too wet, they push the hot air that gathers under the roof down into the stack once the hotbox is that much warmer than the kiln and the panel is charging (`mix_on_v`), and stop below half that lead; `/api/status` shows this as `control.mixAlone`, and `mix_alone_dt 0` turns it off. From 0.33.0 both loops and the mixing fans' start and stop follow the battery voltage smoothed over `spd_tau` (30 s), and the vent banks' speed changes no faster than `spd_ramp` (0.5 %/s) either way: in weak sun the charge controller drops in and out of regulation and the voltage jumps by more than a volt with each change of load, which set the speed swinging between 30 and 55 % every 5 s. Outputs forced on keep the speed set with the `fan` command. `/api/status` shows it as `control.speedAuto`, `control.ventSpeed` and `control.mixSpeed`; the log notes every 10-point change as `[ctl] vent speed` or `[ctl] mixing speed`.

`shunt_mohm` (3.75 mΩ, a 20 A / 75 mV shunt) and `shunt_flip` (0) set the battery current reading (firmware 0.29.0 and later). The INA226 measures the voltage across the shunt on IN+/IN−; with IN+ on the battery side, current into the battery (charging) reads positive and current out negative. `shunt_flip 1` turns the sign round if the leads are the other way. Calibrate with `cal amps <A>` while a known current flows. `/api/status` shows `battery.a` (amps), `battery.shuntMv` and `battery.ohms`; MQTT sends `battery_current` and `battery_resistance` (mΩ).

`wifi_sleep` (1) and `cpu_mhz` (80) cut the controller's own current, which runs day and night (0.083 A at 12 V before firmware 0.29.3). `wifi_sleep` 1 lets the WiFi radio doze between beacons (modem sleep); it was kept off before 0.29.3 because the kiln's weak link lost requests, so set it to 0 if requests start timing out. `cpu_mhz` is the processor clock: 80, 160 or 240 MHz, other values rounding to the nearest; 80 is the lowest that keeps WiFi. Both apply at once and are logged as `[net] WiFi power save on/off` and `[kiln] processor clock`. While the setup access point is up (the first 10 minutes after a restart) the radio stays awake regardless.

Night radio schedule (firmware 0.31.0 and later): between `night_from_h` (1) and `night_to_h` (7) local time (Atlantic, with daylight saving; the clock comes from NTP), while the estimated charge `battery.soc` is below `radio_soc` (50 %), the WiFi radio goes off for `radio_off_min` (30) minutes at a time, then joins for about 2 minutes to report to Home Assistant and take commands, and goes off again. `night_radio` 0 turns it off. Before each off period the controller publishes fresh readings and disconnects from MQTT cleanly, so Home Assistant keeps the last values rather than showing the kiln unavailable; commands sent while the radio is off are lost, and the board does not answer HTTP. A wake that cannot join the WiFi just goes off again: the setup access point is never started by the schedule, only after a restart or by a daytime outage as before. The first off period of a night is logged as `[net] night radio schedule: ...`; `wifi.state` in `/api/status` reads `radio off (night)` or `night wake`. The fans, sensors and the on-board history carry on throughout.

`battery.ohms` is the resistance from the battery to the bus (battery, terminals, fuse, shunt and wiring together), measured whenever the current steps by at least 0.5 A between two readings (a fan bank starting or stopping): the voltage change divided by the current change, averaged over the steps. Each step is logged as `[battery] step`. It includes the battery's short-term sag under load, so it reads higher on a cold or flat battery; a healthy, full 12 Ah AGM with good connections should give well under 50 mΩ. Remove the breakout's own R100 when an external shunt is fitted, or it sits in parallel with it.

`battery.soc` is the estimated state of charge, 0-100 % (firmware 0.30.0 and later; missing until known), published to Home Assistant as `battery_charge`. The shunt current is added up against the capacity `bat_ah` (6 Ah; 12 Ah before firmware 0.32.0, but the kiln battery's capacity checks gave about 6 Ah), charging counted at `bat_eff` (0.9). Two fixed points pull the count back: **full**, at least 13.6 V with under 4 % of the capacity per hour going in for 30 minutes (the charge controller holding a charged battery; from firmware 0.32.0 judged on the current smoothed over about 2 minutes, as the charge controller's pulses restarted the 30 minutes, and before that 2 %), sets 100 % and is a starting point for the capacity check; **at rest**, after 3 hours with under 0.1 A drawn and under 0.02 A going in (before 0.32.0 under 0.1 A either way, so a weak morning charge counted as rest) (`battery.restH` counts the hours), the voltage gives the charge from an AGM resting-voltage table (11.80 V 0 %, 12.35 V 50 %, 12.85 V 100 %), and each hour at rest moves the count 30 % of the way to it. A **short rest** of 20 minutes to 3 hours, such as the gap between two condensation bursts (firmware 0.32.0 and later), moves it 10 % of the way, using the voltage just before the load returned, logged as `[battery] short rest ...`; the voltage has not quite recovered by then, so it errs low. The log shows each pull (`[battery] at rest ...`, `[battery] full ...`), and between two rest points at least 15 % apart (or a full point and a rest point) a `[battery] capacity check` with the capacity they imply: compare it with `bat_ah`, which the cold and wear both lower. The value is saved every 30 minutes; with nothing saved it starts from the voltage at rest, or 50 %. The estimate does not drive the fans yet.

`bat_cut_v` and `bat_resume_v` are the low-battery cutoff (defaults for lead-acid: 12.1 V and 12.8 V). Once the battery has been at or below `bat_cut_v` for a minute, fans on auto stay off until it is above `bat_resume_v`. From firmware 0.33.0, with `bat_comp 1` (the default) the cutoff judges the battery as if at rest: while it supplies the fans it adds back the drop across the measured resistance (current × `battery.ohms`, at most 0.3 Ω), so the fans' own load no longer trips it while the battery still holds about 70 %. `bat_resume_v` still uses the voltage as read. From firmware 0.34.0 the cutoff goes by the estimated state of charge instead: `bat_cut_soc` (50 %), held for a minute, as a cold battery sags under load for minutes, far more than the resistance step shows, and the voltage cutoff tripped with 60-70 % still in it. `bat_cut_v` then only applies while there is no estimate (after a power loss with nothing saved); `bat_cut_soc 0` goes back to it. From firmware 0.35.0 the saved charge carries the clock time: after more than an hour without power (the battery out, charged elsewhere or run flat) it is replaced at start-up by the resting voltage, or dropped until the next full or rest point if the battery was not at rest then. `bat_hard_v` stays a voltage limit; without a battery reading they stay off too. `bat_cut_v 0` turns the cutoff off. Fans forced on with the `fan` command or the status page ignore it, but not `bat_hard_v` below. `/api/status` shows it as `control.batteryLow`; MQTT as `battery_low`.

`bat_hard_v` (11.8 V) is the absolute limit, which even forced outputs obey. Once the battery has been at or below it for a minute, every output (both banks and the mixing fans) goes off and back to auto, and forcing one on with the `fan` command, the status page or Home Assistant is refused until the battery is above `bat_resume_v`. It cannot be turned off (10.5 V at the lowest). Without a battery reading it does nothing, so forced outputs still work on the bench. `/api/status` shows it as `control.batteryCritical`; MQTT as `battery_critical`.

`pwm_hz` (5000), `fan_kick_s` (2 s) and `mix_speed_wire` (0) control fan speed. Each output has a speed, 1-100 %, set with `fan <bank> <1-100>` or the number box on the status page, and used whenever it runs; speeds go back to 100 % after a restart. Below 100 % the output pulses at `pwm_hz`. A fan starting below 100 % runs at full speed for `fan_kick_s` first, since a low average voltage may not start it. `mix_speed_wire` 1 sends the mixing fans' speed on their 4th wire (GPIO 23, 25 kHz) instead, with GPIO 32 just switching their power. `/api/status` shows the speeds under `fans.speed`.

`fan_low_trig` sets how the fan outputs are driven: 0 for the MOSFET modules (pin high = on), 1 for relay boards that switch on when their input is pulled low.

```
curl http://kiln.local/api/params
curl -X POST http://kiln.local/api/cmd -d "cmd=set fan_on_gap 1.2"
curl -X POST http://kiln.local/api/cmd -d "cmd=unset fan_on_gap"
```

Example:

```
curl -X POST http://kiln.local/api/cmd -d "cmd=i2c"
curl "http://kiln.local/api/log?since=12"
```

## Other endpoints

| Endpoint | Effect |
|---|---|
| `POST /api/update` | Multipart upload of `firmware.bin`; flashes and restarts |
| `POST /api/reboot` | Restart |
| `POST /api/wifi` | Form fields `ssid`, `pass`; saves and restarts |
| `POST /api/reset` | Forget WiFi and restart into setup mode |
| `POST /api/name` | Form field `name`: rename the controller and restart. 1-24 lowercase letters, digits and hyphens. The name is the hostname (`http://<name>.local/`), is shown in the page header, and is the default MQTT base topic and part of the Home Assistant device name (`Kiln Controller <name>`), so a second board does not mix with the kiln. The default `kiln` keeps everything as before. Also on the WiFi page |
| `GET /api/mqtt` | JSON: MQTT settings (without the password) and connection state |
| `POST /api/mqtt` | Form fields `enabled` (1/0), `host`, `port`, `user`, `pass` (empty keeps the saved one), `base`, `prefix`; applies without a restart |
| `GET /api/scan` | WiFi scan; returns 202 while scanning, then 200 with the list |

## MQTT and Home Assistant

Set up on the MQTT page (`/mqtt`). With publishing on, the controller sends:

| Topic | Content |
|---|---|
| `kiln/status` | `online` / `offline` (retained; `offline` is the last will) |
| `kiln/state` | JSON with every reading, water content, battery voltage and current, fan state and each output's mode (`mode_left`, `mode_right`, `mode_mix`: Auto, On or Off), each fan's current speed (`speed_left`, `speed_right`, `speed_mix`: %, 0 while off), the fan decision, WiFi signal, firmware version and uptime (retained); every 30 seconds and whenever a fan or its speed changes |
| `kiln/params` | JSON with the parameters Home Assistant can change: switches as `ON`/`OFF`, numbers as values (retained); on connect and whenever one changes |
| `kiln/set/<key>` | Commands, subscribed by the controller. `mode_left`, `mode_right`, `mode_mix`: `Auto`, `On` or `Off`, the same as the toggles on the status page. `fan_auto`, `mix_auto`, `dew_relief`: `ON` or `OFF`. `fan_on_gap`, `fan_off_gap`, `hot_on_dt`, `hot_off_dt`, `hot_off_bat_dt`, `out_close_dt`, `heat_dry_dt`, `heat_dry_spare`, `hot_max`, `fan_min_run`, `fan_min_rest`, `dew_margin`, `bat_cut_v`, `bat_resume_v`, `bat_hard_v`, `mix_on_v`, `mix_off_v`, `spd_v`, `spd_bat`, `spd_min`, `mix_spd_v`, `mix_spd_min`, `spd_kp`, `spd_ki`, `mix_kp`, `mix_ki`, `mix_ramp`, `mix_rest`, `wifi_sleep`, `cpu_mhz`, `bat_ah`, `bat_eff`, `night_radio`, `night_from_h`, `night_to_h`, `radio_off_min`, `radio_soc`: a value within the parameter's range. Other keys are ignored; each command is logged as `[mqtt] Home Assistant: ...` |
| `homeassistant/<component>/kiln_xxxxxx/<entity>/config` | Home Assistant discovery (retained) |

`box_temperature` and `box_humidity` come from the DHT22 in the electronics box (`null` while it is not connected).

The controller name (`kiln` unless renamed) and `homeassistant` are the defaults for the base topic and discovery prefix. Missing readings are sent as `null` (shown as unknown in Home Assistant). Hotbox entities are only announced while that sensor is connected. Discovery is re-sent whenever Home Assistant announces itself on `homeassistant/status`.
