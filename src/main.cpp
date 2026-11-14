#include <Arduino.h>

#include "battery.h"
#include "config.h"
#include "console.h"
#include "control.h"
#include "dht.h"
#include "fans.h"
#include "history.h"
#include "klog.h"
#include "mqtt.h"
#include "net.h"
#include "panel.h"
#include "params.h"
#include "sensors.h"
#include "settings.h"
#include "web.h"

void setup() {
  // Fans off before anything else. The parameters say how the outputs are driven.
  params::begin();
  fans::begin();

  Serial.begin(115200);
  Serial.println();
  logbuf::begin();
  klog("[kiln] firmware " FW_VERSION ", last restart: %s", resetReasonText());
  crashBegin();

  settings::begin();
  panel::begin();
  console::begin();
  sensors::begin();
  battery::begin();
  dht::begin();
  history::begin();  // mounts the filesystem
  control::begin();
  logbuf::startSaving();
  net::begin();
  mqtt::begin();
  web::begin();
}

void loop() {
  net::loop();
  panel::loop();
  console::loop();
  sensors::loop();
  battery::loop();
  dht::loop();
  control::loop();
  fans::loop();
  history::loop();
  logbuf::loop();
  mqtt::loop();

  if (web::restartDue()) {
    history::save();
    logbuf::flush();
    ESP.restart();
  }
}
