---
name: kiln-status
description: Check how the kiln is doing right now or over the last days, and explain it. Use when the user asks "how do we look", "how is the kiln", "are the fans running", "why are the fans off", "is it drying", or wants a check-in, a status, or recent readings, fan events or trends from the live board.
---

# Kiln status check-in

The board is on the LAN only: `http://kiln.local/` (fixed IP 192.168.2.131).
Calls sometimes come back empty: retry once or twice before calling it down.

## Gather

1. Metrics per local day (the daily job uses the same script):
   `python tuning/analyze.py` from the Orca worktree (`tuning/` lives on
   `elabuschagne/kiln-mains`; from another checkout use
   `python C:/Users/myn2/orca/workspaces/kiln_controller/Kiln/tuning/analyze.py`) → JSON with `fw`, `control` (want, why, waterGap,
   heatDt), `tuned` settings, and per day: vent/mix hours, kiln RH and hours at
   80/85/90 % or more, kiln water content (avg, first, last), kiln temperature
   (min, max, first, last), hotbox lead while venting, hotbox water over
   outside while venting, the drying signal, bus voltage, and log events
   (start/stop reasons, restarts). The `notes` key explains each metric.
2. Hourly readings, when trends matter: `GET /api/history?range=3d` gives
   10-minute rows `[out t, out rh, kiln t, kiln rh, hotbox t, hotbox rh, V,
   left %, right %, mix %, A]`; the newest row is `age` seconds old. Water
   content (g/m3) = 216.7 * (rh/100 * 6.112 * exp(17.62 t / (243.12 + t))) /
   (273.15 + t). Print every 6th row with each air's water content.
3. Events: `GET /api/saved-log?old=1` then `/api/saved-log`; lines are
   `<unix clock> <uptime> <text>` (clock 0 = not yet set). Look for
   `[ctl] fans start/stop`, `forced`, `[kiln] firmware`, `last crash`.
4. Now: `GET /api/status` (fw, sensors list in role order, battery = bus,
   fans and modes, control.why) and `GET /api/params`.

## Judge (firewood: only water removal matters)

- **Drying signal first:** kiln water minus hotbox water while the vent fans
  run. Hotbox air is what flows into the kiln, so a positive gap is water the
  wood gives off. Kiln minus outside is second best, and misleading while the
  hotbox is still wet with condensate.
- **Mould risk:** hours with the kiln at 85 % RH or more, together with
  temperature: mould is dormant below about 0-5 C, so cold high RH matters
  less than mild high RH.
- **Heat:** the hotbox is the heater; judge heat by the hotbox lead over the
  kiln, not by outside temperature. On sunless days the hotbox adds nothing.
- **Hotbox condensate:** hotbox water above outside water while venting should
  fall toward 0 as the hotbox dries; a constant offset may be sensor
  calibration rather than water.
- A rise in kiln water content with fans running is good when the drying
  signal is positive (more water coming off the wood), bad when the extra
  arrived with the hotbox air.
- After a change in airflow, early readings can look worse: stirring moves
  cold, wet pockets from the bottom of the pile (unmeasured) past the
  mid-pile kiln sensor. Give it a day or two.
- Kiln sensor (role 1) sits mid-pile near the wood: it lags and reads smooth.
  Do not call a flat or offset trace a fault; check `/api/diag` error counts.

## Report

Lead with the answer in one sentence. Then a small table of readings (time,
outside / hotbox / kiln as t, RH, g/m3), the drying signal, and what changed.
Plain words, numbers with units. Use `kiln-control-design` for why the fans
do what they do, and `kiln-tuning-job` for the daily log.

## Data caveats in older history

- 2026-11-20 evening to 11-21: a car charger was on the battery (first minutes
  wired on the wrong side of the shunt, reading as discharge). Ignore that
  night for solar or fan analysis.
- 2026-12-19 14:19-14:21: fans forced on under 0.36.1 tripped the old battery
  cutoff (bus sagged to 11.64 V on the new mains supply). Mains firmware
  0.37.x has no battery cutoff.
- On mains (from 2026-12-19) the "battery" fields read the 12 V supply bus.
