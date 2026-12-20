---
name: kiln-home-assistant
description: The kiln's Home Assistant side - the dashboard and animated kiln card, MQTT topics and controls, and the host they run on. Use when deploying or changing the dashboard or card, debugging MQTT or Home Assistant entities, working on the HA host, or exposing anything beyond the LAN.
---

# Kiln and Home Assistant

## Files and deploy

`homeassistant/README.md` has the files and steps: `sh deploy.sh` copies the
card and dashboard (and restarts HA itself when the card changed);
`sh deploy.sh restart` after other `configuration.yaml` changes. MQTT topics,
discovery and commands are in `API.md`; Home Assistant number boxes for
parameters come from `NUMBERS` in `src/mqtt.cpp`.

## The host ("nuc")

- SSH `elabuschagne@192.168.2.58` with this PC's existing key; use
  `-o BatchMode=yes`. Ubuntu 24.04, Docker.
- Compose project `~/homeassistant-iot`: containers `homeassistant` (:8123),
  `mosquitto` (host port 1884, the kiln's broker), `cloudflared`,
  `mqtt-bridge` (:8000). HA config is mounted from
  `homeassistant-iot/homeassistant/config` as `/config`.
- The host also runs an unrelated stack of the user's (its own Mosquitto on
  1883, Postgres, Caddy). Leave it alone.
- Tight on resources (about 3.7 GB RAM, root disk was 87 % full): check
  before adding containers.
- Secrets (e.g. the Cloudflare tunnel token) stay in `.env` files on the
  host, never in the repo. Anything exposed publicly goes behind Cloudflare
  Access limited to the user, never Tailscale Funnel. The kiln's own web page
  has no authentication.

## MQTT rule

The kiln's base topic is `kiln`. The bench board must never use it, or Home
Assistant commands reach both boards.
