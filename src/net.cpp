#include "net.h"

#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <time.h>

#include "config.h"
#include "klog.h"
#include "settings.h"

namespace {

DNSServer dns;
net::State st = net::State::Setup;
bool apUp = false;
uint32_t stateSince = 0;
uint32_t lastAttemptMs = 0;
String apName;
bool outageTest = false;
volatile uint8_t lastDisconnectReason = 0;

void startAp() {
  if (apUp) return;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apName.c_str(), AP_PASSWORD);
  // Answer every DNS lookup with our own address so phones open the portal.
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", WiFi.softAPIP());
  apUp = true;
  klog("[net] setup AP \"%s\" up at %s", apName.c_str(), WiFi.softAPIP().toString().c_str());
}

void stopAp() {
  if (!apUp) return;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apUp = false;
  klog("[net] setup AP down");
}

void startConnect() {
  // During an outage test, aim at a network that does not exist.
  const String ssid = outageTest ? String("kiln-outage-test") : settings::wifiSsid();
  WiFi.begin(ssid.c_str(), settings::wifiPass().c_str());
  lastAttemptMs = millis();
}

void enter(net::State next) {
  st = next;
  stateSince = millis();
}

void onConnected() {
  // Let the WiFi stack handle brief drops itself while we are on the network.
  WiFi.setAutoReconnect(true);
  // Keep the radio awake: in power-save it sleeps between beacons, and on the
  // kiln's weak link it misses enough of them that requests to the board are lost.
  WiFi.setSleep(false);
  lastDisconnectReason = 0;
  MDNS.end();
  if (MDNS.begin(settings::name().c_str())) MDNS.addService("http", "tcp", 80);
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  klog("[net] connected to \"%s\" (%d dBm), http://%s/ or http://%s.local/", WiFi.SSID().c_str(),
       WiFi.RSSI(), WiFi.localIP().toString().c_str(), settings::name().c_str());
  enter(net::State::Connected);
}

// Runs on the WiFi task. Logs why a connection or an attempt ended, once per
// distinct reason so that a long outage does not fill the log.
void onStaDisconnected(WiFiEvent_t, WiFiEventInfo_t info) {
  const uint8_t reason = info.wifi_sta_disconnected.reason;
  if (reason == lastDisconnectReason) return;
  lastDisconnectReason = reason;
  klog("[net] WiFi disconnected: %s",
       WiFi.disconnectReasonName(static_cast<wifi_err_reason_t>(reason)));
}

}  // namespace

namespace net {

void begin() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char suffix[5];
  snprintf(suffix, sizeof(suffix), "%02X%02X", mac[4], mac[5]);
  apName = String(AP_SSID_PREFIX) + suffix;

  WiFi.persistent(false);  // credentials live in our own NVS namespace
  WiFi.setHostname(settings::name().c_str());
  WiFi.onEvent(onStaDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

  // The setup AP is always up after a restart, whatever happens with the saved
  // WiFi, so a power cycle is a reliable way to reach the board.
  startAp();

  if (!settings::hasWifi()) {
    klog("[net] no saved WiFi");
    enter(State::Setup);
    return;
  }

  // Attempts are started by hand while offline: the stack's own reconnect loop
  // hops channels constantly, which knocks clients off the AP and blocks scans.
  WiFi.setAutoReconnect(false);
  startConnect();
  klog("[net] joining \"%s\"", settings::wifiSsid().c_str());
  enter(State::Connecting);
}

void loop() {
  if (apUp) dns.processNextRequest();
  if (st == State::Setup) return;

  const uint32_t now = millis();

  if (WiFi.status() == WL_CONNECTED) {
    if (st != State::Connected) {
      onConnected();
    } else if (apUp && now - stateSince >= AP_LINGER_MS && WiFi.softAPgetStationNum() == 0) {
      // Only after a long unbroken connection: on a marginal link that keeps
      // dropping, the AP stays available.
      stopAp();
    }
    return;
  }

  switch (st) {
    case State::Connected:
      klog("[net] WiFi lost");
      enter(State::Connecting);
      break;

    case State::Connecting:
      if (now - stateSince >= WIFI_CONNECT_TIMEOUT_MS) {
        klog("[net] WiFi not reachable, retrying every %lu s",
             static_cast<unsigned long>(WIFI_RETRY_INTERVAL_MS / 1000));
        WiFi.setAutoReconnect(false);
        WiFi.disconnect();
        startAp();
        lastAttemptMs = now;
        enter(State::Fallback);
      }
      break;

    case State::Fallback:
      // Leave the radio alone while someone is using the portal.
      if (now - lastAttemptMs >= WIFI_RETRY_INTERVAL_MS) {
        if (WiFi.softAPgetStationNum() == 0) {
          startConnect();
        } else {
          lastAttemptMs = now;
        }
      }
      break;

    case State::Setup:
      break;
  }
}

void testOutage() {
  if (!settings::hasWifi()) {
    klog("[net] outage test needs a saved WiFi network");
    return;
  }
  klog("[net] outage test: treating the WiFi as gone until restart");
  outageTest = true;
  WiFi.setAutoReconnect(false);
  WiFi.disconnect();
}

State state() { return st; }

const char* stateName() {
  switch (st) {
    case State::Setup: return "setup";
    case State::Connecting: return "connecting";
    case State::Connected: return "connected";
    case State::Fallback: return "fallback";
  }
  return "";
}

bool apActive() { return apUp; }
const String& apSsid() { return apName; }

}  // namespace net
