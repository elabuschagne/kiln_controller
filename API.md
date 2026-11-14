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
| `GET /api/history?range=R` | JSON history; R is `1h`, `6h`, `12h`, `24h`, `3d`, `7d` or `30d`. Each row is temperature and humidity per sensor, then battery volts, then each fan's average speed |
| `GET /api/name` | JSON: the controller name and whether it is the default (`kiln`) |
| `GET /api/params` | JSON list of tuning parameters: name, value, default, allowed range, unit and meaning |

The log is the same text that goes to USB serial. `/api/log` is held in RAM and is lost on restart. `/api/saved-log` holds the same lines in flash across restarts (up to 32 kB per file, written within 5 seconds of being logged); `<clock>` is Unix time, or 0 when the board had no internet to set its clock. Each boot starts with a `[kiln] firmware ...` line giving the reason for the restart.

History rows run oldest to newest, `interval` seconds apart, with the newest `age` seconds old. Each row is `[temp1, rh1, temp2, rh2, temp3, rh3, volts, left, right, mix]`, with `null` where a sensor had no reading. The last three are the fans' average speed in % over the row (off counts as 0), `null` before firmware 0.27.0.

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

`hot_off_bat_dt` (3 C) protects the battery. While the battery is below 13.0 V with the fans running, the panel is not covering them, so they stop once the hotbox is less than `hot_off_bat_dt` warmer than the kiln. At 13.0 V and above (charging) `hot_off_dt` applies, so free solar power still moves even a little heat. `/api/status` shows `control.heatDry` while the fans run on this rule, and `control.inletDew`, the incoming air's dew point.

`mix_on_v` (13.2 V) and `mix_off_v` (12.7 V) are the mixing fans' own battery limits. The mixing fans draw about twice as much as all the vent fans, so on `mix_auto` they only run on solar power: only while the vent fans run, starting once the battery reads at least `mix_on_v` (the panel charging), and stopping once it has stayed below `mix_off_v` for a minute, after which they rest 10 minutes. The low-battery cutoff stops them as well. Each change is logged as `[ctl] mixing fans start/stop`.

`dew_relief`, `dew_margin`, `dew_run`, `dew_rest` and `dew_min_v` control condensation relief. The coldest inside surface is estimated from the hotbox air (or outside air, or the kiln air itself); condensation counts as likely when it is less than `dew_margin` (3 C) above the kiln air's dew point. While likely, with the fans off, the vent fans run bursts of `dew_run` (600 s; 300 s before firmware 0.28.1, when bursts ran at full speed) at least `dew_rest` (1500 s) apart, as long as the incoming air is at least `fan_off_gap` drier than the kiln and the battery reads at least `dew_min_v` (12.2 V) with the fans off. A burst ends early once condensation is no longer likely. `/api/status` shows it under `control.dew`.

`spd_auto` turns on automatic vent fan speed. While the vent banks run on auto, a PI loop on the battery voltage sets their speed: above `spd_v` (13.9 V) the panel has power to spare and they speed up, up to 100 %; below it they slow down to a floor that follows the battery, `spd_bat` (50 %) at 13.0 V and above, sliding down to `spd_min` (30 %) at `bat_cut_v`. `spd_kp` (30 %/V) and `spd_ki` (1 %/V/s) are the loop's gains. Each run starts at the floor, after the `fan_kick_s` start at full speed. The mixing fans have their own loop, holding the battery at `mix_spd_v` (14.0 V) between `mix_spd_min` (30 %) and 100 %: they draw the most, so they slow down first when the sun weakens and only speed up once the vent banks are at full speed. Their start and stop voltages (`mix_on_v`, `mix_off_v`) still apply. Outputs forced on keep the speed set with the `fan` command. `/api/status` shows it as `control.speedAuto`, `control.ventSpeed` and `control.mixSpeed`; the log notes every 10-point change as `[ctl] vent speed` or `[ctl] mixing speed`.

`bat_cut_v` and `bat_resume_v` are the low-battery cutoff (defaults for lead-acid: 12.1 V and 12.8 V). Once the battery has been at or below `bat_cut_v` for a minute, fans on auto stay off until it is above `bat_resume_v`; without a battery reading they stay off too. `bat_cut_v 0` turns the cutoff off. Fans forced on with the `fan` command or the status page ignore it, but not `bat_hard_v` below. `/api/status` shows it as `control.batteryLow`; MQTT as `battery_low`.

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
| `kiln/state` | JSON with every reading, water content, battery voltage, fan state and each output's mode (`mode_left`, `mode_right`, `mode_mix`: Auto, On or Off), each fan's current speed (`speed_left`, `speed_right`, `speed_mix`: %, 0 while off), the fan decision, WiFi signal, firmware version and uptime (retained); every 30 seconds and whenever a fan or its speed changes |
| `kiln/params` | JSON with the parameters Home Assistant can change: switches as `ON`/`OFF`, numbers as values (retained); on connect and whenever one changes |
| `kiln/set/<key>` | Commands, subscribed by the controller. `mode_left`, `mode_right`, `mode_mix`: `Auto`, `On` or `Off`, the same as the toggles on the status page. `fan_auto`, `mix_auto`, `dew_relief`: `ON` or `OFF`. `fan_on_gap`, `fan_off_gap`, `hot_on_dt`, `hot_off_dt`, `hot_off_bat_dt`, `heat_dry_dt`, `heat_dry_spare`, `hot_max`, `fan_min_run`, `fan_min_rest`, `dew_margin`, `bat_cut_v`, `bat_resume_v`, `bat_hard_v`, `mix_on_v`, `mix_off_v`: a value within the parameter's range. Other keys are ignored; each command is logged as `[mqtt] Home Assistant: ...` |
| `homeassistant/<component>/kiln_xxxxxx/<entity>/config` | Home Assistant discovery (retained) |

`box_temperature` and `box_humidity` come from the DHT22 in the electronics box (`null` while it is not connected).

The controller name (`kiln` unless renamed) and `homeassistant` are the defaults for the base topic and discovery prefix. Missing readings are sent as `null` (shown as unknown in Home Assistant). Hotbox entities are only announced while that sensor is connected. Discovery is re-sent whenever Home Assistant announces itself on `homeassistant/status`.
