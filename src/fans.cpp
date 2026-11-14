#include "fans.h"

#include "config.h"
#include "klog.h"
#include "params.h"

namespace {

constexpr fans::Bank BANKS[] = {fans::Bank::Left, fans::Bank::Right, fans::Bank::Mix};
constexpr uint8_t PINS[] = {PIN_FAN_LEFT, PIN_FAN_RIGHT, PIN_FAN_MIX};
const char* const NAMES[] = {"left bank", "right bank", "mixing fans"};
constexpr uint8_t MIX = 2;
// LEDC channels: every other one, as neighbouring channels share a timer and
// so a frequency.
constexpr uint8_t CHANNELS[] = {0, 2, 4};
constexpr uint8_t WIRE_CHANNEL = 6;
constexpr uint32_t WIRE_HZ = 25000;  // the 4-pin fan standard
constexpr uint8_t PWM_BITS = 10;
constexpr uint32_t PWM_MAX = (1 << PWM_BITS) - 1;

volatile bool state[3] = {false, false, false};
volatile uint8_t speeds[3] = {100, 100, 100};
bool attached[3] = {false, false, false};  // pin is on its LEDC channel
bool wireAttached = false;
uint32_t kickUntil[3] = {0, 0, 0};  // millis; 0 = no kick running
uint32_t pwmHz = 0;

bool lowTrigger() { return params::get(params::FanLowTrig) >= 0.5f; }
bool mixOnWire() { return params::get(params::MixSpeedWire) >= 0.5f; }

void detach(uint8_t index) {
  if (!attached[index]) return;
  ledcDetachPin(PINS[index]);
  attached[index] = false;
}

void writePin(uint8_t pin, bool high) {
  digitalWrite(pin, high ? HIGH : LOW);
  pinMode(pin, OUTPUT);
  digitalWrite(pin, high ? HIGH : LOW);
}

// The speed an output runs at right now: full while kicking.
uint8_t running(uint8_t index) { return kickUntil[index] ? 100 : speeds[index]; }

// The mixing fans' 4th wire. The transistor inverts: pin high pulls the wire
// low. Off or at full speed the pin stays low and the fans' own pull-up holds
// the wire high (full speed).
void applyWire() {
  const uint8_t pct = state[MIX] && mixOnWire() ? running(MIX) : 100;
  if (pct >= 100) {
    if (wireAttached) ledcDetachPin(PIN_MIX_SPEED);
    wireAttached = false;
    writePin(PIN_MIX_SPEED, false);
    return;
  }
  if (!wireAttached) {
    ledcSetup(WIRE_CHANNEL, WIRE_HZ, PWM_BITS);
    ledcAttachPin(PIN_MIX_SPEED, WIRE_CHANNEL);
    wireAttached = true;
  }
  ledcWrite(WIRE_CHANNEL, PWM_MAX * (100 - pct) / 100);
}

// Drives one output for the configured switch type.
//
// High trigger (MOSFET modules): the pin is driven high for on, low for off,
// or pulsed for a speed below 100 %.
//
// Low trigger (5 V relay boards with optocouplers): the pin is driven low for
// on and left floating for off. Driving it high would only reach 3.3 V, which
// on a 5 V board can leave the relay partly triggered. Relays cannot pulse.
void apply(uint8_t index) {
  const uint8_t pin = PINS[index];
  if (index == MIX) applyWire();
  if (lowTrigger()) {
    detach(index);
    if (state[index]) {
      writePin(pin, false);
    } else {
      pinMode(pin, INPUT);
    }
    return;
  }
  const bool pulse = state[index] && running(index) < 100 && !(index == MIX && mixOnWire());
  if (pulse) {
    if (!attached[index]) {
      ledcSetup(CHANNELS[index], pwmHz, PWM_BITS);
      ledcAttachPin(pin, CHANNELS[index]);
      attached[index] = true;
    }
    ledcWrite(CHANNELS[index], PWM_MAX * running(index) / 100);
    return;
  }
  detach(index);
  writePin(pin, state[index]);
}

}  // namespace

namespace fans {

void begin() { refresh(); }

void loop() {
  const uint32_t now = millis();
  for (uint8_t i = 0; i < 3; i++) {
    if (kickUntil[i] && static_cast<int32_t>(now - kickUntil[i]) >= 0) {
      kickUntil[i] = 0;
      apply(i);
    }
  }
}

void refresh() {
  const uint32_t hz = static_cast<uint32_t>(params::get(params::PwmHz));
  if (hz != pwmHz) {
    pwmHz = hz;
    for (uint8_t i = 0; i < 3; i++) detach(i);  // re-attached at the new frequency
  }
  for (Bank bank : BANKS) apply(static_cast<int>(bank));
}

void set(Bank bank, bool on) {
  const int index = static_cast<int>(bank);
  if (state[index] == on) return;
  state[index] = on;
  kickUntil[index] = 0;
  const uint32_t kickMs = static_cast<uint32_t>(params::get(params::FanKickS) * 1000);
  if (on && speeds[index] < 100 && kickMs > 0 && !lowTrigger()) kickUntil[index] = (millis() + kickMs) | 1;
  apply(index);
  if (on && speeds[index] < 100) {
    klog("[fans] %s on at %u %%", NAMES[index], speeds[index]);
  } else {
    klog("[fans] %s %s", NAMES[index], on ? "on" : "off");
  }
}

void setSpeed(Bank bank, uint8_t percent, bool quiet) {
  const int index = static_cast<int>(bank);
  percent = constrain(percent, 1, 100);
  if (speeds[index] == percent) return;
  speeds[index] = percent;
  apply(index);
  if (quiet) return;
  klog("[fans] %s speed %u %%%s", NAMES[index], percent, state[index] ? "" : " (when on)");
}

bool isOn(Bank bank) { return state[static_cast<int>(bank)]; }
uint8_t speed(Bank bank) { return speeds[static_cast<int>(bank)]; }
const char* name(Bank bank) { return NAMES[static_cast<int>(bank)]; }

}  // namespace fans
