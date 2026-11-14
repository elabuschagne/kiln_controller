#pragma once
#include <Arduino.h>

// Battery voltage from an INA226 on the second I2C bus (GPIO 13/14), address
// 0x40, battery + on its VBS pin. Only the bus voltage is read for now; the
// shunt (IN+/IN-) is not wired yet, so there is no current reading.
//
// The INA226 is looked for at boot and again every few seconds while it is
// missing, so plugging it in later needs no restart.
namespace battery {

struct Reading {
  bool ok = false;  // false until a good read, and again after repeated failures
  float volts = 0;
};

void begin();  // after sensors::begin(), which starts the second bus
void loop();

Reading get();  // safe to call from the web server task

}  // namespace battery
