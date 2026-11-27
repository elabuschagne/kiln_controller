#include "battery.h"

#include <Preferences.h>
#include <Wire.h>

#include "config.h"
#include "klog.h"
#include "params.h"

namespace {

constexpr uint8_t ADDR_INA226 = 0x40;
constexpr uint8_t REG_CONFIG = 0x00;
constexpr uint8_t REG_SHUNT_VOLTAGE = 0x01;
constexpr uint8_t REG_BUS_VOLTAGE = 0x02;
constexpr uint8_t REG_MANUFACTURER = 0xFE;
constexpr uint16_t MANUFACTURER_TI = 0x5449;  // "TI"
// Continuous shunt and bus conversions, 1.1 ms each, averaged over 64: a new
// value about every 140 ms, with the ripple from the fans smoothed out.
constexpr uint16_t CONFIG = 0x4000 | (3 << 9) | (4 << 6) | (4 << 3) | 7;
constexpr float BUS_VOLTS_PER_BIT = 0.00125f;
constexpr float SHUNT_MV_PER_BIT = 0.0025f;
constexpr uint32_t READ_MS = 2000;
constexpr uint32_t SEARCH_MS = 10000;  // how often to look again while it is missing
constexpr uint8_t MAX_FAILS = 3;

TwoWire& bus = Wire1;
bool found = false;
uint8_t fails = 0;
uint32_t lastMs = 0;
battery::Reading reading;
float sumAmps = 0;  // since the last takeMeanAmps
uint16_t nAmps = 0;
// Step resistance: the previous reading, and the running average.
bool havePrev = false;
float prevVolts = 0, prevAmps = 0;
constexpr float STEP_MIN_A = 0.5f;   // smaller current changes are ignored
constexpr float OHMS_MAX = 2.0f;     // anything above is a mismatched pair of readings
// At or above this the charge controller is regulating the voltage, which then
// moves with the panel rather than with the battery's resistance.
constexpr float CHARGING_V = 13.0f;
constexpr float OHMS_WEIGHT = 0.3f;  // weight of each new step in the average
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

// State of charge (see battery.h).
// At rest: under REST_A drawn and under REST_CHARGE_A going in. A weak
// morning charge (+0.09 A) lifts the voltage well above the resting value, so
// it does not count as rest.
constexpr float REST_A = 0.10f;
constexpr float REST_CHARGE_A = 0.02f;
constexpr uint32_t REST_MS = 3UL * 3600 * 1000;       // at rest this long before the voltage counts
constexpr uint32_t REST_STEP_MS = 1UL * 3600 * 1000;  // then a pull each hour
constexpr float REST_WEIGHT = 0.3f;
// Short rest: condensation bursts every 35 minutes can keep the battery from
// ever resting 3 hours. A rest of at least SHORT_REST_MS that ends before the
// first full pull still gives a small pull from the voltage just before the
// load came back. The voltage has not quite recovered by then, so the pull is
// small and errs low.
constexpr uint32_t SHORT_REST_MS = 20UL * 60 * 1000;
constexpr float SHORT_REST_WEIGHT = 0.1f;
constexpr float FULL_V = 13.6f;
// Tail current that counts as full, as a share of the capacity per hour. An
// aged AGM battery on float can keep taking 3 % of its capacity.
constexpr float FULL_C = 0.04f;
constexpr uint32_t FULL_MS = 30UL * 60 * 1000;
// The full check uses a smoothed current: a PWM charge controller's pulses put
// single readings well above the tail current and would restart the 30 minutes.
constexpr float FULL_SMOOTH_S = 120;
constexpr uint32_t SAVE_MS = 30UL * 60 * 1000;
constexpr float CAPACITY_MIN_SPAN = 15;           // % between rest points before a capacity is worked out
Preferences prefs;
float soc = NAN;
uint32_t socMs = 0;           // time of the last count
bool atRest = false;
uint32_t restSince = 0, restPulled = 0;
float restVolts = 0;  // the last reading while at rest
float smoothAmps = NAN;
bool inFull = false, fullSet = false;
uint32_t fullSince = 0;
uint32_t savedMs = 0;
float savedSoc = NAN;
// Stale charge after a power loss: the clock time of the last save, and the
// first reading after start-up. Once the clock is set, a gap of more than
// STALE_S since the save (the battery out or flat) replaces the saved charge.
constexpr uint32_t STALE_S = 3600;
uint32_t savedEpoch = 0;
bool staleCheck = false;
bool haveBoot = false, bootRest = false;
float bootVolts = 0;
bool socDropped = false;  // no estimate on purpose: wait for a fixed point, no guess

uint32_t clockNow() {
  const time_t t = time(nullptr);
  return t > 1700000000 ? static_cast<uint32_t>(t) : 0;
}
// Capacity check: the counted charge since the last rest point, in Ah.
bool haveAnchor = false;
float anchorSoc = 0, countedAh = 0;

// Resting voltage of a 12 V AGM battery against its charge.
float restingSoc(float volts) {
  static const float V[] = {11.80f, 11.95f, 12.05f, 12.15f, 12.25f, 12.35f, 12.45f, 12.55f, 12.65f, 12.75f, 12.85f};
  if (volts <= V[0]) return 0;
  for (int i = 1; i < 11; i++) {
    if (volts < V[i]) return (i - 1) * 10 + 10 * (volts - V[i - 1]) / (V[i] - V[i - 1]);
  }
  return 100;
}

void setSoc(float value) {  // NAN: no estimate
  if (!isnan(value)) {
    value = constrain(value, 0.0f, 100.0f);
    socDropped = false;
  }
  soc = value;
  portENTER_CRITICAL(&lock);
  reading.soc = value;
  portEXIT_CRITICAL(&lock);
}

void restPoint(float volts, uint32_t now) {
  const float target = restingSoc(volts);
  const float before = soc;
  setSoc(isnan(soc) ? target : soc + REST_WEIGHT * (target - soc));
  klog("[battery] at rest %.1f h, %.2f V: resting charge %.0f %%, count %.0f %% -> %.0f %%",
       (now - restSince) / 3600000.0f, volts, target, before, soc);
  if (haveAnchor && fabsf(target - anchorSoc) >= CAPACITY_MIN_SPAN) {
    klog("[battery] capacity check: %.2f Ah counted while the resting charge went %.0f -> %.0f %%: about %.1f Ah",
         countedAh, anchorSoc, target, fabsf(countedAh) / (fabsf(target - anchorSoc) / 100));
  }
  if (!haveAnchor || fabsf(target - anchorSoc) >= CAPACITY_MIN_SPAN) {
    haveAnchor = true;
    anchorSoc = target;
    countedAh = 0;
  }
}

// A short rest ended (see SHORT_REST_MS): a small pull, no capacity check.
void shortRestPoint(float volts, uint32_t now) {
  const float target = restingSoc(volts);
  const float before = soc;
  setSoc(soc + SHORT_REST_WEIGHT * (target - soc));
  klog("[battery] short rest %.0f min, %.2f V: resting charge %.0f %%, count %.0f %% -> %.0f %%",
       (now - restSince) / 60000.0f, volts, target, before, soc);
}

// After a restart, once the clock is set: if the board was off for more than
// STALE_S, the battery may have been swapped, charged elsewhere or run flat,
// so the saved charge is replaced by the resting voltage from the first
// reading (if the battery was at rest then), or else dropped until the next
// fixed point. Meanwhile the low-battery cutoff falls back to bat_cut_v.
void checkStale() {
  if (!staleCheck || !haveBoot) return;
  const uint32_t t = clockNow();
  if (!t) return;
  staleCheck = false;
  const uint32_t bootEpoch = t - millis() / 1000;
  if (bootEpoch <= savedEpoch || bootEpoch - savedEpoch <= STALE_S) return;
  const float offH = (bootEpoch - savedEpoch) / 3600.0f;
  const float before = soc;
  haveAnchor = false;
  countedAh = 0;
  savedSoc = NAN;
  if (bootRest) {
    setSoc(restingSoc(bootVolts));
    klog("[battery] off for at least %.1f h: saved charge %.0f %% replaced by %.0f %% from the voltage at start-up (%.2f V)",
         offH, before, soc, bootVolts);
  } else {
    setSoc(NAN);
    socDropped = true;
    klog("[battery] off for at least %.1f h: saved charge %.0f %% dropped; the battery was not at rest at start-up, so "
         "no estimate until it is full or has rested (the low-battery cutoff uses bat_cut_v meanwhile)",
         offH, before);
  }
}

// Called with each good reading.
void stepSoc(float volts, float amps) {
  const uint32_t now = millis();
  const float capacity = params::get(params::BatAh);
  checkStale();
  if (socMs != 0 && !isnan(soc)) {
    // A gap in the readings (the INA226 lost for a while) is not filled in
    // with the current after it.
    const float hours = min<uint32_t>(now - socMs, 10000) / 3600000.0f;
    const float ah = amps * hours * (amps > 0 ? params::get(params::BatEff) : 1.0f);
    countedAh += ah;
    setSoc(soc + 100 * ah / capacity);
  }
  socMs = now;

  // Rest.
  if (amps > -REST_A && amps < REST_CHARGE_A) {
    if (!atRest) {
      atRest = true;
      restSince = restPulled = now;
    }
    restVolts = volts;
    if (now - restSince >= REST_MS && (now - restPulled >= REST_STEP_MS || restPulled == restSince)) {
      restPulled = now;
      restPoint(volts, now);
    }
  } else {
    // A rest long enough to mean something, but cut short before the first
    // full pull: use the voltage from just before this reading.
    if (atRest && restPulled == restSince && now - restSince >= SHORT_REST_MS && !isnan(soc)) {
      shortRestPoint(restVolts, now);
    }
    atRest = false;
  }
  portENTER_CRITICAL(&lock);
  reading.restHours = atRest ? (now - restSince) / 3600000.0f : 0;
  portEXIT_CRITICAL(&lock);

  // Full, on the smoothed current (readings come every READ_MS).
  const float alpha = (READ_MS / 1000.0f) / FULL_SMOOTH_S;
  smoothAmps = isnan(smoothAmps) ? amps : smoothAmps + alpha * (amps - smoothAmps);
  if (volts >= FULL_V && smoothAmps > -0.05f && smoothAmps < FULL_C * capacity) {
    if (!inFull) {
      inFull = true;
      fullSince = now;
    }
    if (!fullSet && now - fullSince >= FULL_MS) {
      fullSet = true;
      klog("[battery] full (%.2f V, %+.2f A for 30 min): count %.0f %% -> 100 %%", volts, smoothAmps, soc);
      setSoc(100);
      // A fixed point for the capacity check too.
      haveAnchor = true;
      anchorSoc = 100;
      countedAh = 0;
    }
  } else {
    inFull = false;
    if (volts < FULL_V - 0.3f) fullSet = false;  // charging again before it can count as full once more
  }

  // The clock time goes with it every SAVE_MS, even when the charge has not
  // moved, so the gap after a power loss can be told (checkStale).
  if (!isnan(soc) && now - savedMs >= SAVE_MS) {
    if (isnan(savedSoc) || fabsf(soc - savedSoc) >= 0.5f) {
      prefs.putFloat("soc", soc);
      savedSoc = soc;
    }
    const uint32_t t = clockNow();
    if (t) prefs.putUInt("socT", t);
    savedMs = now;
  }
}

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

// Between two readings 2 s apart, a current step of at least STEP_MIN_A with
// the voltage moving the other way gives the resistance from the battery to
// the bus: R = -dV / dI (charging current is +, so more load is a negative
// step and pulls the voltage down). Each step is logged and averaged. Steps
// while the panel is charging (either reading at or above CHARGING_V) are
// skipped: the charge controller moves the voltage then, not the battery.
void stepResistance(float volts) {
  portENTER_CRITICAL(&lock);
  const float amps = reading.amps;
  portEXIT_CRITICAL(&lock);
  if (havePrev) {
    const float dI = amps - prevAmps, dV = volts - prevVolts;
    if (fabsf(dI) >= STEP_MIN_A && volts < CHARGING_V && prevVolts < CHARGING_V) {
      const float ohms = dV / dI;
      if (ohms > 0 && ohms < OHMS_MAX) {
        portENTER_CRITICAL(&lock);
        reading.ohms = reading.ohms > 0 ? reading.ohms + OHMS_WEIGHT * (ohms - reading.ohms) : ohms;
        const float avg = reading.ohms;
        portEXIT_CRITICAL(&lock);
        klog("[battery] step %+.2f A, %+.3f V: %.0f mOhm (average %.0f mOhm)", dI, dV, ohms * 1000, avg * 1000);
      }
    }
  }
  prevVolts = volts;
  prevAmps = amps;
  havePrev = true;
}

void store(bool ok, float volts, float shuntMv) {
  bool wasOk;
  bool nowOk;
  portENTER_CRITICAL(&lock);
  wasOk = reading.ok;
  if (ok) {
    fails = 0;
    reading.ok = true;
    reading.volts = volts;
    reading.shuntMv = shuntMv;
    const float sign = params::get(params::ShuntFlip) >= 0.5f ? 1.0f : -1.0f;
    reading.amps = sign * shuntMv / params::get(params::ShuntMohm);
    sumAmps += reading.amps;
    nAmps++;
  } else if (fails < MAX_FAILS && ++fails == MAX_FAILS) {
    reading.ok = false;
  }
  nowOk = reading.ok;
  portEXIT_CRITICAL(&lock);

  if (ok) {
    stepResistance(volts);
    portENTER_CRITICAL(&lock);
    const float amps = reading.amps;
    portEXIT_CRITICAL(&lock);
    if (!haveBoot) {
      haveBoot = true;
      bootVolts = volts;
      bootRest = amps > -REST_A && amps < REST_CHARGE_A;
    }
    if (isnan(soc) && !socDropped) {
      // First reading with nothing saved: from the voltage if the battery is
      // close to rest, else a middle guess until the first fixed point.
      setSoc(fabsf(amps) < REST_A ? restingSoc(volts) : 50);
      klog("[battery] no saved charge: starting at %.0f %% (%s)", soc,
           fabsf(amps) < REST_A ? "from the voltage" : "a guess, the battery is not at rest");
    }
    stepSoc(volts, amps);
  }
  if (!ok) havePrev = false;

  if (nowOk && !wasOk) {
    klog("[battery] INA226 online: %.2f V, shunt %.3f mV", volts, shuntMv);
  } else if (!nowOk && wasOk) {
    klog("[battery] INA226 lost");
    found = false;
  }
}

}  // namespace

namespace battery {

void begin() {
  prefs.begin("kilnbat", false);
  if (prefs.isKey("soc")) {
    setSoc(prefs.getFloat("soc", 50));
    savedSoc = soc;
    savedMs = millis();
    savedEpoch = prefs.getUInt("socT", 0);
    staleCheck = savedEpoch != 0;
    klog("[battery] state of charge %.0f %% (saved)", soc);
  }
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
  uint16_t raw = 0, rawShunt = 0;
  const bool ok = readRegister(REG_BUS_VOLTAGE, raw) && readRegister(REG_SHUNT_VOLTAGE, rawShunt);
  store(ok, raw * BUS_VOLTS_PER_BIT, static_cast<int16_t>(rawShunt) * SHUNT_MV_PER_BIT);
}

bool takeMeanAmps(float& amps) {
  portENTER_CRITICAL(&lock);
  const bool ok = nAmps > 0;
  amps = ok ? sumAmps / nAmps : 0;
  sumAmps = 0;
  nAmps = 0;
  portEXIT_CRITICAL(&lock);
  return ok;
}

Reading get() {
  portENTER_CRITICAL(&lock);
  const Reading r = reading;
  portEXIT_CRITICAL(&lock);
  return r;
}

}  // namespace battery
