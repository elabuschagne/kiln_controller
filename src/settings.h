#pragma once
#include <Arduino.h>

// Persistent settings in NVS. Values are read once at boot; saves take effect
// on the next restart.
namespace settings {

void begin();

bool hasWifi();
const String& wifiSsid();
const String& wifiPass();

void saveWifi(const String& ssid, const String& pass);
void clearWifi();

// The controller's name: its hostname (<name>.local), shown on the pages, and
// the default MQTT base topic and Home Assistant device name, so that a second
// board on the bench can be told apart from the kiln. DEFAULT_NAME until set.
const String& name();
bool isDefaultName();
// 1-24 characters: lowercase letters, digits and hyphens, not starting or
// ending with a hyphen. Returns an error message, or nullptr if valid.
const char* checkName(const String& name);
void saveName(const String& name);  // takes effect after a restart

}  // namespace settings
