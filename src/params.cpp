#include "params.h"

#include <Preferences.h>

#include "fans.h"
#include "klog.h"

namespace {

struct Def {
  const char* name;  // also the NVS key: 15 characters at most
  float def;
  float min;
  float max;
  const char* unit;
  const char* help;
};

// Same order as params::Id.
const Def DEFS[params::Count] = {
    {"fan_auto", 0.0f, 0.0f, 1.0f, "", "1 lets the controller switch the fans; 0 leaves them manual and only logs what it would do"},
    {"fan_on_gap", 1.5f, 0.0f, 20.0f, "g/m3", "fans start when kiln air holds this much more water than outside air"},
    {"fan_off_gap", 0.7f, 0.0f, 20.0f, "g/m3", "fans stop when that gap falls below this"},
    {"fan_min_dt", 2.0f, 0.0f, 30.0f, "C", "fans only run while the kiln is at least this much warmer than outside"},
    {"fan_min_run", 300.0f, 0.0f, 7200.0f, "s", "shortest time the fans stay on"},
    {"fan_min_rest", 300.0f, 0.0f, 7200.0f, "s", "shortest time the fans stay off"},
    {"hot_on_dt", 8.0f, 0.0f, 60.0f, "C", "with a hotbox sensor: fans start when the hotbox is this much warmer than the kiln"},
    {"hot_off_dt", 0.0f, -10.0f, 60.0f, "C", "with a hotbox sensor: fans stop when that difference falls below this; 0 keeps them running while the incoming air is no colder than the kiln (with air flowing the kiln settles 1-2 C below the hotbox)"},
    {"hot_max", 60.0f, 30.0f, 110.0f, "C", "fans run whenever the hotbox is hotter than this, to protect the roof and cable"},
    {"mix_auto", 0.0f, 0.0f, 1.0f, "", "1 lets the controller switch the mixing fans; 0 leaves them manual"},
    {"mix_on_v", 13.2f, 0.0f, 15.0f, "V", "mixing fans only run with the vent fans, and start once the battery is at least this (the panel charging)"},
    {"mix_off_v", 12.7f, 0.0f, 15.0f, "V", "mixing fans stop when the battery stays below this for a minute, then rest 10 minutes; their own, higher cutoff"},
    {"fan_low_trig", 0.0f, 0.0f, 1.0f, "", "0 for MOSFET modules (pin high = on); 1 for relay boards that switch on when the pin is low"},
    {"bat_cut_v", 12.1f, 0.0f, 15.0f, "V", "fans on auto stop when the battery stays at or below this for a minute; 0 turns the cutoff off"},
    {"bat_resume_v", 12.8f, 0.0f, 15.0f, "V", "after a cutoff, fans on auto may run again once the battery is above this (normally only while charging)"},
    {"dew_relief", 1.0f, 0.0f, 1.0f, "", "1 runs short vent bursts (with fan_auto on) when condensation on the coldest surface is likely; 0 turns this off"},
    {"dew_margin", 3.0f, 0.0f, 15.0f, "C", "condensation counts as likely when the coldest surface is less than this above the kiln air's dew point"},
    {"dew_run", 600.0f, 30.0f, 3600.0f, "s", "length of one condensation vent burst"},
    {"dew_rest", 1500.0f, 60.0f, 14400.0f, "s", "shortest time between the end of one condensation burst and the start of the next"},
    {"dew_min_v", 12.2f, 0.0f, 15.0f, "V", "condensation bursts only start while the battery (fans off) is at least this"},
    {"dew_day_a", 0.2f, 0.0f, 3.0f, "A", "by day a condensation burst only starts while the panel puts at least this into the battery (fans off), so the panel carries it; otherwise it waits for dusk and the night's budget. 0 turns the check off"},
    {"dew_night", 0.0f, 0.0f, 1.0f, "", "1: condensation bursts also run at night, within the night's budget; 0 (default): only by day, when the panel carries them. Measured in Dec 2026, night bursts barely moved the kiln's water content or the dew margin, as the wood refills the air within minutes"},
    {"flush_run", 180.0f, 0.0f, 1800.0f, "s", "with no outside sensor, length of a test flush to refresh the hotbox air before judging the water gap; 0 turns test flushes off"},
    {"flush_rest", 1800.0f, 300.0f, 14400.0f, "s", "a test flush only starts once the fans have been off this long, so the hotbox air has gone stale"},
    {"heat_dry_dt", 12.0f, 0.0f, 60.0f, "C", "strong heat: fans also start when the hotbox is this much warmer than the kiln, even if the incoming air holds more water, as hot air still dries the wood; 0 turns this off"},
    {"heat_dry_spare", 1.0f, -5.0f, 15.0f, "C", "after the minimum run time, strong heat keeps the fans running only while the kiln air is at least this much warmer than the incoming air's dew point, so the incoming water does not keep condensing inside"},
    {"hot_off_bat_dt", 3.0f, -10.0f, 60.0f, "C", "with a hotbox sensor, while the fans run on the battery (below 13.0 V, the panel not keeping up): fans stop when the hotbox is less than this much warmer than the kiln; while charging hot_off_dt applies"},
    {"bat_hard_v", 11.8f, 10.5f, 13.0f, "V", "absolute limit: at or below this for a minute every fan goes off, forced ones too, and forcing on is refused until the battery is above bat_resume_v"},
    {"pwm_hz", 5000.0f, 50.0f, 40000.0f, "Hz", "pulse rate for fan speeds below 100 %; XY-MOS modules are rated to 20 kHz but switch too slowly there to hold the duty, so low speeds barely cut the current. 5 kHz measured best on the bench"},
    {"fan_kick_s", 2.0f, 0.0f, 10.0f, "s", "a fan starting below 100 % runs at full speed this long first, as fans may not start on a low average voltage; 0 turns this off"},
    {"mix_speed_wire", 0.0f, 0.0f, 1.0f, "", "0: GPIO 32 pulses the mixing fans' power like the vent banks; 1: their speed goes on their 4th (PWM) wire from GPIO 23 instead, and GPIO 32 only switches their power"},
    {"spd_auto", 0.0f, 0.0f, 1.0f, "", "1: while the vent banks and mixing fans run on auto, their speed follows the battery, a PI loop holding it at spd_v (vent banks) or mix_spd_v (mixing fans); 0: they run at the speed set with the fan command"},
    {"spd_v", 13.9f, 12.0f, 15.0f, "V", "automatic speed: the battery voltage to hold. Above it the panel has power to spare and the fans speed up, up to 100 %; below it they slow down to the floor (spd_bat, spd_min)"},
    {"spd_min", 30.0f, 5.0f, 100.0f, "%", "automatic speed: the floor at bat_cut_v, the lowest automatic speed"},
    {"spd_bat", 50.0f, 5.0f, 100.0f, "%", "automatic speed: the floor at 13.0 V and above (on battery, the panel not charging); between bat_cut_v and 13.0 V the floor slides from spd_min to this"},
    {"spd_kp", 30.0f, 0.0f, 500.0f, "%/V", "automatic speed of the vent banks: immediate change for each volt the battery moves. Too high and the speed hunts up and down every few seconds"},
    {"spd_ki", 1.0f, 0.0f, 20.0f, "%/V/s", "automatic speed of the vent banks: change per second for each volt the battery is away from spd_v"},
    {"mix_spd_v", 14.0f, 12.0f, 15.0f, "V", "automatic speed for the mixing fans: the battery voltage they hold while running. Below it they slow down to mix_spd_min so the battery charges; above it they speed up, up to 100 %"},
    {"mix_spd_min", 30.0f, 5.0f, 100.0f, "%", "automatic speed: the mixing fans' lowest speed"},
    {"mix_ramp", 0.2f, 0.0f, 20.0f, "%/s", "automatic speed: the fastest the mixing fans speed up, so their large current does not pull the battery down in steps and set both speed loops hunting; slowing down is not limited. 0 turns the limit off"},
    {"mix_kp", 10.0f, 0.0f, 500.0f, "%/V", "automatic speed of the mixing fans: immediate change for each volt the battery moves. Their current moves the battery far, so too high and they hunt against the vent banks and the charge controller"},
    {"mix_ki", 1.0f, 0.0f, 20.0f, "%/V/s", "automatic speed of the mixing fans: change per second for each volt the battery is away from mix_spd_v"},
    {"mix_rest", 600.0f, 0.0f, 7200.0f, "s", "after the battery stops the mixing fans (below mix_off_v for a minute) they stay off at least this long before they may start again"},
    {"shunt_mohm", 3.75f, 0.1f, 1000.0f, "mOhm", "battery current shunt on the INA226's IN+/IN-: 3.75 for a 20 A / 75 mV shunt, 100 for the breakout's own R100. Fine-tune it against a clamp meter, or with the command cal amps <A>"},
    {"shunt_flip", 0.0f, 0.0f, 1.0f, "", "0: IN+ on the battery side, charging reads positive; 1: the shunt leads are the other way round, flip the sign"},
    {"wifi_sleep", 1.0f, 0.0f, 1.0f, "", "1: the WiFi radio dozes between beacons (modem sleep), saving about a third of the controller's own current; 0 keeps it awake, for a link too weak to answer requests reliably while it dozes"},
    {"cpu_mhz", 80.0f, 80.0f, 240.0f, "MHz", "processor clock: 80 (lowest that keeps WiFi), 160 or 240; lower saves power, and the controller does little work. Other values round to the nearest of these"},
    {"bat_ah", 6.0f, 1.0f, 200.0f, "Ah", "battery capacity, for the state of charge; lower it in the cold or for a worn battery (the log's capacity checks show what it really holds)"},
    {"bat_eff", 0.9f, 0.5f, 1.0f, "", "share of the charging current the battery stores, for the state of charge: about 0.85-0.9 for lead-acid"},
    {"night_radio", 1.0f, 0.0f, 1.0f, "", "1: at night, with the battery low, the WiFi radio goes off for radio_off_min at a time and wakes briefly to report; 0 keeps it on"},
    {"night_from_h", 1.0f, 0.0f, 23.0f, "h", "local hour the night radio schedule starts"},
    {"night_to_h", 7.0f, 0.0f, 23.0f, "h", "local hour it ends; from then the radio stays on"},
    {"radio_off_min", 30.0f, 5.0f, 120.0f, "min", "how long the radio stays off each time at night; it then wakes for about 2 minutes to report and take commands"},
    {"radio_soc", 50.0f, 0.0f, 100.0f, "%", "the night radio schedule only runs while the battery's estimated charge is below this"},
    {"spd_tau", 30.0f, 0.0f, 300.0f, "s", "automatic speed and the mixing fans' start and stop follow the battery voltage smoothed over about this long, so the jumps as the charge controller drops in and out of regulation do not set them hunting; 0 uses each reading as is"},
    {"spd_ramp", 0.5f, 0.0f, 20.0f, "%/s", "automatic speed: the fastest the vent banks' speed changes, up or down (0.5: about 2 minutes from 30 % to 100 %); 0 turns the limit off"},
    {"bat_comp", 1.0f, 0.0f, 1.0f, "", "1: the low-battery cutoff judges the battery as if at rest, adding back the drop across the measured resistance while the fans draw current, so their load does not trip it early; 0 uses the voltage as read"},
    {"mix_alone_dt", 5.0f, 0.0f, 60.0f, "C", "mixing fans alone: while the vent fans are off (the outside air too wet, say), the mixing fans run on their own to push the hot air gathering under the roof down into the stack, once the hotbox is this much warmer than the kiln and the panel is charging (mix_on_v); they stop below half of it. 0 turns this off"},
    {"bat_cut_soc", 50.0f, 0.0f, 100.0f, "%", "low-battery cutoff on the estimated state of charge: fans on auto stop once it has been at or below this for a minute, however far the voltage sags under load; bat_cut_v then only applies while there is no estimate. 0 goes back to the voltage cutoff"},
    {"night_frac", 0.75f, 0.0f, 2.0f, "", "nightly budget: the night may take this share of the charge the day put in (net, as counted at the shunt), everything drawn after dusk counted, the board's own draw included; condensation bursts only run within it, so the battery keeps some of each sunny day and can work its way up to full. 0 turns the budget off"},
    {"night_h", 14.0f, 1.0f, 24.0f, "h", "nightly budget: spread over about this many hours from dusk, so the bursts last until dawn instead of using it up early"},
    {"night_soc", 80.0f, 0.0f, 100.0f, "%", "nightly budget: at least the charge above this level at dusk (from the estimate and bat_ah), for when the battery is too full to take much in by day; 100 turns this off"},
    {"out_close_dt", 2.0f, -1.0f, 20.0f, "C", "mild dry air: while the panel is charging (13.0 V and up), the fans also run when the outside air is drier than the kiln air (fan_on_gap / fan_off_gap) and at most this much colder than the kiln, however little the hotbox adds, since such air takes water out without cooling the kiln; with the fans running they keep going within 1 C more. A negative value turns this off"},
    {"wet_stop_gap", 1.0f, 0.0f, 20.0f, "g/m3", "mains build: the vent fans stop when the outside air holds this much more water than the kiln air, and may start again once that is down to half"},
    {"cold_stop_dt", 3.0f, 0.0f, 30.0f, "C", "mains build: the vent fans stop when the hotbox is this much colder than the kiln and the outside air is not at least fan_off_gap drier than the kiln air (cold, dry air is worth the lost heat), and may start again once that is down to half"},
};

Preferences prefs;
float values[params::Count];
bool changed[params::Count];

int find(const String& name) {
  for (uint8_t i = 0; i < params::Count; i++) {
    if (name == DEFS[i].name) return i;
  }
  return -1;
}

void logOne(uint8_t i) {
  klog("%-13s %g %s%s", DEFS[i].name, values[i], DEFS[i].unit, changed[i] ? "" : " (default)");
}

void restoreDefault(uint8_t i) {
  if (changed[i]) prefs.remove(DEFS[i].name);
  values[i] = DEFS[i].def;
  changed[i] = false;
}

}  // namespace

namespace params {

void begin() {
  prefs.begin("kilnparams", false);
  for (uint8_t i = 0; i < Count; i++) {
    changed[i] = prefs.isKey(DEFS[i].name);
    values[i] = changed[i] ? prefs.getFloat(DEFS[i].name, DEFS[i].def) : DEFS[i].def;
    // A stored value can fall outside the range after a firmware change.
    if (values[i] < DEFS[i].min || values[i] > DEFS[i].max) restoreDefault(i);
  }
}

float get(Id id) { return values[id]; }
const char* name(Id id) { return DEFS[id].name; }
float minOf(Id id) { return DEFS[id].min; }
float maxOf(Id id) { return DEFS[id].max; }
const char* unit(Id id) { return DEFS[id].unit; }

void set(const String& name, const String& value) {
  const int i = find(name);
  if (i < 0) {
    klog("unknown parameter \"%s\", try: get", name.c_str());
    return;
  }
  char* end = nullptr;
  const float v = strtof(value.c_str(), &end);
  if (value.isEmpty() || *end != '\0' || isnan(v)) {
    klog("usage: set <name> <number>");
    return;
  }
  if (v < DEFS[i].min || v > DEFS[i].max) {
    klog("%s must be between %g and %g %s", DEFS[i].name, DEFS[i].min, DEFS[i].max, DEFS[i].unit);
    return;
  }
  prefs.putFloat(DEFS[i].name, v);
  values[i] = v;
  changed[i] = true;
  logOne(i);
  fans::refresh();
}

void unset(const String& name) {
  if (name == "all") {
    for (uint8_t i = 0; i < Count; i++) restoreDefault(i);
    klog("all parameters back to defaults");
    fans::refresh();
    return;
  }
  const int i = find(name);
  if (i < 0) {
    klog("unknown parameter \"%s\", try: get", name.c_str());
    return;
  }
  restoreDefault(i);
  logOne(i);
  fans::refresh();
}

void logAll() {
  for (uint8_t i = 0; i < Count; i++) logOne(i);
}

void writeJson(Print& out) {
  out.print('[');
  for (uint8_t i = 0; i < Count; i++) {
    const Def& d = DEFS[i];
    out.printf("%s{\"name\":\"%s\",\"value\":%g,\"default\":%g,\"min\":%g,\"max\":%g,\"unit\":\"%s\",\"help\":\"%s\"}",
               i ? "," : "", d.name, values[i], d.def, d.min, d.max, d.unit, d.help);
  }
  out.print(']');
}

}  // namespace params
