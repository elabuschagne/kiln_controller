#include "control.h"

#include "fans.h"
#include "klog.h"
#include "params.h"
#include "sensors.h"

// Mains build: the kiln runs on a 12 V mains supply, so power costs nothing
// and the fans are judged on the air alone. See control.h.

namespace {

constexpr uint8_t OUTSIDE = 0;
constexpr uint8_t KILN = 1;
constexpr uint8_t HOTBOX = 2;

constexpr uint32_t EVAL_INTERVAL_MS = 5000;
constexpr uint32_t STAGGER_MS = 1000;       // second bank starts this long after the first
constexpr float HOT_MAX_HYSTERESIS = 5.0f;  // C below hot_max before the over-temperature run ends
constexpr float DEW_CLEAR_EXTRA = 1.0f;     // C above dew_margin before the condensation risk clears

const char* const BANK_NAMES[] = {"left bank", "right bank", "mixing fans"};

control::Status st;
volatile control::Mode modes[3] = {control::Mode::Auto, control::Mode::Auto, control::Mode::Auto};
uint32_t lastEvalMs = 0;
uint32_t changedMs = 0;
bool everChanged = false;
bool overTemp = false;
bool wasAutomatic = false;
bool wasMixAutomatic = false;
uint32_t leftOnMs = 0;
float hotGap = NAN;  // g/m3, hotbox water over the drier of the outside and kiln air

sensors::Reading reading(uint8_t index) {
  return index < sensors::count() ? sensors::get(index) : sensors::Reading();
}

void decide(bool want, const char* why) {
  if (want == st.want) {
    st.why = why;
    return;
  }
  st.want = want;
  st.why = why;
  changedMs = millis();
  everChanged = true;
  klog("[ctl] fans %s%s: %s (water gap %.1f g/m3, hotbox %.1f g/m3 over the drier air, %s %.1f C)",
       st.automatic ? "" : "would ", want ? "start" : "stop", why, st.waterGap, isnan(hotGap) ? 0.0f : hotGap,
       st.hotbox ? "hotbox over kiln" : "kiln over outside", st.heatDt);
}

void evaluate() {
  const sensors::Reading outside = reading(OUTSIDE);
  const sensors::Reading kiln = reading(KILN);
  const sensors::Reading hot = reading(HOTBOX);

  st.valid = kiln.ok && outside.ok;
  st.hotbox = hot.ok && kiln.ok;  // heatDt is hotbox over kiln, else kiln over outside
  st.gapFromHotbox = false;

  if (hot.ok) {
    const float limit = params::get(params::HotMax);
    if (hot.tempC >= limit) overTemp = true;
    if (hot.tempC < limit - HOT_MAX_HYSTERESIS) overTemp = false;
  } else {
    overTemp = false;
  }

  if (st.valid) {
    st.waterGap = control::waterContent(kiln.tempC, kiln.humidity) -
                  control::waterContent(outside.tempC, outside.humidity);
    st.heatDt = st.hotbox ? hot.tempC - kiln.tempC : kiln.tempC - outside.tempC;
    st.inletDew = control::dewPoint(outside.tempC, outside.humidity);
  }
  hotGap = st.valid && hot.ok ? control::waterContent(hot.tempC, hot.humidity) -
                                    min(control::waterContent(kiln.tempC, kiln.humidity),
                                        control::waterContent(outside.tempC, outside.humidity))
                              : NAN;

  // Condensation risk, for the page and Home Assistant only: the coldest
  // inside surface is taken as the hotbox air (against the roof), else the
  // outside air, else the kiln air.
  st.dewValid = kiln.ok;
  if (kiln.ok) {
    st.dewPoint = control::dewPoint(kiln.tempC, kiln.humidity);
    st.surfaceFrom = hot.ok ? "hotbox" : outside.ok ? "outside" : "kiln";
    st.surfaceC = hot.ok ? hot.tempC : outside.ok ? outside.tempC : kiln.tempC;
    const float spare = st.surfaceC - st.dewPoint;
    const float margin = params::get(params::DewMargin);
    if (spare < margin) st.dewRisk = true;
    if (spare >= margin + DEW_CLEAR_EXTRA) st.dewRisk = false;
  } else {
    st.dewRisk = false;
  }

  if (overTemp) {
    decide(true, "hotbox over its limit");
    return;
  }
  // Without the readings to judge by, moving air is the safe side against
  // mould.
  if (!st.valid) {
    decide(true, kiln.ok ? "no outside reading, so the fans run" : "no kiln reading, so the fans run");
    return;
  }

  // Venting is the default. It only stops when the outside air is much
  // wetter than the kiln air, or the hotbox much colder than the kiln while
  // the outside air is no drier; each clears at half its threshold.
  const uint32_t heldS = (millis() - changedMs) / 1000;
  const float wetStop = params::get(params::WetStopGap), coldStop = params::get(params::ColdStopDt);
  const float wetLimit = st.want ? -wetStop : -wetStop / 2;
  const float coldLimit = st.want ? -coldStop : -coldStop / 2;
  const bool tooWet = st.waterGap <= wetLimit;
  // Dry air beats warm air: losing some heat is worth it while the outside
  // air takes water out, so the cold check only applies when it does not.
  const bool dryIn = st.waterGap >= params::get(params::FanOffGap);
  const bool tooCold = st.hotbox && st.heatDt <= coldLimit && !dryIn;
  const char* stop = tooWet ? "outside air is much wetter than the kiln air"
                     : tooCold ? "hotbox is much colder than the kiln and the outside air is no drier"
                               : nullptr;
  if (st.want) {
    if (!stop) {
      st.why = !isnan(hotGap) && hotGap >= params::get(params::FanOffGap)
                   ? "venting; the hotbox air holds more water than the outside or kiln air"
                   : "venting: the outside air is not much wetter and the hotbox not much colder";
    } else if (heldS < params::get(params::FanMinRun)) {
      st.why = "finishing the minimum run time";
    } else {
      decide(false, stop);
    }
  } else {
    if (stop) {
      st.why = stop;
    } else if (everChanged && heldS < params::get(params::FanMinRest)) {
      st.why = "finishing the minimum rest time";
    } else {
      decide(true, "venting: the outside air is not much wetter and the hotbox not much colder");
    }
  }
}

// The mixing fans keep the air moving over the wood at all times: still air
// at the wood surface is what lets mould take hold.
void evaluateMix() {
  st.mixAutomatic = params::get(params::MixAuto) >= 0.5f;
  if (st.mixAutomatic != wasMixAutomatic) {
    klog(st.mixAutomatic ? "[ctl] mixing fans on auto: running all the time" : "[ctl] mixing fans manual");
    wasMixAutomatic = st.mixAutomatic;
  }
  st.mixWant = true;
}

// What an output should be doing: its forced state, or on auto the decision
// (only while automatic control is on).
bool target(fans::Bank bank) {
  const control::Mode m = modes[static_cast<int>(bank)];
  if (m != control::Mode::Auto) return m == control::Mode::On;
  if (bank == fans::Bank::Mix) return st.mixAutomatic && st.mixWant;
  return st.automatic && st.want;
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
  // Full speed always: on mains there is nothing to save.
  for (fans::Bank b : {fans::Bank::Left, fans::Bank::Right, fans::Bank::Mix}) fans::setSpeed(b, 100, true);
  klog("[ctl] mains build: vent fans on the water gap alone, mixing fans all the time, every fan at full speed");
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
    evaluate();
    evaluateMix();
  }
  apply();
}

Status status() { return st; }

void setMode(fans::Bank bank, Mode m) {
  const int index = static_cast<int>(bank);
  if (modes[index] == m) return;
  modes[index] = m;
  klog("[ctl] %s %s", BANK_NAMES[index], m == Mode::Auto ? "back on auto" : m == Mode::On ? "forced on" : "forced off");
  // Back on auto drops any speed set by hand.
  if (m == Mode::Auto) fans::setSpeed(bank, 100);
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
