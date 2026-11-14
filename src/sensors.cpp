#include "sensors.h"

#include <Wire.h>

#include "config.h"
#include "klog.h"

namespace {

constexpr uint8_t ADDR_SHT40 = 0x44;
constexpr uint8_t ADDR_MUX = 0x70;
constexpr uint8_t CMD_MEASURE_HIGH_PRECISION = 0xFD;
constexpr uint32_t MEASURE_MS = 10;  // datasheet max for high precision is 8.3 ms
constexpr uint8_t MAX_FAILS = 3;     // consecutive failed reads before a sensor shows as missing
constexpr uint32_t MUX_SEARCH_MS = 10000;  // how often to look for a multiplexer missing at boot

sensors::Mode wiring = sensors::Mode::Direct;
uint8_t sensorCount = 2;

sensors::Reading readings[sensors::MAX_SENSORS];
uint8_t fails[sensors::MAX_SENSORS] = {};
uint32_t errorCount[sensors::MAX_SENSORS] = {};
// Readings are written from the main loop and read from the web server task.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

enum class Phase { Idle, Measuring };
Phase phase = Phase::Idle;
bool firstCycle = true;
uint32_t cycleStart = 0;
uint32_t measureStart = 0;
uint8_t current = 0;
bool triggered = false;
uint32_t muxSearchMs = 0;

bool muxPresent() {
  Wire.beginTransmission(ADDR_MUX);
  return Wire.endTransmission() == 0;
}

void useMux() {
  wiring = sensors::Mode::Mux;
  sensorCount = 3;
}

TwoWire& busFor(uint8_t index) {
  return (wiring == sensors::Mode::Direct && index == 1) ? Wire1 : Wire;
}

bool selectChannel(uint8_t index) {
  if (wiring != sensors::Mode::Mux) return true;
  Wire.beginTransmission(ADDR_MUX);
  Wire.write(1 << index);
  return Wire.endTransmission() == 0;
}

uint8_t crc8(const uint8_t* data) {
  uint8_t crc = 0xFF;
  for (uint8_t i = 0; i < 2; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : (crc << 1);
    }
  }
  return crc;
}

bool trigger(uint8_t index) {
  if (!selectChannel(index)) return false;
  TwoWire& bus = busFor(index);
  bus.beginTransmission(ADDR_SHT40);
  bus.write(CMD_MEASURE_HIGH_PRECISION);
  return bus.endTransmission() == 0;
}

bool read(uint8_t index, float& tempC, float& humidity) {
  if (!selectChannel(index)) return false;
  TwoWire& bus = busFor(index);
  if (bus.requestFrom(static_cast<int>(ADDR_SHT40), 6) != 6) return false;
  uint8_t raw[6];
  for (uint8_t& b : raw) b = bus.read();
  if (crc8(raw) != raw[2] || crc8(raw + 3) != raw[5]) return false;

  const uint16_t rawTemp = (raw[0] << 8) | raw[1];
  const uint16_t rawHum = (raw[3] << 8) | raw[4];
  tempC = -45.0f + 175.0f * rawTemp / 65535.0f;
  humidity = constrain(-6.0f + 125.0f * rawHum / 65535.0f, 0.0f, 100.0f);
  return true;
}

void store(uint8_t index, bool ok, float tempC, float humidity) {
  bool wasOk;
  bool nowOk;
  portENTER_CRITICAL(&lock);
  wasOk = readings[index].ok;
  if (ok) {
    fails[index] = 0;
    readings[index].ok = true;
    readings[index].tempC = tempC;
    readings[index].humidity = humidity;
  } else {
    errorCount[index]++;
    if (fails[index] < MAX_FAILS && ++fails[index] == MAX_FAILS) readings[index].ok = false;
  }
  nowOk = readings[index].ok;
  portEXIT_CRITICAL(&lock);

  if (nowOk && !wasOk) {
    klog("[sensors] sensor %u online: %.1f C, %.0f %% RH", index + 1, tempC, humidity);
  } else if (!nowOk && wasOk) {
    klog("[sensors] sensor %u lost", index + 1);
  }
}

void scanBus(TwoWire& bus, const char* label) {
  String found;
  for (uint8_t address = 1; address < 127; address++) {
    bus.beginTransmission(address);
    if (bus.endTransmission() != 0) continue;
    char hex[8];
    snprintf(hex, sizeof(hex), " 0x%02X", address);
    found += hex;
  }
  klog("[i2c] %s:%s", label, found.length() ? found.c_str() : " nothing");
}

void startMeasurement() {
  triggered = trigger(current);
  measureStart = millis();
  phase = Phase::Measuring;
}

}  // namespace

namespace sensors {

void begin() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQUENCY_HZ);
  Wire.setTimeOut(50);
  // The second bus carries sensor 2 without a multiplexer, and the battery
  // monitor either way.
  Wire1.begin(PIN_I2C2_SDA, PIN_I2C2_SCL, I2C_FREQUENCY_HZ);
  Wire1.setTimeOut(50);

  if (muxPresent()) {
    useMux();
    klog("[sensors] multiplexer found, 3 sensors on channels 0-2");
  } else {
    wiring = Mode::Direct;
    sensorCount = 2;
    klog("[sensors] no multiplexer, 2 sensors on separate buses; will keep looking for one");
  }
  muxSearchMs = millis();
}

void loop() {
  const uint32_t now = millis();

  if (phase == Phase::Idle) {
    // A multiplexer that was loose or unpowered at boot is picked up when it
    // appears. Once found, the wiring stays mux until the next restart.
    if (wiring == Mode::Direct && now - muxSearchMs >= MUX_SEARCH_MS) {
      muxSearchMs = now;
      if (muxPresent()) {
        useMux();
        for (uint8_t i = 0; i < MAX_SENSORS; i++) {
          portENTER_CRITICAL(&lock);
          readings[i] = Reading();
          fails[i] = 0;
          portEXIT_CRITICAL(&lock);
        }
        klog("[sensors] multiplexer found after boot, 3 sensors on channels 0-2");
      }
    }
    if (firstCycle || now - cycleStart >= SENSOR_INTERVAL_MS) {
      firstCycle = false;
      cycleStart = now;
      current = 0;
      startMeasurement();
    }
    return;
  }

  if (now - measureStart < MEASURE_MS) return;

  float tempC = 0;
  float humidity = 0;
  const bool ok = triggered && read(current, tempC, humidity);
  store(current, ok, tempC, humidity);

  if (++current < sensorCount) {
    startMeasurement();
  } else {
    phase = Phase::Idle;
  }
}

Mode mode() { return wiring; }
uint8_t count() { return sensorCount; }

uint32_t errors(uint8_t index) { return index < sensorCount ? errorCount[index] : 0; }

void scanBuses() {
  klog("[i2c] expected: SHT40 at 0x44, multiplexer at 0x70, battery monitor (INA226) at 0x40 on the second bus");
  scanBus(Wire, "main bus (GPIO 21/22)");
  scanBus(Wire1, "second bus (GPIO 13/14)");
  if (wiring == Mode::Direct) return;
  for (uint8_t channel = 0; channel < 8; channel++) {
    Wire.beginTransmission(ADDR_MUX);
    Wire.write(1 << channel);
    if (Wire.endTransmission() != 0) continue;
    char label[24];
    snprintf(label, sizeof(label), "multiplexer channel %u", channel);
    scanBus(Wire, label);
  }
}

Reading get(uint8_t index) {
  Reading r;
  if (index >= sensorCount) return r;
  portENTER_CRITICAL(&lock);
  r = readings[index];
  portEXIT_CRITICAL(&lock);
  return r;
}

}  // namespace sensors
