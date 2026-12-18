#pragma once
#include <Arduino.h>

#include "fans.h"

// Fan control. Air path: outside -> fans -> hotbox -> kiln -> outlet vents.
//
//   Sensor 1: outside air at the fan inlet
//   Sensor 2: kiln air
//   Sensor 3: hotbox (optional)
//
// The fans should run when moving air through removes water and there is heat
// to keep doing so:
//
//   - the kiln air holds more water than the outside air (fan_on_gap /
//     fan_off_gap; with no outside sensor the hotbox air is used, as heating
//     does not change how much water the air holds), and
//   - the hotbox is warmer than the kiln (hot_on_dt / hot_off_dt; while the
//     battery is below 13.0 V, so the panel is not covering the fans, they
//     stop at hot_off_bat_dt instead if that is higher) or, with no
//     hotbox sensor, the kiln is warmer than outside (fan_min_dt, stopping at
//     half of it).
//
// With no outside sensor the hotbox reading only matches the outside air while
// air is moving: still hotbox air can pick up water, for example from
// condensate on the roof evaporating in the morning sun. So when there is heat
// but the water gap says no, and the fans have been off for flush_rest seconds,
// the fans run a test flush of flush_run seconds. Afterwards the normal rules
// decide from the fresh reading: keep running, or stop until the next flush.
//
// Strong heat: what dries wood is low relative humidity, so hot air dries it
// even when it carries a little more water than the kiln air, and the kiln
// (behind the baffle) only warms when air moves through it. With a hotbox
// sensor the fans also start when the hotbox is heat_dry_dt warmer than the
// kiln, whatever the water gap. Once the minimum run time is up they keep
// running while the hotbox is at least hot_off_dt warmer and the kiln air is
// at least heat_dry_spare above the incoming air's dew point; a cold kiln that
// the air has not warmed by then would keep condensing the incoming water.
//
// Mild dry air: with an outside sensor and the panel charging (13.0 V and
// up), the fans also run when the water gap says yes and the outside air is
// at most out_close_dt colder than the kiln, however little the hotbox adds:
// such air takes water out without cooling the kiln, and the panel pays for
// it. Running, they keep going while the gap holds (fan_off_gap) and the
// outside air is within out_close_dt + 1 C. On the battery this rule does
// not apply.
//
// A hotbox above hot_max runs the fans whatever the rest says. Both banks
// always switch together. All thresholds are tuning parameters (params.h).
//
// Low battery overrides all of that: once the battery has been at or below
// bat_cut_v for a minute, the vent and mixing fans stay off until it is back
// above bat_resume_v. Without a battery reading they stay off too.
//
// Mixing fans inside the kiln (below the baffle) draw about as much as all
// the vent fans together (measured 1.7 A against 1.85 A), so they only run on
// solar power: while the vent fans run, starting once the battery reads at
// least mix_on_v (the panel charging), and stopping when it stays below
// mix_off_v for a minute (then resting mix_rest, 10 minutes). The low-battery cutoff stops them too. They follow that only while
// mix_auto is 1.
//
// Dew relief: condensation forms on a surface colder than the kiln air's dew
// point. The kiln sensor hangs in open air, so the coldest surface is
// estimated: at night the inner roof sits against the hotbox air, so the
// hotbox temperature (a little colder than the roof itself, so on the safe
// side); with no hotbox sensor the outside temperature (the walls are warmer);
// with neither, the kiln air itself. Condensation counts as likely when that
// surface is less than dew_margin above the dew point, clearing 1 C above it.
// While it is likely and the fans are off, the vent fans run bursts of
// dew_run seconds at least dew_rest seconds apart, replacing kiln air with
// drier incoming air to bring the dew point down. Bursts need dew_relief and
// fan_auto at 1, incoming air at least fan_off_gap drier than the kiln, and
// the battery (fans off) at or above dew_min_v; the low-battery cutoff stops
// them like any other run.
//
// Automatic speed (spd_auto): while the vent banks run on auto, a PI loop on
// the battery voltage sets their speed. Above spd_v the panel has power to
// spare and the fans speed up, up to 100 %; below it they slow down to a
// floor that follows the battery: spd_bat at 13.0 V and above, sliding to
// spd_min at bat_cut_v. Each run starts at the floor (after the start-up kick).
// The mixing fans get their own loop, holding the battery at mix_spd_v (14.0 V)
// between mix_spd_min and 100 %: they draw the most, so they give way first
// when the sun weakens and the battery stops charging, and only speed up once
// the vent banks are at full speed, and then no faster than mix_ramp (%/s), as
// a quick step in their current drops the battery enough to set both loops
// hunting. Their start and stop voltages (mix_on_v,
// mix_off_v) are unchanged, but under automatic speed they only start once the
// vent banks are at 100 %; after a battery stop they rest mix_rest seconds.
// The loops and the mixing fans' start and stop use the battery voltage
// smoothed over spd_tau, and the vent speed changes at most spd_ramp %/s.
// The low-battery cutoff (bat_comp) judges the battery as if at rest.
//
// Mixing fans alone (mix_alone_dt): while the vent fans are off, the mixing
// fans may run on their own to push the hot air gathering under the roof down
// into the stack, once the hotbox is mix_alone_dt warmer than the kiln and the
// panel is charging (mix_on_v); they stop below half that lead, or on the
// battery rules above.
//
// Nightly budget (night_frac): the panel puts back only so much each day, so
// the night may only take night_frac of what the day put in (the net charge at
// the shunt from the start of the day to dusk), counting everything drawn
// after dusk, the board's own ~0.04 A included, paced evenly over night_h
// hours (or, if more, the charge above night_soc at dusk, for a battery too
// full to take much in by day): a condensation burst only starts while the
// night's spend is
// within the share of the budget due so far with room for a whole burst (its
// draw learnt from the last night burst, 0.75 A until then, times dew_run), and
// a running one ends once the whole budget is spent. By day there is no
// budget; a burst then only starts while the panel puts at least dew_day_a
// into the battery with the fans off, so the panel carries it. With dew_night
// 0 (the default) no burst starts at night at all; the budget then only sees
// the board's own draw. Day starts after 10 minutes of the panel charging
// (0.1 A in, or 13.0 V); dusk is 30 minutes without. Until the first dusk after
// a power loss there is no budget and bursts run as before; the low-battery
// cutoff stays in force regardless. The day's count and the budget carry over
// a software restart (a flash, a reboot, a crash). The charge in during the
// first 10 minutes counts once the day is confirmed.
// Their gains are mix_kp and mix_ki; the vent banks' are spd_kp and spd_ki. Outputs forced on keep the speed set with the fan
// command.
//
// The decision is always worked out and logged. It only drives the fans while
// the fan_auto parameter is 1; otherwise the fans stay under manual control.
//
// Each output (left bank, right bank, mixing fans) can also be forced on or
// off, for testing the wiring. Forced overrides the decision, the hotbox limit
// and the low-battery cutoff, but not bat_hard_v: once the battery has been at
// or below that for a minute, every output goes off and back to auto, and
// forcing one on is refused until the battery is above bat_resume_v. Auto hands the output back to the decision
// (which keeps it off while fan_auto or mix_auto is 0) and drops any speed set
// by hand: back to the automatic speed, or 100 %. Overrides are not saved; every output
// is back on auto after a restart.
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
