#include "panel.h"

#include <Arduino.h>

#include "config.h"
#include "klog.h"
#include "history.h"
#include "net.h"
#include "settings.h"

namespace {

bool held = false;
bool fired = false;
uint32_t heldSince = 0;

}  // namespace

namespace panel {

void begin() {
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
}

void loop() {
  const uint32_t now = millis();

  if (digitalRead(PIN_BUTTON) == LOW) {
    if (!held) {
      held = true;
      heldSince = now;
    } else if (!fired && now - heldSince >= BUTTON_HOLD_MS) {
      fired = true;
      settings::clearWifi();
      klog("[panel] WiFi forgotten, release the button to restart");
    }
  } else {
    // Restart only after release: GPIO0 held low during a reset can put the
    // chip into flash mode.
    if (fired) {
      history::save();
      logbuf::flush();
      ESP.restart();
    }
    held = false;
  }

  bool on = false;
  if (fired) {
    on = (now % 120) < 60;
  } else {
    switch (net::state()) {
      case net::State::Setup:
      case net::State::Fallback:
        on = (now % 400) < 200;
        break;
      case net::State::Connecting:
        on = (now % 1000) < 500;
        break;
      case net::State::Connected:
        on = (now % 3000) < 60;
        break;
      case net::State::RadioOff:
      case net::State::Waking:
        break;
    }
  }
  digitalWrite(PIN_LED, on);
}

}  // namespace panel
