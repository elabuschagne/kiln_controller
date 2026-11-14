#pragma once
#include <Arduino.h>

// Fans, switched by MOSFET modules (XY-MOS): the left and right vent banks,
// which push outside air through the kiln, and optional mixing fans inside the
// kiln. All are off at boot. They change on a manual command, or under
// control.h while fan_auto (vent banks) or mix_auto (mixing fans) is on.
//
// Each output has a speed, 1-100 %, used whenever it is on. Below 100 % the
// module's pin is pulsed at pwm_hz, so the fans see a lower average voltage.
// The mixing fans have a 4th (PWM) wire: with mix_speed_wire at 1 their speed
// goes out on PIN_MIX_SPEED at 25 kHz instead (inverted, as an open-drain
// transistor pulls the wire low), and their module just switches the power.
// A fan starting below 100 % gets fan_kick_s at full speed first. Speeds start
// at 100 % after every restart. With fan_low_trig at 1 (relay boards) there is
// no PWM: on is fully on.
namespace fans {

enum class Bank { Left, Right, Mix };

void begin();  // needs params::begin() first
void loop();   // ends start-up kicks
void set(Bank bank, bool on);
void setSpeed(Bank bank, uint8_t percent, bool quiet = false);  // 1-100; quiet: no log line
void refresh();  // re-drives the outputs, after a parameter changes
bool isOn(Bank bank);
uint8_t speed(Bank bank);  // the set speed, also while off or kicking
const char* name(Bank bank);

}  // namespace fans
