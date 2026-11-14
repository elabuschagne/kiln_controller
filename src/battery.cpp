#include "battery.h"

#include <Wire.h>

#include "config.h"
#include "klog.h"

namespace {

constexpr uint8_t ADDR_INA226 = 0x40;
constexpr uint8_t REG_CONFIG = 0x00;
constexpr uint8_t REG_BUS_VOLTAGE = 0x02;
constexpr uint8_t REG_MANUFACTURER = 0xFE;
constexpr uint16_t MANUFACTURER_TI = 0x5449;  // "TI"
// Continuous shunt and bus conversions, 1.1 ms each, averaged over 64: a new
// value about every 140 ms, with the ripple from the fans smoothed out.
constexpr uint16_t CONFIG = 0x4000 | (3 << 9) | (4 << 6) | (4 << 3) | 7;
constexpr float BUS_VOLTS_PER_BIT = 0.00125f;
constexpr uint32_t READ_MS = 2000;
constexpr uint32_t SEARCH_MS = 10000;  // how often to look again while it is missing
constexpr uint8_t MAX_FAILS = 3;

TwoWire& bus = Wire1;
bool found = false;
uint8_t fails = 0;
uint32_t lastMs = 0;
battery::Reading reading;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

bool readRegister(uint8_t reg, uint16_t& value) {
  bus.beginTransmission(ADDR_INA226);
  bus.write(reg);
  if (bus.endTransmission() != 0) return false;
  if (bus.requestFrom(static_cast<int>(ADDR_INA226), 2) != 2) return false;
  const uint8_t high = bus.read();
  value = (high << 8) | bus.read();
  return true;
}

bool writeRegister(uint8_t reg, uint16_t value) {
  bus.beginTransmission(ADDR_INA226);
  bus.write(reg);
  bus.write(value >> 8);
  bus.write(value & 0xFF);
  return bus.endTransmission() == 0;
}

bool detect() {
  uint16_t id = 0;
  if (!readRegister(REG_MANUFACTURER, id) || id != MANUFACTURER_TI) return false;
  return writeRegister(REG_CONFIG, CONFIG);
}

void store(bool ok, float volts) {
  bool wasOk;
  bool nowOk;
  portENTER_CRITICAL(&lock);
  wasOk = reading.ok;
  if (ok) {
    fails = 0;
    reading.ok = true;
    reading.volts = volts;
  } else if (fails < MAX_FAILS && ++fails == MAX_FAILS) {
    reading.ok = false;
  }
  nowOk = reading.ok;
  portEXIT_CRITICAL(&lock);

  if (nowOk && !wasOk) {
    klog("[battery] INA226 online: %.2f V", volts);
  } else if (!nowOk && wasOk) {
    klog("[battery] INA226 lost");
    found = false;
  }
}

}  // namespace

namespace battery {

void begin() {
  found = detect();
  if (!found) klog("[battery] no INA226 at 0x40 on the second bus (GPIO 13/14)");
  lastMs = millis() - READ_MS;  // first reading on the next loop
}

void loop() {
  const uint32_t now = millis();
  if (now - lastMs < (found ? READ_MS : SEARCH_MS)) return;
  lastMs = now;

  if (!found) {
    found = detect();
    if (!found) return;
  }
  uint16_t raw = 0;
  const bool ok = readRegister(REG_BUS_VOLTAGE, raw);
  store(ok, raw * BUS_VOLTS_PER_BIT);
}

Reading get() {
  portENTER_CRITICAL(&lock);
  const Reading r = reading;
  portEXIT_CRITICAL(&lock);
  return r;
}

}  // namespace battery
