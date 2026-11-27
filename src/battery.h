#pragma once
#include <Arduino.h>

// Battery voltage from an INA226 on the second I2C bus (GPIO 13/14), address
// 0x40, battery + on its VBS pin. Current comes from the voltage across the
// shunt on IN+/IN- (shunt_mohm): IN+ on the battery side, so current out of
// the battery reads as negative and charging as positive (shunt_flip 1 turns
// that round).
//
// The INA226 is looked for at boot and again every few seconds while it is
// missing, so plugging it in later needs no restart.
namespace battery {

struct Reading {
  bool ok = false;  // false until a good read, and again after repeated failures
  float volts = 0;
  float shuntMv = 0;  // IN+ minus IN-
  float amps = 0;     // into the battery: + charging, - discharging
  // Resistance from the battery to the bus, from how far the voltage moves
  // when the current steps (a fan bank starting or stopping): battery,
  // terminals, fuse, shunt and wiring together. 0 until the first step.
  float ohms = 0;
  // State of charge, 0-100 %, NAN until known. See the notes below.
  float soc = NAN;
  // Hours the battery has been at rest (|current| below 0.1 A); 0 while not.
  float restHours = 0;
};

// State of charge: the shunt current is added up (coulomb counting; charge
// counted at bat_eff, as lead-acid does not store all of it) against the
// capacity bat_ah. Counting drifts, so it is pulled back to two fixed points:
//   - full: at least 13.6 V with under 2 % of the capacity going in (about
//     0.25 A for 12 Ah) for 30 minutes, which is the charge controller holding
//     a charged battery (absorption or float). Sets 100 %.
//   - at rest: after 3 hours with under 0.1 A in or out (in practice nights
//     with the fans off), the battery voltage is close to its resting voltage,
//     which gives the charge from an AGM table. Each further hour at rest
//     moves the count 30 % of the way to it.
// Each pull is logged with the difference, and between two rest points far
// enough apart the capacity they imply is logged too. The value is kept in
// flash every 30 minutes so a restart does not lose it, with the clock time:
// after more than an hour without power (the battery out, charged elsewhere or
// flat) the saved value is replaced by the resting voltage at start-up, or
// dropped until the next fixed point if the battery was not at rest then.

void begin();  // after sensors::begin(), which starts the second bus
void loop();

Reading get();  // safe to call from the web server task

// The mean current of every reading (one each 2 s) since the last call, so a
// history point covers the whole minute, not one instant. False when there was
// no good reading. Main loop only.
bool takeMeanAmps(float& amps);

}  // namespace battery
