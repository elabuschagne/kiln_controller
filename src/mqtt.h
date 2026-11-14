#pragma once
#include <Arduino.h>

// Optional MQTT publishing for Home Assistant. Configured from the /mqtt page
// (or POST /api/mqtt) and kept in flash; changes apply without a restart.
//
// Topics, with <base> defaulting to the controller name ("kiln"; see
// settings.h) and <prefix> to "homeassistant":
//
//   <base>/status    "online" / "offline" (retained; offline is the last will)
//   <base>/state     JSON with every reading and the fan state (retained),
//                    every MQTT_PUBLISH_MS and whenever a fan changes
//   <prefix>/<component>/<node>/<entity>/config
//                    Home Assistant discovery (retained), sent on connect and
//                    whenever Home Assistant announces itself on <prefix>/status
//
// Readings that are missing are sent as null, which Home Assistant shows as
// unknown. Entities for the hotbox sensor only exist while it is connected.
namespace mqtt {

struct Config {
  bool enabled = false;
  String host;  // IP address, DNS name, or a .local name
  uint16_t port = 1883;
  String user;  // empty: connect without credentials
  String pass;
  String base = "kiln";
  String prefix = "homeassistant";
};

void begin();
void loop();

// Safe to call from the web server task.
Config config();
void save(const Config& next);  // persists and reconnects with the new settings

// JSON for GET /api/mqtt: settings (never the password) and connection status.
String statusJson();
// One word for the status page: off, waiting, connecting, connected, error.
const char* stateName();

}  // namespace mqtt
