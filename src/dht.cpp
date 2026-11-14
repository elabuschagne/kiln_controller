#include "dht.h"

#include <driver/gpio.h>
#include <esp_timer.h>

#include "config.h"
#include "klog.h"

namespace {

// A DHT22 needs at least 2 s between reads.
constexpr uint32_t READ_MS = 2500;
constexpr uint8_t MAX_FAILS = 3;
constexpr uint32_t START_LOW_US = 1100;  // host start signal, at least 1 ms
constexpr uint32_t TIMEOUT_US = 120;     // longest any single level should last
constexpr uint32_t ONE_US = 40;          // a high level longer than this is a 1 bit (0 ~27 us, 1 ~70 us)

struct Sensor {
  uint8_t pin;
  const char* name;
  sensors::Reading reading;
  uint8_t fails;
  uint32_t errors;
};

Sensor box = {PIN_DHT_BOX, "electronics box", {}, 0, 0};
uint32_t lastMs = 0;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;     // guards the readings
portMUX_TYPE timing = portMUX_INITIALIZER_UNLOCKED;  // interrupts off while the bits arrive

// How long the pin stays at `level`, in us, or -1 if longer than TIMEOUT_US.
int32_t lasts(gpio_num_t pin, int level) {
  const int64_t start = esp_timer_get_time();
  while (gpio_get_level(pin) == level) {
    if (esp_timer_get_time() - start > TIMEOUT_US) return -1;
  }
  return static_cast<int32_t>(esp_timer_get_time() - start);
}

bool readRaw(uint8_t pin, uint8_t data[5]) {
  const gpio_num_t gpio = static_cast<gpio_num_t>(pin);
  pinMode(pin, OUTPUT);
  digitalWrite(pin, LOW);
  delayMicroseconds(START_LOW_US);
  pinMode(pin, INPUT_PULLUP);

  // The reply takes about 5 ms; with interrupts on, WiFi or a timer could
  // stretch a pulse and flip a bit.
  bool ok = true;
  portENTER_CRITICAL(&timing);
  // The sensor answers 20-40 us after release: low 80 us, high 80 us, then
  // 40 bits, each a 50 us low followed by a short (0) or long (1) high.
  if (lasts(gpio, HIGH) < 0 || lasts(gpio, LOW) < 0 || lasts(gpio, HIGH) < 0) ok = false;
  for (uint8_t i = 0; ok && i < 40; i++) {
    const int32_t high = lasts(gpio, LOW) < 0 ? -1 : lasts(gpio, HIGH);
    if (high < 0) {
      ok = false;
    } else {
      data[i / 8] = (data[i / 8] << 1) | (high > ONE_US ? 1 : 0);
    }
  }
  portEXIT_CRITICAL(&timing);
  return ok && static_cast<uint8_t>(data[0] + data[1] + data[2] + data[3]) == data[4];
}

void readOne(Sensor& s) {
  uint8_t data[5] = {0, 0, 0, 0, 0};
  bool ok = readRaw(s.pin, data);
  float rh = 0;
  float t = 0;
  if (ok) {
    rh = ((data[0] << 8) | data[1]) / 10.0f;
    t = (((data[2] & 0x7F) << 8) | data[3]) / 10.0f;
    if (data[2] & 0x80) t = -t;
    ok = rh <= 100.0f && t >= -40.0f && t <= 80.0f;
  }

  bool wasOk;
  bool nowOk;
  portENTER_CRITICAL(&lock);
  wasOk = s.reading.ok;
  if (ok) {
    s.fails = 0;
    s.reading.ok = true;
    s.reading.tempC = t;
    s.reading.humidity = rh;
  } else {
    s.errors++;
    if (s.fails < MAX_FAILS && ++s.fails == MAX_FAILS) s.reading.ok = false;
  }
  nowOk = s.reading.ok;
  portEXIT_CRITICAL(&lock);

  if (nowOk && !wasOk) {
    klog("[dht] %s DHT22 online (GPIO %u): %.1f C, %.1f %%RH", s.name, s.pin, t, rh);
  } else if (!nowOk && wasOk) {
    klog("[dht] %s DHT22 lost (GPIO %u)", s.name, s.pin);
  }
}

}  // namespace

namespace dht {

void begin() {
  pinMode(box.pin, INPUT_PULLUP);
  lastMs = millis();  // the sensors need about a second after power-up
}

void loop() {
  const uint32_t now = millis();
  if (now - lastMs < READ_MS) return;
  lastMs = now;
  readOne(box);
}

sensors::Reading get() {
  portENTER_CRITICAL(&lock);
  const sensors::Reading r = box.reading;
  portEXIT_CRITICAL(&lock);
  return r;
}

uint32_t errors() {
  portENTER_CRITICAL(&lock);
  const uint32_t n = box.errors;
  portEXIT_CRITICAL(&lock);
  return n;
}

}  // namespace dht
