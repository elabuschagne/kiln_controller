# Home Assistant dashboard

The kiln dashboard for Home Assistant on the nuc (Docker, config at `~/homeassistant-iot/homeassistant/config`, mounted as `/config`).

| File | Goes to | What it is |
|---|---|---|
| `www/kiln/kiln-card.js` | `/config/www/kiln/kiln-card.js` | The animated kiln card (`custom:kiln-card`), no add-ons needed |
| `dashboards/kiln.yaml` | `/config/dashboards/kiln.yaml` | The dashboard: the card, graphs, battery gauge, fan run times, events |
| `config-additions.yaml` | merged into `/config/configuration.yaml` | Loads the card, registers the dashboard, adds the daily fan run-time sensors |

## First install

1. Back up `configuration.yaml`, then add the contents of `config-additions.yaml`: the `extra_module_url` lines go inside the existing `frontend:` block, the `lovelace:` and `sensor:` blocks at the end.
2. `sh deploy.sh restart`

## Updates

- `sh deploy.sh` copies the card and dashboard. Home Assistant tells browsers to cache `/local` files for a month, so the card loads as `kiln-card.js?v=<hash>`. When the card has changed, the script updates that version in `configuration.yaml` and restarts Home Assistant by itself; otherwise just reload the page.
- Other `configuration.yaml` changes: `sh deploy.sh restart`.

## Controls

From firmware 0.19.0 the controller takes commands over MQTT (topics in `API.md`). Home Assistant gets Auto / On / Off selectors for each fan output, switches for automatic fan control, automatic mixing fans and condensation relief, and number boxes for the main tuning parameters. Every command is logged on the controller as `[mqtt] Home Assistant: ...`.
