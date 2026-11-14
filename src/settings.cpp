#include "settings.h"

#include <Preferences.h>

#include "config.h"

namespace {

Preferences prefs;
String ssid;
String pass;
String controllerName = DEFAULT_NAME;

}  // namespace

namespace settings {

void begin() {
  prefs.begin("kiln", false);
  // isKey first: getString logs an error for keys that were never written.
  if (prefs.isKey("ssid")) ssid = prefs.getString("ssid", "");
  if (prefs.isKey("pass")) pass = prefs.getString("pass", "");
  if (prefs.isKey("name")) {
    const String saved = prefs.getString("name", DEFAULT_NAME);
    if (!checkName(saved)) controllerName = saved;
  }
}

bool hasWifi() { return ssid.length() > 0; }
const String& wifiSsid() { return ssid; }
const String& wifiPass() { return pass; }

void saveWifi(const String& newSsid, const String& newPass) {
  prefs.putString("ssid", newSsid);
  prefs.putString("pass", newPass);
}

void clearWifi() {
  prefs.remove("ssid");
  prefs.remove("pass");
}

const String& name() { return controllerName; }
bool isDefaultName() { return controllerName == DEFAULT_NAME; }

const char* checkName(const String& n) {
  if (n.length() < 1 || n.length() > 24) return "The name must be 1 to 24 characters.";
  for (unsigned int i = 0; i < n.length(); i++) {
    const char c = n[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
      return "Use only lowercase letters, digits and hyphens.";
    }
  }
  if (n[0] == '-' || n[n.length() - 1] == '-') return "The name cannot start or end with a hyphen.";
  return nullptr;
}

void saveName(const String& n) {
  if (n == DEFAULT_NAME) {
    prefs.remove("name");
  } else {
    prefs.putString("name", n);
  }
}

}  // namespace settings
