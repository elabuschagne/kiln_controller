#pragma once
#include <Arduino.h>

#include "fans.h"

// Fan control, mains build: the kiln runs on a 12 V mains supply (20 A), with
// the solar charge controller and battery disconnected, so power costs
// nothing and only the air decides. Air path: outside -> fans -> hotbox ->
// kiln -> outlet vents.
//
//   Sensor 1: outside air at the fan inlet
//   Sensor 2: kiln air
//   Sensor 3: hotbox (optional)
//
// Vent fans run by default, bringing in fresh air and pushing out the cold,
// stale air that pools at the bottom of the pile below the kiln probe. They
// stop only when:
//
//   - the outside air holds wet_stop_gap g/m3 more water than the kiln air
//     (they may start again once that is down to half), or
//   - the hotbox is cold_stop_dt colder than the kiln (again clearing at
//     half) and the outside air is not at least fan_off_gap drier than the
//     kiln air: cold, dry air is worth the lost heat. With no hotbox sensor
//     this check is skipped.
//
// fan_min_run and fan_min_rest apply. A hotbox holding more water than the
// outside or kiln air (condensate evaporating, say) is flushed by the same
// running fans; the reason shown says so.
//
// The battery and the time of day play no part. Without a kiln or outside reading they run, as moving air is the safe
// side against mould. A hotbox above hot_max runs them whatever the rest says.
// Both banks always switch together.
//
// Mixing fans: they run all the time while mix_auto is 1, so the air over the
// wood never goes still.
//
// Every fan runs at full speed; the speed settings (spd_*, mix_spd_*) and all
// battery, budget and condensation-burst settings are ignored. The
// condensation risk is still worked out for the page and Home Assistant.
//
// The decision is always worked out and logged. It only drives the vent fans
// while fan_auto is 1. Each output can also be forced on or off; auto hands it
// back to the decision at full speed. Overrides are not saved.
namespace control {

enum class Mode : uint8_t { Auto, On, Off };

struct Status {
  bool automatic = false;      // fan_auto is on
  bool want = false;           // the decision: fans should be running
  const char* why = "starting";  // short reason for the current decision
  bool valid = false;          // kiln and incoming-air readings were available
  bool hotbox = false;         // heatDt is hotbox over kiln (else kiln over outside)
  float waterGap = 0;          // g/m3, kiln minus outside (or hotbox, see gapFromHotbox)
  bool gapFromHotbox = false;  // no outside reading: the water gap is over the hotbox air
  float heatDt = 0;            // C
  bool mixAutomatic = false;   // mix_auto is on
  bool mixWant = false;        // mixing fans should be running
  bool mixAlone = false;       // ... on their own, the vent fans off (mix_alone_dt)
  bool batteryLow = false;     // low-battery cutoff (or no battery reading) is keeping fans on auto off
  bool batteryCritical = false;  // bat_hard_v tripped: every output off, forced ones included
  bool flushing = false;       // a test flush is running (see the notes above)
  float inletDew = 0;          // C, dew point of the incoming air
  bool heatDrying = false;     // the fans run on the strong heat rule, not the water gap
  bool mildDry = false;        // the fans run on the mild dry air rule (out_close_dt)
  bool speedAuto = false;      // spd_auto is on
  uint8_t ventSpeed = 100;     // % the vent banks on auto run at under spd_auto
  uint8_t mixSpeed = 100;      // % the mixing fans on auto run at under spd_auto

  // Condensation (see the dew relief notes above).
  bool dewValid = false;         // there was a kiln reading to work it out from
  float dewPoint = 0;            // C, of the kiln air
  float surfaceC = 0;            // C, estimate of the coldest inside surface
  const char* surfaceFrom = "";  // "hotbox", "outside" or "kiln": what surfaceC is based on
  bool dewRisk = false;          // surfaceC is within dew_margin of the dew point
  bool dewBurst = false;         // a condensation vent burst is running

  // Nightly budget (see the notes above).
  bool daytime = false;     // the panel has been charging (from 10 min in to 30 min after)
  float dayAh = 0;          // Ah, net charge since the day started (counts on through the night)
  float nightBudget = NAN;  // Ah the bursts may take tonight, NAN for no budget
  float nightUsed = 0;      // Ah drawn since dusk, the board's own draw included
  float nightAllowed = 0;   // Ah of the budget due by now (pacing)
  float budgetFromDay = 0;  // Ah, night_frac of the day's charge
  float budgetFromSoc = 0;  // Ah, the charge above night_soc at dusk
  float burstNeedAh = 0;    // Ah one burst takes: room a burst needs under the pace
};

void begin();
void loop();
Status status();

// Main loop only (the web server goes through the console queue).
void setMode(fans::Bank bank, Mode mode);
Mode mode(fans::Bank bank);  // safe from any task
const char* modeName(Mode mode);  // "auto", "on", "off"

// Water vapour in air, in g/m3.
float waterContent(float tempC, float humidity);

// Dew point of air, in C.
float dewPoint(float tempC, float humidity);

}  // namespace control
