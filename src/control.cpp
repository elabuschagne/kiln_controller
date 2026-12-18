#include "control.h"

#include <esp_system.h>

#include "battery.h"
#include "fans.h"
#include "klog.h"
#include "params.h"
#include "sensors.h"

namespace {

constexpr uint8_t OUTSIDE = 0;
constexpr uint8_t KILN = 1;
constexpr uint8_t HOTBOX = 2;

constexpr uint32_t EVAL_INTERVAL_MS = 5000;
constexpr uint32_t STAGGER_MS = 1000;       // second bank starts this long after the first
constexpr float HOT_MAX_HYSTERESIS = 5.0f;  // C below hot_max before the over-temperature run ends
// The battery has to stay low this long before the cutoff, so the dip when the
// fans start does not trip it.
constexpr uint32_t BAT_LOW_HOLD_MS = 60000;
constexpr float BAT_MIN_RESUME_GAP = 0.1f;  // V above bat_cut_v, if bat_resume_v is set lower
// At or above this the panel is covering the load and charging the battery.
constexpr float CHARGING_V = 13.0f;
// The most resistance bat_comp allows for, so a bad measurement cannot hide a
// flat battery.
constexpr float OHMS_COMP_MAX = 0.3f;

const char* const BANK_NAMES[] = {"left bank", "right bank", "mixing fans"};

control::Status st;
volatile control::Mode modes[3] = {control::Mode::Auto, control::Mode::Auto, control::Mode::Auto};
uint32_t lastEvalMs = 0;
uint32_t changedMs = 0;
bool everChanged = false;
bool overTemp = false;
bool wasAutomatic = false;
uint32_t leftOnMs = 0;
bool batLow = false;
bool batBelow = false;
uint32_t batBelowSinceMs = 0;
const char* batteryBlock = nullptr;  // why fans on auto may not run, or nullptr
bool batCritical = false;  // bat_hard_v tripped: every output off, forcing on refused
bool hardBelow = false;
uint32_t hardBelowSinceMs = 0;
bool dewEverRan = false;
uint32_t dewStartMs = 0;
uint32_t dewEndMs = 0;
// What a burst costs at night, measured on the last one that ran long enough
// (board included), so a burst only starts once a whole one is due.
constexpr float BURST_A_DEFAULT = 0.75f;
float burstA = BURST_A_DEFAULT;
float burstStartUsed = 0;
uint32_t flushStartMs = 0;
bool dryLogged = false;  // "keep running on strong heat" logged this run
bool mixBelow = false;   // battery under mix_off_v while the mixing fans run
uint32_t mixBelowSinceMs = 0;
bool mixRested = true;   // false while resting after a battery stop
uint32_t mixStopMs = 0;
// One automatic speed loop (spd_auto): the vent banks, or the mixing fans.
struct SpeedLoop {
  const char* name;
  float speed;   // %
  float err;     // V, battery minus the target at the last step
  bool running;  // the outputs it drives are on
  int logged;    // the speed last logged
};
SpeedLoop ventLoop = {"vent", 100, 0, false, -1};
SpeedLoop mixLoop = {"mixing", 100, 0, false, -1};
bool wasSpeedAuto = false;
float vSmooth = NAN;  // battery voltage smoothed over spd_tau, NAN without a reading
constexpr float DEW_CLEAR_EXTRA = 1.0f;  // C above dew_margin before the risk clears
// Nightly budget (night_frac).
constexpr float DAY_CHARGE_A = 0.1f;                           // in at least this counts as charging
constexpr uint32_t DAY_START_MS = 10UL * 60 * 1000;            // charging this long starts the day
constexpr uint32_t DUSK_MS = 30UL * 60 * 1000;                 // not charging this long is dusk
constexpr uint32_t NEW_DAY_AFTER_MS = 3UL * 3600 * 1000;       // a shorter "night" was only cloud
bool dayEver = false;      // a day has started since the restart
bool duskEver = false;     // and ended, so there is a budget
bool chargeNow = false;
uint32_t chargeSinceMs = 0;
uint32_t duskMs = 0;
float duskDayAh = 0;       // the day's net charge at dusk
bool heldLogged = false;   // "burst held" logged for this wait
bool dayHeldLogged = false;  // "burst held, panel too weak" logged for this wait
bool nightOffLogged = false;  // "no bursts at night" logged for this night
float pendingAh = 0;       // charge in while charging, before the day is confirmed
float duskSoc = NAN;       // estimated charge at dusk, %

// The day's count and tonight's budget survive a software restart (a flash, a
// reboot, a crash) in memory the restart leaves alone, but not a power loss,
// when the battery may have changed. Times are kept as how long ago.
constexpr uint32_t KEEP_MAGIC = 0x4B4E4231;  // "KNB1"
struct DayKeep {
  uint32_t magic;
  bool daytime, dayEver, duskEver, chargeNow;
  float dayAh, duskDayAh, nightUsed, pendingAh, duskSoc;
  uint32_t sinceDuskMs, sinceChargeMs;
  uint32_t check;
};
RTC_NOINIT_ATTR DayKeep keep;

uint32_t keepCheck(const DayKeep& k) {
  const uint8_t* p = reinterpret_cast<const uint8_t*>(&k);
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < offsetof(DayKeep, check); i++) h = (h ^ p[i]) * 16777619u;
  return h;
}

void saveDay(uint32_t now) {
  keep.magic = KEEP_MAGIC;
  keep.daytime = st.daytime;
  keep.dayEver = dayEver;
  keep.duskEver = duskEver;
  keep.chargeNow = chargeNow;
  keep.dayAh = st.dayAh;
  keep.duskDayAh = duskDayAh;
  keep.nightUsed = st.nightUsed;
  keep.pendingAh = pendingAh;
  keep.duskSoc = duskSoc;
  keep.sinceDuskMs = now - duskMs;
  keep.sinceChargeMs = now - chargeSinceMs;
  keep.check = keepCheck(keep);
}

void restoreDay() {
  const esp_reset_reason_t r = esp_reset_reason();
  const bool kept = r == ESP_RST_SW || r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT ||
                    r == ESP_RST_WDT;
  if (!kept || keep.magic != KEEP_MAGIC || keep.check != keepCheck(keep)) {
    keep.magic = 0;
    return;
  }
  const uint32_t now = millis();
  st.daytime = keep.daytime;
  dayEver = keep.dayEver;
  duskEver = keep.duskEver;
  chargeNow = keep.chargeNow;
  st.dayAh = keep.dayAh;
  duskDayAh = keep.duskDayAh;
  st.nightUsed = keep.nightUsed;
  pendingAh = keep.pendingAh;
  duskSoc = keep.duskSoc;
  duskMs = now - keep.sinceDuskMs;
  chargeSinceMs = now - keep.sinceChargeMs;
  klog("[ctl] day count kept over the restart: %s, %+.2f Ah today%s", st.daytime ? "daytime" : "night", st.dayAh,
       duskEver && !st.daytime ? (String(", ") + String(st.nightUsed, 2) + " Ah used since dusk").c_str() : "");
}

sensors::Reading reading(uint8_t index) {
  return index < sensors::count() ? sensors::get(index) : sensors::Reading();
}

void decide(bool want, const char* why) {
  if (!want) st.flushing = false;
  if (want == st.want) {
    st.why = why;
    return;
  }
  st.want = want;
  st.why = why;
  changedMs = millis();
  everChanged = true;
  klog("[ctl] fans %s%s: %s (water gap %.1f g/m3 over %s air, %s %.1f C)",
       st.automatic ? "" : "would ", want ? "start" : "stop", why, st.waterGap,
       st.gapFromHotbox ? "hotbox" : "outside",
       st.hotbox ? "hotbox over kiln" : "kiln over outside", st.heatDt);
}

// Smooths the battery voltage for the speed loops and the mixing fans: while
// the panel charges, the charge controller drops in and out of regulation and
// the voltage jumps by a volt or more with each change in load.
void smoothVolts() {
  const battery::Reading b = battery::get();
  if (!b.ok) {
    vSmooth = NAN;
    return;
  }
  const float tau = params::get(params::SpdTau), dt = EVAL_INTERVAL_MS / 1000.0f;
  if (isnan(vSmooth) || tau <= 0) vSmooth = b.volts;
  else vSmooth += (b.volts - vSmooth) * dt / (tau + dt);
}

// The voltage the battery would show at rest (bat_comp): while it supplies the
// fans, the reading plus the drop across the measured resistance.
float restingVolts(const battery::Reading& b) {
  if (params::get(params::BatComp) < 0.5f || b.amps >= 0 || b.ohms <= 0) return b.volts;
  return b.volts - b.amps * min(b.ohms, OHMS_COMP_MAX);
}

// Low-battery cutoff for lead-acid: stop once the estimated state of charge
// has been at or below bat_cut_soc for a minute (a cold battery sags under
// load far more than its charge says), or without an estimate, or with
// bat_cut_soc 0, at bat_cut_v judged as if at rest (bat_comp). Then stay
// stopped until the battery is above bat_resume_v, which normally only happens
// while the panel is charging it. No reading counts as low. bat_hard_v (below)
// stays a voltage limit regardless.
void evaluateBattery() {
  const float cut = params::get(params::BatCutV);
  const float resume = max(params::get(params::BatResumeV), cut + BAT_MIN_RESUME_GAP);
  const battery::Reading b = battery::get();
  const float v = restingVolts(b);
  const float cutSoc = params::get(params::BatCutSoc);
  const bool bySoc = cutSoc > 0 && b.ok && !isnan(b.soc);

  if (cut <= 0 && !bySoc) {
    batLow = false;
    batBelow = false;
    batteryBlock = nullptr;
    return;
  }
  if (!b.ok) {
    batBelow = false;
    batteryBlock = "no battery reading";
    return;
  }
  if (bySoc ? b.soc <= cutSoc : v <= cut) {
    if (!batBelow) {
      batBelow = true;
      batBelowSinceMs = millis();
    } else if (!batLow && millis() - batBelowSinceMs >= BAT_LOW_HOLD_MS) {
      batLow = true;
      if (bySoc) {
        klog("[ctl] battery low (charge %.0f %%, %.2f V at %.2f A): fans on auto stay off until it is above %.2f V",
             b.soc, b.volts, b.amps, resume);
      } else {
        klog("[ctl] battery low (%.2f V, %.2f V at rest allowing for %.2f A): fans on auto stay off until it is above %.2f V",
             b.volts, v, b.amps, resume);
      }
    }
  } else {
    batBelow = false;
    if (batLow && b.volts > resume) {
      batLow = false;
      klog("[ctl] battery recovered (%.2f V): fans on auto may run again", b.volts);
    }
  }
  batteryBlock = batLow ? "battery low" : nullptr;
}

// Absolute limit, above even forced outputs: a bank forced on and forgotten
// (or whose Off command got lost on the WiFi) must not flatten the battery.
// At bat_hard_v for a minute every output goes back to auto, and forcing one on
// is refused until the battery is above bat_resume_v. Without a reading there
// is nothing to judge, so forced outputs keep working (bench testing).
void evaluateCritical() {
  const float hard = params::get(params::BatHardV);
  const float resume = max(params::get(params::BatResumeV), hard + BAT_MIN_RESUME_GAP);
  const battery::Reading b = battery::get();
  if (!b.ok) {
    hardBelow = false;
    return;
  }
  if (b.volts <= hard) {
    if (!hardBelow) {
      hardBelow = true;
      hardBelowSinceMs = millis();
    } else if (!batCritical && millis() - hardBelowSinceMs >= BAT_LOW_HOLD_MS) {
      batCritical = true;
      klog("[ctl] battery critical (%.2f V): every fan off and back on auto; forcing on refused until it is above %.2f V",
           b.volts, resume);
      for (int i = 0; i < 3; i++) {
        if (modes[i] != control::Mode::Auto) {
          modes[i] = control::Mode::Auto;
          klog("[ctl] %s back on auto (battery critical)", BANK_NAMES[i]);
        }
      }
    }
  } else {
    hardBelow = false;
    if (batCritical && b.volts > resume) {
      batCritical = false;
      klog("[ctl] battery no longer critical (%.2f V): fans may be forced on again", b.volts);
    }
  }
}

void evaluate() {
  const sensors::Reading outside = reading(OUTSIDE);
  const sensors::Reading kiln = reading(KILN);
  const sensors::Reading hot = reading(HOTBOX);

  // The air the fans bring in has the outside air's water content; heating it
  // in the hotbox adds none. So the hotbox sensor stands in for a missing
  // outside sensor on the water gap.
  const sensors::Reading& inlet = outside.ok ? outside : hot;
  st.valid = kiln.ok && inlet.ok;
  st.hotbox = hot.ok && kiln.ok;
  st.gapFromHotbox = !outside.ok;

  // Over-temperature protection needs only the hotbox sensor.
  if (hot.ok) {
    const float limit = params::get(params::HotMax);
    if (hot.tempC >= limit) overTemp = true;
    if (hot.tempC < limit - HOT_MAX_HYSTERESIS) overTemp = false;
  } else {
    overTemp = false;
  }

  if (st.valid) {
    st.waterGap = control::waterContent(kiln.tempC, kiln.humidity) -
                  control::waterContent(inlet.tempC, inlet.humidity);
    st.heatDt = st.hotbox ? hot.tempC - kiln.tempC : kiln.tempC - outside.tempC;
    st.inletDew = control::dewPoint(inlet.tempC, inlet.humidity);
  }
  if (!st.want) {
    st.heatDrying = false;
    st.mildDry = false;
    dryLogged = false;
  }

  // A flat battery stops everything, the hotbox limit included: with no
  // power the controller could not run the fans for long anyway.
  st.batteryLow = batteryBlock != nullptr;
  st.batteryCritical = batCritical;
  if (batteryBlock) {
    decide(false, batteryBlock);
    return;
  }
  if (overTemp) {
    decide(true, "hotbox over its limit");
    return;
  }
  if (!st.valid) {
    decide(false, kiln.ok ? "no outside or hotbox reading" : "no kiln reading");
    return;
  }

  const float heatOn = st.hotbox ? params::get(params::HotOnDt) : params::get(params::FanMinDt);
  // While the panel covers the fans, any heat is worth moving; on the battery
  // only a worthwhile lead is.
  const battery::Reading bat = battery::get();
  // Judged on the smoothed voltage: under the charge controller a single
  // reading can dip below CHARGING_V while the panel still covers the fans,
  // which stopped runs on the battery rules (17 Dec 2026).
  const bool charging = bat.ok && (isnan(vSmooth) ? bat.volts : vSmooth) >= CHARGING_V;
  const float heatOffSolar = params::get(params::HotOffDt);
  const float heatOff = !st.hotbox ? heatOn / 2
                        : charging ? heatOffSolar
                                   : max(heatOffSolar, params::get(params::HotOffBatDt));
  const uint32_t heldS = (millis() - changedMs) / 1000;
  // Strong heat (see control.h): how far the kiln is above the incoming air's
  // dew point.
  const float dryDt = params::get(params::HeatDryDt);
  const bool dryEnabled = st.hotbox && dryDt > 0;
  const float drySpare = kiln.tempC - st.inletDew;
  // Mild dry air (see control.h): outside air about as warm as the kiln.
  const float closeDt = params::get(params::OutCloseDt);
  const bool mildAir = closeDt >= 0 && outside.ok && charging;
  const float outLag = kiln.tempC - outside.tempC;  // how much colder the outside air is

  if (st.want) {
    const bool gapOk = st.waterGap >= params::get(params::FanOffGap);
    const bool heatOk = st.heatDt >= heatOff;
    const bool dryKeep = dryEnabled && heatOk && drySpare >= params::get(params::HeatDrySpare);
    if (st.flushing) {
      if (millis() - flushStartMs < params::get(params::FlushRun) * 1000) {
        st.why = "test flush: refreshing the hotbox air before judging the water gap";
        return;
      }
      st.flushing = false;
      klog("[ctl] test flush done: water gap %.1f g/m3 over the hotbox air", st.waterGap);
      if (!gapOk) {
        decide(false, "test flush done: the incoming air is no drier than the kiln air");
        return;
      }
    }
    const bool mildKeep = gapOk && mildAir && outLag <= closeDt + 1.0f;
    if (gapOk && heatOk) {
      st.heatDrying = false;
      st.mildDry = false;
      st.why = "kiln air is wetter than the incoming air and there is heat";
    } else if (mildKeep) {
      st.heatDrying = false;
      st.mildDry = true;
      st.why = "mild dry air: the outside air is drier than the kiln air and about as warm, and the panel is charging";
    } else if (dryKeep) {
      st.mildDry = false;
      // Once per run: near fan_off_gap the reason can flip back and forth.
      if (!dryLogged) klog("[ctl] fans keep running on strong heat (kiln %.1f C above the incoming dew point)", drySpare);
      dryLogged = true;
      st.heatDrying = true;
      st.why = "strong heat: the hot incoming air dries the wood even though it holds more water";
    } else if (heldS < params::get(params::FanMinRun)) {
      st.why = "finishing the minimum run time";
    } else {
      decide(false, !heatOk ? (st.hotbox && st.heatDt >= heatOffSolar ? "on battery, and too little heat to spend it on"
                                                                     : "not enough heat")
                    : st.heatDrying ? "strong heat over: the kiln air is not clear of the incoming air's dew point"
                                    : "kiln air is no wetter than the incoming air");
    }
  } else {
    const bool gapOk = st.waterGap >= params::get(params::FanOnGap);
    const bool heatOk = st.heatDt >= heatOn;
    // No dew point check here: the kiln only warms once the air moves.
    const bool dryOk = dryEnabled && st.heatDt >= dryDt;
    // Still air in the hotbox can hold water that is not in the outside air,
    // such as condensate evaporating off the roof once the sun is on it. With
    // no outside sensor, a short flush brings in fresh air so the hotbox
    // reading shows what the fans would really bring in.
    const bool stale = !everChanged || heldS >= params::get(params::FlushRest);
    const bool mildOk = gapOk && mildAir && outLag <= closeDt;
    st.mildDry = false;
    if (!(gapOk && heatOk) && !dryOk && !mildOk) {
      if (!gapOk && heatOk && st.gapFromHotbox && params::get(params::FlushRun) > 0 && stale) {
        st.flushing = true;
        flushStartMs = millis();
        decide(true, "test flush: the hotbox air has sat still, so its water reading may not match the outside air");
      } else if (!gapOk) {
        st.why = "kiln air is not wet enough compared with the incoming air";
      } else {
        st.why = "not enough heat";
      }
    } else if (everChanged && heldS < params::get(params::FanMinRest)) {
      st.why = "finishing the minimum rest time";
    } else if (gapOk && heatOk) {
      decide(true, "kiln air is wetter than the incoming air and there is heat");
    } else if (mildOk) {
      st.mildDry = true;
      decide(true, "mild dry air: the outside air is drier than the kiln air and about as warm, and the panel is charging");
    } else {
      st.heatDrying = true;
      decide(true, "strong heat: the hot incoming air dries the wood even though it holds more water");
    }
  }
}

// Tonight's budget: the larger of night_frac of the day's charge and the
// charge above night_soc at dusk. Worked out each time, so a change to the
// settings applies at once.
void updateBudget(uint32_t now) {
  const float frac = params::get(params::NightFrac);
  st.budgetFromDay = st.budgetFromSoc = 0;
  if (st.daytime || !duskEver || frac <= 0) {
    st.nightBudget = NAN;
    st.nightAllowed = 0;
    return;
  }
  st.budgetFromDay = frac * max(0.0f, duskDayAh);
  if (!isnan(duskSoc)) {
    st.budgetFromSoc = max(0.0f, duskSoc - params::get(params::NightSoc)) / 100 * params::get(params::BatAh);
  }
  st.nightBudget = max(st.budgetFromDay, st.budgetFromSoc);
  const float share = (now - duskMs) / 3600000.0f / params::get(params::NightH);
  st.nightAllowed = st.nightBudget * min(1.0f, share);
}

// Day, dusk and the night's budget for the condensation bursts; see the notes
// in control.h. Runs before evaluateDew().
void evaluateBudget() {
  const battery::Reading b = battery::get();
  const uint32_t now = millis();
  if (b.ok) {
    const float hours = EVAL_INTERVAL_MS / 3600000.0f;
    const bool charging = b.amps >= DAY_CHARGE_A || b.volts >= CHARGING_V;
    if (charging != chargeNow) {
      chargeNow = charging;
      chargeSinceMs = now;
      pendingAh = 0;
    }
    // Charge while the day is not yet confirmed is kept aside and counted once
    // it is, so the first DAY_START_MS are not lost.
    if (!st.daytime && charging) pendingAh += b.amps * hours;
    if (dayEver) st.dayAh += b.amps * hours;
    if (!st.daytime && duskEver) st.nightUsed += max(0.0f, -b.amps) * hours;

    if (!st.daytime && charging && now - chargeSinceMs >= DAY_START_MS) {
      const bool newDay = !dayEver || now - duskMs >= NEW_DAY_AFTER_MS;
      st.daytime = true;
      dayEver = true;
      if (newDay) st.dayAh = pendingAh;  // otherwise already in the running count
      pendingAh = 0;
      if (newDay) {
        klog("[ctl] day starts: the panel is charging (%.2f V, %+.2f A)", b.volts, b.amps);
      } else {
        klog("[ctl] day goes on: the panel is charging again after %.0f min (%.2f Ah so far today)",
             (now - duskMs) / 60000.0f, st.dayAh);
      }
    } else if (st.daytime && !charging && now - chargeSinceMs >= DUSK_MS) {
      st.daytime = false;
      duskEver = true;
      duskMs = now;
      duskDayAh = st.dayAh;
      duskSoc = b.soc;
      st.nightUsed = 0;
      heldLogged = false;
      updateBudget(now);
      klog("[ctl] dusk: the day put in %+.2f Ah net, the battery is at about %.0f %%; tonight may take %.2f Ah (the "
           "board itself included; %.2f Ah from the day's charge, %.2f Ah above night_soc), spread over %.0f h",
           duskDayAh, isnan(duskSoc) ? -1.0f : duskSoc, isnan(st.nightBudget) ? 0.0f : st.nightBudget, st.budgetFromDay,
           st.budgetFromSoc, params::get(params::NightH));
    }
  }

  updateBudget(now);
  st.burstNeedAh = burstA * params::get(params::DewRun) / 3600.0f;
  saveDay(now);
}

void endBurst(const char* why) {
  if (!st.dewBurst) return;
  st.dewBurst = false;
  dewEndMs = millis();
  dewEverRan = true;
  // Learn the burst's draw from the night's count, if it ran at night for at
  // least two minutes and did not straddle dusk.
  const float secs = (dewEndMs - dewStartMs) / 1000.0f;
  const float used = st.nightUsed - burstStartUsed;
  if (!st.daytime && !isnan(st.nightBudget) && secs >= 120 && used > 0) {
    const float a = used / (secs / 3600.0f);
    if (a >= 0.1f && a <= 5.0f) burstA = a;
  }
  klog("[ctl] condensation burst ends: %s", why);
}

// Condensation risk and vent bursts; see the dew relief notes in control.h.
void evaluateDew() {
  const sensors::Reading outside = reading(OUTSIDE);
  const sensors::Reading kiln = reading(KILN);
  const sensors::Reading hot = reading(HOTBOX);

  st.dewValid = kiln.ok;
  if (!kiln.ok) {
    st.dewRisk = false;
    endBurst("no kiln reading");
    return;
  }
  st.dewPoint = control::dewPoint(kiln.tempC, kiln.humidity);
  // No inside surface is colder than the kiln air by day, so the estimate
  // never goes above it.
  if (hot.ok) {
    st.surfaceC = min(hot.tempC, kiln.tempC);
    st.surfaceFrom = "hotbox";
  } else if (outside.ok) {
    st.surfaceC = min(outside.tempC, kiln.tempC);
    st.surfaceFrom = "outside";
  } else {
    st.surfaceC = kiln.tempC;
    st.surfaceFrom = "kiln";
  }

  const float margin = params::get(params::DewMargin);
  const float spare = st.surfaceC - st.dewPoint;
  if (!st.dewRisk && spare < margin) {
    st.dewRisk = true;
    klog("[ctl] condensation likely: coldest surface ~%.1f C (from %s), kiln dew point %.1f C", st.surfaceC,
         st.surfaceFrom, st.dewPoint);
  } else if (st.dewRisk && spare >= margin + DEW_CLEAR_EXTRA) {
    st.dewRisk = false;
    klog("[ctl] condensation no longer likely: coldest surface ~%.1f C, kiln dew point %.1f C", st.surfaceC,
         st.dewPoint);
  }

  const bool enabled = st.automatic && params::get(params::DewRelief) >= 0.5f;
  const uint32_t now = millis();
  if (st.dewBurst) {
    if (batteryBlock) {
      endBurst(batteryBlock);
    } else if (!enabled) {
      endBurst("dew relief or automatic control turned off");
    } else if (!st.dewRisk) {
      endBurst("condensation no longer likely");
    } else if (now - dewStartMs >= params::get(params::DewRun) * 1000) {
      endBurst("burst time up");
    } else if (!isnan(st.nightBudget) && st.nightUsed >= st.nightBudget) {
      endBurst("tonight's budget is used up");
    }
    return;
  }

  if (!st.dewRisk || !enabled || batteryBlock || st.want) return;
  // Venting only helps if the incoming air holds less water than the kiln air.
  if (!st.valid || st.waterGap < params::get(params::FanOffGap)) return;
  if (dewEverRan && now - dewEndMs < params::get(params::DewRest) * 1000) return;
  // Judge the battery with the fans off, so the load does not pull it down.
  const battery::Reading b = battery::get();
  if (fans::isOn(fans::Bank::Left) || fans::isOn(fans::Bank::Right)) return;
  if (!b.ok || b.volts < params::get(params::DewMinV)) return;
  // Night bursts (dew_night) are off by default: they barely helped.
  if (!st.daytime && params::get(params::DewNight) < 0.5f) {
    if (!nightOffLogged) {
      nightOffLogged = true;
      klog("[ctl] condensation burst not started: no bursts at night (dew_night 0)");
    }
    return;
  }
  nightOffLogged = false;
  // By day the budget does not apply, so a burst only starts while the panel
  // can carry it: at dawn, in the fading afternoon and in the half hour before
  // dusk is called, it waits for dusk and the night's budget instead.
  const float dayA = params::get(params::DewDayA);
  if (st.daytime && dayA > 0 && b.amps < dayA) {
    if (!dayHeldLogged) {
      dayHeldLogged = true;
      klog("[ctl] condensation burst held: daytime, the panel puts in only %+.2f A (dew_day_a %.2f A)", b.amps, dayA);
    }
    return;
  }
  dayHeldLogged = false;
  // Nightly budget: a burst only starts once a whole one fits in the share due
  // by now, so none runs straight after dusk on credit, and none starts only to
  // be cut short when the budget runs out.
  if (!isnan(st.nightBudget) && st.nightUsed + st.burstNeedAh > st.nightAllowed) {
    if (!heldLogged) {
      heldLogged = true;
      klog("[ctl] condensation burst held: %.2f Ah of tonight's %.2f Ah used, %.2f Ah due by now, a burst takes "
           "about %.2f Ah",
           st.nightUsed, st.nightBudget, st.nightAllowed, st.burstNeedAh);
    }
    return;
  }
  heldLogged = false;

  st.dewBurst = true;
  dewStartMs = now;
  burstStartUsed = st.nightUsed;
  klog("[ctl] condensation burst starts: coldest surface ~%.1f C (from %s) is %.1f C above the kiln dew point "
       "%.1f C (water gap %.1f g/m3, battery %.2f V)",
       st.surfaceC, st.surfaceFrom, spare, st.dewPoint, st.waterGap, b.volts);
}

void evaluateMix() {
  const uint32_t now = millis();
  const bool venting = fans::isOn(fans::Bank::Left) || fans::isOn(fans::Bank::Right);
  const battery::Reading bat = battery::get();
  if (!mixRested && now - mixStopMs >= params::get(params::MixRest) * 1000) mixRested = true;

  // Mixing fans alone (mix_alone_dt): with the vent fans off, hotbox heat
  // still rises into the top of the kiln and stays there; the mixing fans can
  // push it down into the stack. Judged on the hotbox lead over the kiln.
  const float aloneDt = params::get(params::MixAloneDt);
  const bool aloneHeat = aloneDt > 0 && st.valid && st.hotbox &&
                         st.heatDt >= (st.mixWant && st.mixAlone ? aloneDt / 2 : aloneDt);

  bool want = st.mixWant;
  const char* why = nullptr;
  if (batteryBlock) {
    want = false;
    why = batteryBlock;
  } else if (!venting && !aloneHeat) {
    want = false;
    why = aloneDt > 0 ? "vent fans are off and the hotbox has too little heat to mix down" : "vent fans are off";
  } else if (!bat.ok) {
    want = false;
    why = "no battery reading";
  } else if (!st.mixWant) {
    // Start only on a battery the panel is clearly charging. With the vent
    // fans running and automatic speed on, only once they are at full speed:
    // until then the panel has no power to spare for the mixing fans.
    const bool ventsFull = !venting || !st.speedAuto || st.ventSpeed >= 100;
    if (mixRested && vSmooth >= params::get(params::MixOnV) && ventsFull) {
      want = true;
      st.mixAlone = !venting;
      why = venting ? "vent fans are running and the panel is charging"
                    : "vent fans are off, but the hotbox is warming the top of the kiln and the panel is charging";
    }
  } else if (vSmooth < params::get(params::MixOffV)) {
    // Running: stop once the battery has stayed under mix_off_v for a minute,
    // so the dip as they start does not count.
    if (!mixBelow) {
      mixBelow = true;
      mixBelowSinceMs = now;
    } else if (now - mixBelowSinceMs >= BAT_LOW_HOLD_MS) {
      want = false;
      why = "the panel is not covering them";
      mixRested = false;
      mixStopMs = now;
    }
  } else {
    mixBelow = false;
    st.mixAlone = !venting;
  }
  if (!want) {
    mixBelow = false;
    st.mixAlone = false;
  }

  if (want != st.mixWant && st.mixAutomatic) {
    klog("[ctl] mixing fans %s: %s (battery %.2f V, hotbox %.1f C over kiln)", want ? "start" : "stop", why,
         bat.ok ? bat.volts : 0.0f, st.heatDt);
  }
  st.mixWant = want;
}

bool onAuto(fans::Bank bank) { return modes[static_cast<int>(bank)] == control::Mode::Auto; }

// One step of a speed loop. Velocity form: each step adds the change of the
// error times spd_kp plus the error times spd_ki, then clamps, so nothing
// winds up while the speed sits at a limit. While its outputs are off the
// loop waits at the floor, where the next run starts. It follows the smoothed
// voltage (spd_tau). kp and ki are the gains; maxRise and maxFall (%/s, 0 for
// no limit) cap how fast the speed may go up and down.
uint8_t stepSpeed(SpeedLoop& l, bool running, const battery::Reading& bat, float target, float floor,
                  float kp, float ki, float maxRise, float maxFall) {
  if (!running) {
    l.speed = floor;
    l.running = false;
    l.logged = -1;
  } else if (bat.ok && !isnan(vSmooth)) {
    const float err = vSmooth - target;
    if (!l.running) l.err = err;  // no proportional jump at the start
    l.running = true;
    float change = kp * (err - l.err) + ki * err * (EVAL_INTERVAL_MS / 1000.0f);
    if (maxRise > 0) change = min(change, maxRise * (EVAL_INTERVAL_MS / 1000.0f));
    if (maxFall > 0) change = max(change, -maxFall * (EVAL_INTERVAL_MS / 1000.0f));
    l.speed += change;
    l.err = err;
    l.speed = constrain(l.speed, floor, 100.0f);
  }
  const int s = lroundf(l.speed);
  // Log steps of 10 points, and reaching 100 %.
  if (running && s != l.logged && (l.logged < 0 || abs(s - l.logged) >= 10 || s == 100)) {
    klog("[ctl] %s speed %d %% (battery %.2f V, smoothed %.2f V)", l.name, s, bat.ok ? bat.volts : 0.0f,
         isnan(vSmooth) ? 0.0f : vSmooth);
    l.logged = s;
  }
  return static_cast<uint8_t>(s);
}

// Automatic speed, see control.h.
void evaluateSpeed() {
  st.speedAuto = params::get(params::SpdAuto) >= 0.5f;
  const battery::Reading bat = battery::get();
  // The floor slides from spd_min at the cutoff to spd_bat at CHARGING_V.
  const float lowV = params::get(params::BatCutV), floorLow = params::get(params::SpdMin);
  const float floorHigh = max(floorLow, params::get(params::SpdBat));
  float minSpeed = floorHigh;
  if (bat.ok && CHARGING_V > lowV) {
    minSpeed = floorLow + (floorHigh - floorLow) * constrain((bat.volts - lowV) / (CHARGING_V - lowV), 0.0f, 1.0f);
  }
  if (!st.speedAuto) {
    if (wasSpeedAuto) {
      for (fans::Bank b : {fans::Bank::Left, fans::Bank::Right, fans::Bank::Mix}) {
        if (onAuto(b)) fans::setSpeed(b, 100, true);
      }
      klog("[ctl] automatic fan speed off, fans on auto at 100 %%");
    }
    wasSpeedAuto = false;
    ventLoop.running = mixLoop.running = false;
    st.ventSpeed = st.mixSpeed = 100;
    return;
  }
  if (!wasSpeedAuto) klog("[ctl] automatic fan speed on");
  wasSpeedAuto = true;

  const bool venting = (onAuto(fans::Bank::Left) && fans::isOn(fans::Bank::Left)) ||
                       (onAuto(fans::Bank::Right) && fans::isOn(fans::Bank::Right));
  st.ventSpeed = stepSpeed(ventLoop, venting, bat, params::get(params::SpdV), minSpeed,
                            params::get(params::SpdKp), params::get(params::SpdKi), params::get(params::SpdRamp),
                            params::get(params::SpdRamp));
  for (fans::Bank b : {fans::Bank::Left, fans::Bank::Right}) {
    if (onAuto(b)) fans::setSpeed(b, st.ventSpeed, true);
  }
  const bool mixing = onAuto(fans::Bank::Mix) && fans::isOn(fans::Bank::Mix);
  st.mixSpeed = stepSpeed(mixLoop, mixing, bat, params::get(params::MixSpdV), params::get(params::MixSpdMin),
                           params::get(params::MixKp), params::get(params::MixKi), params::get(params::MixRamp), 0);
  if (onAuto(fans::Bank::Mix)) fans::setSpeed(fans::Bank::Mix, st.mixSpeed, true);
}

// What an output should be doing: off while the battery is critical, else its
// forced state, or on auto the decision (only while automatic control is on).
bool target(fans::Bank bank) {
  if (batCritical) return false;
  const control::Mode m = modes[static_cast<int>(bank)];
  if (m != control::Mode::Auto) return m == control::Mode::On;
  if (bank == fans::Bank::Mix) return st.mixAutomatic && st.mixWant;
  return st.automatic && (st.want || st.dewBurst);
}

// Makes the outputs follow their targets. When both banks start together the
// right one starts a moment after the left, so that all twelve fans do not
// start at once.
void apply() {
  const bool left = target(fans::Bank::Left);
  const bool right = target(fans::Bank::Right);
  if (left && !fans::isOn(fans::Bank::Left)) leftOnMs = millis();
  fans::set(fans::Bank::Left, left);
  const bool stagger = right && left && millis() - leftOnMs < STAGGER_MS;
  if (!stagger) fans::set(fans::Bank::Right, right);
  fans::set(fans::Bank::Mix, target(fans::Bank::Mix));
}

}  // namespace

namespace control {

void begin() {
  changedMs = millis();
  restoreDay();
}

void loop() {
  const uint32_t now = millis();
  if (now - lastEvalMs >= EVAL_INTERVAL_MS) {
    lastEvalMs = now;
    st.automatic = params::get(params::FanAuto) >= 0.5f;
    if (st.automatic != wasAutomatic) {
      klog(st.automatic ? "[ctl] automatic fan control on" : "[ctl] automatic fan control off");
      wasAutomatic = st.automatic;
    }
    smoothVolts();
    evaluateBattery();
    evaluateCritical();
    evaluate();
    evaluateBudget();
    evaluateDew();
    st.mixAutomatic = params::get(params::MixAuto) >= 0.5f;
    evaluateMix();
    evaluateSpeed();
  }
  apply();
}

Status status() { return st; }

void setMode(fans::Bank bank, Mode m) {
  const int index = static_cast<int>(bank);
  if (modes[index] == m) return;
  if (batCritical && m == Mode::On) {
    klog("[ctl] %s not forced on: battery critical", BANK_NAMES[index]);
    return;
  }
  modes[index] = m;
  klog("[ctl] %s %s", BANK_NAMES[index], m == Mode::Auto ? "back on auto" : m == Mode::On ? "forced on" : "forced off");
  // Back on auto drops any speed set by hand: the automatic speed under
  // spd_auto, else full speed.
  if (m == Mode::Auto) {
    const uint8_t automatic = bank == fans::Bank::Mix ? st.mixSpeed : st.ventSpeed;
    fans::setSpeed(bank, st.speedAuto ? automatic : 100);
  }
}

Mode mode(fans::Bank bank) { return modes[static_cast<int>(bank)]; }

const char* modeName(Mode m) { return m == Mode::Auto ? "auto" : m == Mode::On ? "on" : "off"; }

float waterContent(float tempC, float humidity) {
  // Magnus formula for saturation vapour pressure, in hPa.
  const float saturation = 6.112f * expf(17.62f * tempC / (243.12f + tempC));
  return 216.7f * (humidity / 100.0f) * saturation / (273.15f + tempC);
}

float dewPoint(float tempC, float humidity) {
  // Magnus formula, same constants as above.
  const float g = logf(max(humidity, 0.1f) / 100.0f) + 17.62f * tempC / (243.12f + tempC);
  return 243.12f * g / (17.62f - g);
}

}  // namespace control
