#pragma once

// Reset button and status LED.
//
// Button: hold for BUTTON_HOLD_MS to forget WiFi; the board restarts into the
// setup portal when the button is released.
//
// LED: fast blink   = not on WiFi (needs setup, or the saved WiFi is unreachable)
//      slow blink   = joining WiFi
//      short flash  = connected
//      flicker      = WiFi forgotten, release the button
namespace panel {

void begin();
void loop();

}  // namespace panel
