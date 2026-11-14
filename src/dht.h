#pragma once
#include <Arduino.h>

#include "sensors.h"

// DHT22 (AM2302) temperature/humidity sensor in the electronics box with the
// battery, on its own GPIO with a pull-up to 3V3 (see WIRING.md). Shown and
// sent to MQTT, not used by fan control.
//
// Nothing needs to be connected: without a reading it just reports ok = false.
namespace dht {

void begin();
void loop();

sensors::Reading get();
uint32_t errors();  // failed reads since boot

}  // namespace dht
