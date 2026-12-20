---
name: kiln-firmware
description: Change, build and flash the kiln controller's ESP32 firmware, or add a parameter. Use whenever editing anything under src/, bumping the firmware version, flashing over WiFi or USB, choosing between the kiln and the bench board, or deciding which git branch a change belongs on.
---

# Kiln firmware: change, build, flash

## Where to work

- Work in the Orca worktree `C:\Users\myn2\orca\workspaces\kiln_controller\Kiln`.
  The Desktop checkout `C:\Users\myn2\Desktop\Projects\kiln_controller`
  shares the same repository but is left alone (uncommitted work in one is
  invisible in the other).
- Branches (GitHub `elabuschagne/kiln_controller`, public; each line grew from
  the one below it, and the skill and CLAUDE.md commits are cherry-picked onto
  all three working branches):

  | Branch | What it is |
  |---|---|
  | `elabuschagne/kiln-mains` | **Live on the kiln.** Mains build 0.37.x-mains (12 V / 20 A supply, no battery). Orca worktree. |
  | `elabuschagne/Kiln` | Solar build up to 0.36.1 (battery, charge controller). Dormant. |
  | `battery-monitor-and-low-power` | Solar build to 0.35.3. Desktop checkout. |
  | `main` | Initial commit only; GitHub's default branch. |

  Keep mains-only changes off the solar branches and the other way round.
  Merges are the user's call.

## Change

- Control logic: `src/control.cpp` / `control.h` (the doc comment at the top
  of `control.h` describes the live rules; keep it in step).
- Parameters: add the id before `Count` in `src/params.h`, a row in the same
  position in `src/params.cpp` (`{name, default, min, max, unit, help}`;
  name is the NVS key, at most 15 characters). Stored values override
  defaults, so a new default does not change a board that has a stored value.
  Optional Home Assistant number box: `NUMBERS` in `src/mqtt.cpp`. Document
  in `API.md`.
- Bump `FW_VERSION` in `src/config.h` with every flash (mains builds end in
  `-mains`), so `/api/status` proves the new firmware runs.

## Build and flash

- Build: `pio run` (must end in SUCCESS; read warnings).
- Kiln over WiFi: `pio run -e ota -t upload` (posts to
  `http://kiln.local/api/update`). The board restarts; poll `/api/status`
  every 10 s until `fw` shows the new version.
- Bench board over WiFi: `pio run -e ota-bench -t upload`
  (`http://kiln-bench.local/`). USB on COM3: `pio run -t upload`.
- **Which board:** CLAUDE.md says try the bench first, but the bench board is
  often off. If it does not answer, or the user is working at the kiln, flash
  the kiln directly. Check `/api/status` `wifi.hostname` before sending
  commands, so they reach the board you mean.
- The bench board must never use the kiln's MQTT base topic `kiln`, or Home
  Assistant commands reach both. It has default parameters, not the kiln's.

## Commands to the board

`POST /api/cmd` with `cmd=<console command>`, e.g. `set fan_off_gap 0.2`,
`fan all on` (both vent banks; `fan on` alone is refused), `fan mix on`, `fan all auto`, `i2c`. All commands in
`API.md`. Never set `fan_auto` or `mix_auto` without the user's say-so.
After a hand change to a tuned setting, record it as `kiln-tuning-job` says.

## Commit

Commit on the branch you built from, message saying what changed and the
version, ending with the attribution line the session asks for.
