#pragma once
#include <Arduino.h>

// WiFi state machine. Never blocks: the rest of the firmware runs whether or
// not the network is up.
namespace net {

// The setup AP runs alongside these states: it is up after every restart and
// whenever the saved WiFi is unreachable (see AP_LINGER_MS).
enum class State {
  Setup,       // no saved WiFi
  Connecting,  // trying to join the saved WiFi
  Connected,   // on the saved WiFi
  Fallback,    // could not join; retrying in the background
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
