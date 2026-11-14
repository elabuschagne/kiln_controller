#pragma once
#include <Arduino.h>

// SHT40 temperature/humidity sensors. All SHT40s share one I2C address, so
// the wiring is detected at boot:
//
//   Mux:    a TCA9548A answers on the main bus; sensors 1-3 are on its
//           channels 0-2.
//   Direct: no multiplexer; sensor 1 is on the main bus and sensor 2 on the
//           second bus. Sensor 3 is unavailable.
//
// Moving from direct to mux wiring needs no firmware change, only a restart.
namespace sensors {

constexpr uint8_t MAX_SENSORS = 3;

enum class Mode { Direct, Mux };

struct Reading {
  bool ok = false;  // false until a good read, and again after repeated failures
  float tempC = 0;
  float humidity = 0;  // % relative humidity
};

void begin();
void loop();

Mode mode();
uint8_t count();  // sensors reachable with the detected wiring
Reading get(uint8_t index);

// Failed reads since boot (no answer or a corrupted reply). A count that keeps
// climbing on a connected sensor points at the cable.
uint32_t errors(uint8_t index);

// Logs every device that answers on each bus. Main loop only.
void scanBuses();

}  // namespace sensors
