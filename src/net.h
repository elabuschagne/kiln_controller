#pragma once
#include <Arduino.h>

// WiFi state machine. Never blocks: the rest of the firmware runs whether or
// not the network is up.
namespace net {

// The setup AP runs alongside these states: it is up after every restart and
// whenever the saved WiFi is unreachable (see AP_LINGER_MS), except during the
// night radio schedule.
//
// Night radio schedule (night_radio): between night_from_h and night_to_h
// local time, while the battery's estimated charge is below radio_soc, the
// radio goes off for radio_off_min at a time, then joins for about 2 minutes
// to report to Home Assistant and take commands. If it cannot join it simply
// goes off again: no setup AP, which would cost more than it saves. Commands
// sent while it is off are lost. The fans, sensors and history carry on.
enum class State {
  Setup,       // no saved WiFi
  Connecting,  // trying to join the saved WiFi
  Connected,   // on the saved WiFi
  Fallback,    // could not join; retrying in the background
  RadioOff,    // night radio schedule: radio off; never starts the setup AP
  Waking,      // night radio schedule: joining for a short report
};

void begin();
void loop();

// Troubleshooting: behaves as if the saved WiFi has disappeared, so the
// fallback to the setup AP can be watched. Lasts until the next restart.
void testOutage();

State state();
const char* stateName();
bool apActive();
const String& apSsid();

}  // namespace net
