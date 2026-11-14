# Kiln controller

ESP32 firmware (PlatformIO, Arduino framework) for a solar-powered wood drying kiln: SHT40 sensors, two fan banks, captive-portal WiFi setup and a web admin page.

## Build and flash

- Build: `pio run`
- Flash over USB (COM3): `pio run -t upload`
- Flash over WiFi: `pio run -e ota -t upload` (posts to `http://kiln.local/api/update`)
- Bench board for development: named `kiln-bench`, at `http://kiln-bench.local/`; flash with `pio run -e ota-bench -t upload`. Try changes there before flashing the kiln

Bump `FW_VERSION` in `src/config.h` with each flash so `/api/status` confirms the new firmware is running.

## Talking to the running board

The board is at `http://kiln.local/`. Use the HTTP API in `API.md` to troubleshoot it: `/api/status`, `/api/diag`, `/api/log`, and `POST /api/cmd` for commands such as `i2c` and `fan left on`.

## Reference

- `HARDWARE.md`: every part in use or planned, with models and notes
- `WIRING.md`: harness colours and pin assignments
- `API.md`: HTTP endpoints and console commands
- `homeassistant/`: the Home Assistant dashboard and animated kiln card, with deploy steps
- `hardware/`: KiCad schematic (`kiln.kicad_sch`, now laid out by hand in KiCad; `python hardware/make_schematic.py` checks its connections against the intended nets without changing it, and `--generate` would overwrite the layout, so never use it; also run `kicad-cli sch erc`), `REFERENCES.md` (what each reference is), proto board layouts `board_a/b/c.png` and `.md` from `make_boards.py` (checks each layout against the schematic nets before drawing) and the WireViz harness diagram (`controller.yml`, render with `wireviz`). KiCad CLI: `C:/Program Files/KiCad/10.0/bin/kicad-cli.exe`; Graphviz: `C:/Program Files/Graphviz/bin`
- `src/config.h`: pins, timeouts and other constants
