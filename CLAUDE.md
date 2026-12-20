# Kiln controller

ESP32 firmware (PlatformIO, Arduino framework) for a solar wood drying kiln that dries firewood: SHT40 sensors, two vent fan banks and mixing fans, captive-portal WiFi setup and a web admin page. Since 2026-12-19 the kiln runs on a 12 V mains supply with the mains build (branch `elabuschagne/kiln-mains`); the solar/battery build lives on the other branches.

## Skills

Project knowledge lives in the skills under `.claude/skills/`:

- `kiln-status`: check-ins, live readings, how to judge drying
- `kiln-firmware`: where to work, branches, build, flash, parameters, board commands
- `kiln-control-design`: the building, air path, sensors, fan rules, the user's decisions and measured results
- `kiln-tuning-job`: the 08:10 unattended tuning run and its log doc
- `kiln-home-assistant`: dashboard, MQTT, the HA host

## Always

- Firewood, not lumber: judge everything by water removal; no wood-quality caveats.
- The user often thinks aloud: discuss observations, offer changes, act only on clear asks.
- Work in the Orca worktree `C:\Users\myn2\orca\workspaces\kiln_controller\Kiln`, not the Desktop checkout.
- Check which board you are on before flashing or sending commands; the bench board is often off.
- New project knowledge goes into these skills (or this file), never into Claude's local memory: the user wants it all in the repository. Edit skills on `elabuschagne/kiln-mains`, then cherry-pick the commit onto `battery-monitor-and-low-power` and `elabuschagne/Kiln` so every checkout has the same skills.
- Never set `fan_auto` or `mix_auto` without the user's say-so; never propose fan speed floors below 30 %; never suggest covering or insulating the transparent roof.

## Build and flash

- Build: `pio run`
- Flash over USB (COM3): `pio run -t upload`
- Flash over WiFi: `pio run -e ota -t upload` (posts to `http://kiln.local/api/update`)
- Bench board for development: named `kiln-bench`, at `http://kiln-bench.local/`; flash with `pio run -e ota-bench -t upload`. Try changes there before flashing the kiln when it is on; it is often off, and then the kiln is the target

Bump `FW_VERSION` in `src/config.h` with each flash so `/api/status` confirms the new firmware is running.

## Talking to the running board

The board is at `http://kiln.local/`. Use the HTTP API in `API.md` to troubleshoot it: `/api/status`, `/api/diag`, `/api/log`, and `POST /api/cmd` for commands such as `i2c`, `fan left on` and `fan all on`.

## Reference

- `HARDWARE.md`: every part in use or planned, with models and notes
- `WIRING.md`: harness colours and pin assignments
- `API.md`: HTTP endpoints and console commands
- `homeassistant/`: the Home Assistant dashboard and animated kiln card, with deploy steps
- `hardware/`: KiCad schematic (`kiln.kicad_sch`, now laid out by hand in KiCad; `python hardware/make_schematic.py` checks its connections against the intended nets without changing it, and `--generate` would overwrite the layout, so never use it; also run `kicad-cli sch erc`), `REFERENCES.md` (what each reference is), proto board layouts `board_a/b/c.png` and `.md` from `make_boards.py` (checks each layout against the schematic nets before drawing) and the WireViz harness diagram (`controller.yml`, render with `wireviz`). KiCad CLI: `C:/Program Files/KiCad/10.0/bin/kicad-cli.exe`; Graphviz: `C:/Program Files/Graphviz/bin`
- `hardware/carrier/`: draft through-hole carrier PCB to replace proto boards A-C (`make_carrier.py` generates the schematic and checks its netlist; `make_carrier_pcb.py`, run with KiCad's own python.exe, writes the placement and silkscreen labels; `route_carrier.py` autoroutes it with Freerouting 1.9.0 on Java 17). See its README
- `src/config.h`: pins, timeouts and other constants
