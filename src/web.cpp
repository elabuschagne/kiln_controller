#include "web.h"

#include <ESPAsyncWebServer.h>
#include <Update.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <time.h>

#include "config.h"
#include "console.h"
#include "control.h"
#include "dht.h"
#include "battery.h"
#include "fans.h"
#include "klog.h"
#include "mqtt.h"
#include "history.h"
#include "net.h"
#include "pages.h"
#include "params.h"
#include "sensors.h"
#include "settings.h"

namespace {

AsyncWebServer server(80);
volatile bool restartPending = false;
volatile uint32_t restartAt = 0;

const char* const JSON = "application/json";

void scheduleRestart(uint32_t delayMs) {
  restartAt = millis() + delayMs;
  restartPending = true;
}

String jsonEscape(const String& s) {
  String out;
  out.reserve(s.length() + 4);
  for (size_t i = 0; i < s.length(); i++) {
    const char c = s[i];
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if (static_cast<uint8_t>(c) < 0x20) {
      char buf[7];
      snprintf(buf, sizeof(buf), "\\u%04x", c);
      out += buf;
    } else {
      out += c;
    }
  }
  return out;
}

void handleStatus(AsyncWebServerRequest* request) {
  const bool up = WiFi.status() == WL_CONNECTED;
  String j = "{";
  j += "\"fw\":\"" FW_VERSION "\"";
  j += ",\"uptime\":" + String(static_cast<uint32_t>(esp_timer_get_time() / 1000000));
  j += ",\"heap\":" + String(ESP.getFreeHeap());
  j += ",\"wifi\":{";
  j += "\"state\":\"" + String(net::stateName()) + "\"";
  j += ",\"saved\":\"" + jsonEscape(settings::wifiSsid()) + "\"";
  j += ",\"ssid\":\"" + (up ? jsonEscape(WiFi.SSID()) : String()) + "\"";
  j += ",\"ip\":\"" + (up ? WiFi.localIP().toString() : String()) + "\"";
  j += ",\"rssi\":" + String(up ? WiFi.RSSI() : 0);
  j += ",\"hostname\":\"" + settings::name() + "\"";
  j += ",\"ap\":" + String(net::apActive() ? "true" : "false");
  j += ",\"apSsid\":\"" + jsonEscape(net::apSsid()) + "\"";
  j += ",\"apIp\":\"" + WiFi.softAPIP().toString() + "\"";
  j += "}";
  j += ",\"mqtt\":{\"state\":\"" + String(mqtt::stateName()) + "\"}";
  j += ",\"sensors\":{\"mode\":\"";
  j += sensors::mode() == sensors::Mode::Mux ? "mux" : "direct";
  j += "\",\"list\":[";
  for (uint8_t i = 0; i < sensors::count(); i++) {
    const sensors::Reading r = sensors::get(i);
    if (i) j += ',';
    if (r.ok) {
      j += "{\"ok\":true,\"t\":" + String(r.tempC, 1) + ",\"rh\":" + String(r.humidity, 1);
      j += "}";
    } else {
      j += "{\"ok\":false}";
    }
  }
  j += "]}";
  const sensors::Reading box = dht::get();
  j += box.ok ? ",\"box\":{\"ok\":true,\"t\":" + String(box.tempC, 1) + ",\"rh\":" + String(box.humidity, 1) + "}"
              : String(",\"box\":{\"ok\":false}");
  const battery::Reading bat = battery::get();
  j += bat.ok ? ",\"battery\":{\"ok\":true,\"v\":" + String(bat.volts, 2) + ",\"a\":" + String(bat.amps, 3) +
                    ",\"shuntMv\":" + String(bat.shuntMv, 4) +
                    ",\"ohms\":" + String(bat.ohms, 3) +
                    (isnan(bat.soc) ? String("") : ",\"soc\":" + String(bat.soc, 1)) +
                    ",\"restH\":" + String(bat.restHours, 2) + "}" : String(",\"battery\":{\"ok\":false}");
  j += ",\"fans\":{\"left\":";
  j += fans::isOn(fans::Bank::Left) ? "true" : "false";
  j += ",\"right\":";
  j += fans::isOn(fans::Bank::Right) ? "true" : "false";
  j += ",\"mix\":";
  j += fans::isOn(fans::Bank::Mix) ? "true" : "false";
  j += ",\"modes\":{\"left\":\"" + String(control::modeName(control::mode(fans::Bank::Left)));
  j += "\",\"right\":\"" + String(control::modeName(control::mode(fans::Bank::Right)));
  j += "\",\"mix\":\"" + String(control::modeName(control::mode(fans::Bank::Mix))) + "\"}";
  j += ",\"speed\":{\"left\":" + String(fans::speed(fans::Bank::Left)) + ",\"right\":" +
       String(fans::speed(fans::Bank::Right)) + ",\"mix\":" + String(fans::speed(fans::Bank::Mix)) + "}";
  j += "}";
  const control::Status c = control::status();
  j += ",\"control\":{\"auto\":";
  j += c.automatic ? "true" : "false";
  j += ",\"want\":";
  j += c.want ? "true" : "false";
  j += ",\"why\":\"" + String(c.why) + "\"";
  j += ",\"batteryCritical\":";
  j += c.batteryCritical ? "true" : "false";
  j += ",\"speedAuto\":";
  j += c.speedAuto ? "true" : "false";
  j += ",\"ventSpeed\":" + String(c.ventSpeed);
  j += ",\"mixSpeed\":" + String(c.mixSpeed);
  j += ",\"mixAuto\":";
  j += c.mixAutomatic ? "true" : "false";
  j += ",\"mixWant\":";
  j += c.mixWant ? "true" : "false";
  j += ",\"mixAlone\":";
  j += c.mixAlone ? "true" : "false";
  j += ",\"batteryLow\":";
  j += c.batteryLow ? "true" : "false";
  j += ",\"flush\":";
  j += c.flushing ? "true" : "false";
  j += ",\"heatDry\":";
  j += c.heatDrying ? "true" : "false";
  j += ",\"mildDry\":";
  j += c.mildDry ? "true" : "false";
  j += ",\"night\":{\"day\":";
  j += c.daytime ? "true" : "false";
  j += ",\"dayAh\":" + String(c.dayAh, 3);
  j += ",\"budget\":" + (isnan(c.nightBudget) ? String("null") : String(c.nightBudget, 3));
  j += ",\"used\":" + String(c.nightUsed, 3);
  j += ",\"allowed\":" + String(c.nightAllowed, 3);
  j += ",\"burst\":" + String(c.burstNeedAh, 3);
  j += ",\"fromDay\":" + String(c.budgetFromDay, 3);
  j += ",\"fromSoc\":" + String(c.budgetFromSoc, 3);
  j += ",\"socFloor\":" + String(params::get(params::NightSoc), 0);
  j += ",\"frac\":" + String(params::get(params::NightFrac), 2);
  j += ",\"hours\":" + String(params::get(params::NightH), 0) + "}";
  if (c.dewValid) {
    j += ",\"dew\":{\"risk\":";
    j += c.dewRisk ? "true" : "false";
    j += ",\"burst\":";
    j += c.dewBurst ? "true" : "false";
    j += ",\"dewPoint\":" + String(c.dewPoint, 1);
    j += ",\"surface\":" + String(c.surfaceC, 1);
    j += ",\"surfaceFrom\":\"" + String(c.surfaceFrom) + "\"}";
  }
  if (c.valid) {
    j += ",\"waterGap\":" + String(c.waterGap, 2);
    j += ",\"heatDt\":" + String(c.heatDt, 1);
    j += ",\"inletDew\":" + String(c.inletDew, 1);
    j += ",\"heatFrom\":\"";
    j += c.hotbox ? "hotbox" : "kiln";
    j += "\",\"gapFrom\":\"";
    j += c.gapFromHotbox ? "hotbox" : "outside";
    j += "\"";
  }
  j += "}}";
  request->send(200, JSON, j);
}

// Troubleshooting detail that the status page does not need.
void handleDiag(AsyncWebServerRequest* request) {
  const time_t now = time(nullptr);
  String j = "{";
  j += "\"fw\":\"" FW_VERSION "\"";
  j += ",\"built\":\"" __DATE__ " " __TIME__ "\"";
  j += ",\"resetReason\":\"" + String(resetReasonText()) + "\"";
  j += ",\"lastCrash\":\"" + lastCrash() + "\"";
  j += ",\"uptime\":" + String(static_cast<uint32_t>(esp_timer_get_time() / 1000000));
  j += ",\"clock\":" + String(now > 1700000000 ? static_cast<uint32_t>(now) : 0);
  j += ",\"heap\":{\"free\":" + String(ESP.getFreeHeap());
  j += ",\"lowest\":" + String(ESP.getMinFreeHeap());
  j += ",\"largestBlock\":" + String(ESP.getMaxAllocHeap()) + "}";
  j += ",\"flash\":{\"used\":" + String(LittleFS.usedBytes());
  j += ",\"total\":" + String(LittleFS.totalBytes()) + "}";
  j += ",\"wifi\":{\"state\":\"" + String(net::stateName()) + "\"";
  j += ",\"rssi\":" + String(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0);
  j += ",\"channel\":" + String(WiFi.channel());
  j += ",\"bssid\":\"" + WiFi.BSSIDstr() + "\"";
  j += ",\"mac\":\"" + WiFi.macAddress() + "\"";
  j += ",\"apClients\":" + String(net::apActive() ? WiFi.softAPgetStationNum() : 0) + "}";
  j += ",\"sensors\":{\"mode\":\"";
  j += sensors::mode() == sensors::Mode::Mux ? "mux" : "direct";
  j += "\",\"list\":[";
  for (uint8_t i = 0; i < sensors::count(); i++) {
    const sensors::Reading r = sensors::get(i);
    if (i) j += ',';
    j += "{\"ok\":" + String(r.ok ? "true" : "false");
    j += ",\"errors\":" + String(sensors::errors(i)) + "}";
  }
  j += "]}";
  j += ",\"dht\":{\"box\":{\"ok\":" + String(dht::get().ok ? "true" : "false");
  j += ",\"errors\":" + String(dht::errors()) + "}}";
  j += ",\"logNext\":" + String(logbuf::next());
  j += "}";
  request->send(200, JSON, j);
}

// AsyncResponseStream grows its buffer a little at a time, allocating a bigger
// copy on every write that does not fit. On a fragmented heap a large reply
// can then fail to allocate, which aborts the program (it crashed this way
// serving history). So the buffer is sized up front, and the request is
// refused while the heap cannot hold it.
constexpr size_t HEAP_RESERVE = 16 * 1024;
constexpr size_t LOG_REPLY_BYTES = 12 * 1024;    // 80 lines of up to 120 characters, numbered
constexpr size_t PARAMS_REPLY_BYTES = 8 * 1024;  // every parameter with its help text

AsyncResponseStream* beginStream(AsyncWebServerRequest* request, const char* type, size_t size) {
  if (ESP.getMaxAllocHeap() < size + HEAP_RESERVE) {
    request->send(503, JSON, "{\"error\":\"Low on memory, try again shortly.\"}");
    return nullptr;
  }
  return request->beginResponseStream(type, size);
}

void handleLog(AsyncWebServerRequest* request) {
  const uint32_t since =
      request->hasParam("since") ? strtoul(request->getParam("since")->value().c_str(), nullptr, 10) : 0;
  AsyncResponseStream* response = beginStream(request, "text/plain", LOG_REPLY_BYTES);
  if (!response) return;
  logbuf::write(*response, since);
  request->send(response);
}

// Queues a console command. Its output goes to the log; the reply says which
// log line to read from.
void handleCommand(AsyncWebServerRequest* request) {
  const bool inBody = request->hasParam("cmd", true);
  if (!inBody && !request->hasParam("cmd")) {
    request->send(400, JSON, "{\"error\":\"Missing cmd.\"}");
    return;
  }
  const uint32_t logFrom = logbuf::next();
  if (!console::submit(request->getParam("cmd", inBody)->value())) {
    request->send(503, JSON, "{\"error\":\"Command too long or queue full.\"}");
    return;
  }
  request->send(202, JSON, "{\"ok\":true,\"log\":" + String(logFrom) + "}");
}

// Scans run in the background: the page polls until it gets a 200.
void handleScan(AsyncWebServerRequest* request) {
  const int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) {
    request->send(202, JSON, "{\"scanning\":true}");
    return;
  }
  if (n < 0) {
    WiFi.scanNetworks(true);
    request->send(202, JSON, "{\"scanning\":true}");
    return;
  }
  String j = "{\"networks\":[";
  for (int i = 0; i < n; i++) {
    if (i) j += ',';
    j += "{\"ssid\":\"" + jsonEscape(WiFi.SSID(i)) + "\"";
    j += ",\"rssi\":" + String(WiFi.RSSI(i));
    j += ",\"open\":" + String(WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "true" : "false");
    j += '}';
  }
  j += "]}";
  WiFi.scanDelete();
  request->send(200, JSON, j);
}

void handleSaveWifi(AsyncWebServerRequest* request) {
  if (!request->hasParam("ssid", true)) {
    request->send(400, JSON, "{\"error\":\"Network name is required.\"}");
    return;
  }
  const String ssid = request->getParam("ssid", true)->value();
  const String pass =
      request->hasParam("pass", true) ? request->getParam("pass", true)->value() : String();

  if (ssid.length() == 0 || ssid.length() > 32) {
    request->send(400, JSON, "{\"error\":\"Network name must be 1 to 32 characters.\"}");
    return;
  }
  if (pass.length() != 0 && (pass.length() < 8 || pass.length() > 63)) {
    request->send(400, JSON,
                  "{\"error\":\"Password must be 8 to 63 characters, or empty for an open network.\"}");
    return;
  }

  settings::saveWifi(ssid, pass);
  klog("[web] WiFi saved for \"%s\", restarting", ssid.c_str());
  request->send(200, JSON, "{\"ok\":true}");
  scheduleRestart(1500);
}

void handleSaveName(AsyncWebServerRequest* request) {
  String name = request->hasParam("name", true) ? request->getParam("name", true)->value() : String();
  name.trim();
  name.toLowerCase();
  if (const char* error = settings::checkName(name)) {
    request->send(400, JSON, "{\"error\":\"" + String(error) + "\"}");
    return;
  }
  if (name == settings::name()) {
    request->send(200, JSON, "{\"ok\":true,\"restart\":false}");
    return;
  }
  settings::saveName(name);
  klog("[web] controller name set to \"%s\", restarting", name.c_str());
  request->send(200, JSON, "{\"ok\":true,\"restart\":true}");
  scheduleRestart(1500);
}

void handleHistory(AsyncWebServerRequest* request) {
  const String range = request->hasParam("range") ? request->getParam("range")->value() : "6h";
  if (!history::validRange(range)) {
    request->send(400, JSON, "{\"error\":\"Unknown range.\"}");
    return;
  }
  AsyncResponseStream* response = beginStream(request, JSON, history::jsonSize(range));
  if (!response) return;
  history::writeJson(range, *response);
  request->send(response);
}

void handleParams(AsyncWebServerRequest* request) {
  AsyncResponseStream* response = beginStream(request, JSON, PARAMS_REPLY_BYTES);
  if (!response) return;
  params::writeJson(*response);
  request->send(response);
}

// Firmware update over WiFi: the page (or curl) posts firmware.bin as a
// multipart upload. Chunks are written to the spare app partition as they
// arrive; the board only switches to the new firmware if the whole image
// was written and verified.
bool updateStarted = false;
String updateError;

void handleUpdateChunk(AsyncWebServerRequest* request, const String& filename, size_t index,
                       uint8_t* data, size_t len, bool final) {
  if (index == 0) {
    klog("[web] firmware upload: %s", filename.c_str());
    updateStarted = true;
    updateError = "";
    if (Update.isRunning()) Update.abort();  // left over from an interrupted upload
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) updateError = Update.errorString();
  }
  if (updateError.length()) return;
  if (Update.write(data, len) != len) {
    updateError = Update.errorString();
    Update.abort();
  } else if (final && !Update.end(true)) {
    updateError = Update.errorString();
  }
}

void handleUpdateDone(AsyncWebServerRequest* request) {
  if (!updateStarted) {
    request->send(400, JSON, "{\"error\":\"No firmware file received.\"}");
    return;
  }
  updateStarted = false;
  if (updateError.length()) {
    klog("[web] firmware update failed: %s", updateError.c_str());
    request->send(500, JSON, "{\"error\":\"" + jsonEscape(updateError) + "\"}");
    return;
  }
  klog("[web] firmware updated, restarting");
  request->send(200, JSON, "{\"ok\":true}");
  scheduleRestart(1500);
}

// Topic segments: no wildcards, spaces or empty levels.
bool validTopic(const String& t) {
  if (t.isEmpty() || t.length() > 64 || t.startsWith("/") || t.endsWith("/") || t.indexOf("//") >= 0) return false;
  for (char c : t) {
    if (c == '#' || c == '+' || c == ' ' || static_cast<uint8_t>(c) < 0x21) return false;
  }
  return true;
}

void handleSaveMqtt(AsyncWebServerRequest* request) {
  auto field = [request](const char* name) {
    return request->hasParam(name, true) ? request->getParam(name, true)->value() : String();
  };
  mqtt::Config next = mqtt::config();
  next.enabled = field("enabled") == "1";
  next.host = field("host");
  next.host.trim();
  const long port = field("port").isEmpty() ? 1883 : field("port").toInt();
  next.user = field("user");
  const String pass = field("pass");
  // A blank password keeps the saved one, so the page never needs to know it.
  if (next.user.isEmpty()) {
    next.pass = "";
  } else if (pass.length()) {
    next.pass = pass;
  }
  next.base = field("base");
  next.base.trim();
  if (next.base.isEmpty()) next.base = settings::name();
  next.prefix = field("prefix");
  next.prefix.trim();
  if (next.prefix.isEmpty()) next.prefix = "homeassistant";

  const char* error = nullptr;
  if (next.enabled && next.host.isEmpty()) error = "Enter the broker address.";
  else if (next.host.length() > 64) error = "Broker address is too long.";
  else if (port < 1 || port > 65535) error = "Port must be between 1 and 65535.";
  else if (next.user.length() > 64 || next.pass.length() > 64) error = "User name or password is too long.";
  else if (!validTopic(next.base)) error = "Base topic may not contain spaces, # or +, or start or end with /.";
  else if (!validTopic(next.prefix)) error = "Discovery prefix may not contain spaces, # or +, or start or end with /.";
  if (error) {
    request->send(400, JSON, String("{\"error\":\"") + error + "\"}");
    return;
  }
  next.port = static_cast<uint16_t>(port);
  mqtt::save(next);
  klog("[web] MQTT settings saved (%s)", next.enabled ? "on" : "off");
  request->send(200, JSON, "{\"ok\":true}");
}

void handleNotFound(AsyncWebServerRequest* request) {
  // Anything unknown that arrives over the setup AP is a phone or laptop
  // probing for internet access; sending it to the portal makes the
  // "sign in to network" prompt appear.
  if (net::apActive() && request->client()->localIP() == WiFi.softAPIP()) {
    request->redirect("http://" + WiFi.softAPIP().toString() + "/wifi");
    return;
  }
  request->send(404, "text/plain", "Not found");
}

// Pages and the stylesheet change with every firmware update, so browsers
// must check for a new copy each time rather than reuse a cached one.
void sendPage(AsyncWebServerRequest* request, const char* type, const char* body) {
  AsyncWebServerResponse* response = request->beginResponse(200, type, body);
  response->addHeader("Cache-Control", "no-cache");
  request->send(response);
}

}  // namespace

namespace web {

void begin() {
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) { sendPage(request, "text/html", STATUS_HTML); });
  server.on("/wifi", HTTP_GET, [](AsyncWebServerRequest* request) { sendPage(request, "text/html", WIFI_HTML); });
  server.on("/mqtt", HTTP_GET, [](AsyncWebServerRequest* request) { sendPage(request, "text/html", MQTT_HTML); });
  server.on("/style.css", HTTP_GET, [](AsyncWebServerRequest* request) { sendPage(request, "text/css", STYLE_CSS); });
  server.on("/theme.js", HTTP_GET, [](AsyncWebServerRequest* request) { sendPage(request, "text/javascript", THEME_JS); });

  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/diag", HTTP_GET, handleDiag);
  server.on("/api/log", HTTP_GET, handleLog);
  server.on("/api/saved-log", HTTP_GET, [](AsyncWebServerRequest* request) {
    const char* path = request->hasParam("old") ? logbuf::SAVED_OLD_PATH : logbuf::SAVED_PATH;
    if (!LittleFS.exists(path)) {
      request->send(200, "text/plain", "");
      return;
    }
    request->send(LittleFS, path, "text/plain");
  });
  server.on("/api/cmd", HTTP_POST, handleCommand);
  server.on("/api/history", HTTP_GET, handleHistory);
  server.on("/api/params", HTTP_GET, handleParams);
  server.on("/api/update", HTTP_POST, handleUpdateDone, handleUpdateChunk);
  server.on("/api/scan", HTTP_GET, handleScan);
  server.on("/api/wifi", HTTP_POST, handleSaveWifi);
  server.on("/api/name", HTTP_GET, [](AsyncWebServerRequest* request) {
    request->send(200, JSON, "{\"name\":\"" + settings::name() + "\",\"default\":" +
                                 (settings::isDefaultName() ? "true" : "false") + "}");
  });
  server.on("/api/name", HTTP_POST, handleSaveName);
  server.on("/api/mqtt", HTTP_GET, [](AsyncWebServerRequest* request) {
    request->send(200, JSON, mqtt::statusJson());
  });
  server.on("/api/mqtt", HTTP_POST, handleSaveMqtt);
  server.on("/api/reboot", HTTP_POST, [](AsyncWebServerRequest* request) {
    request->send(200, JSON, "{\"ok\":true}");
    scheduleRestart(1000);
  });
  server.on("/api/reset", HTTP_POST, [](AsyncWebServerRequest* request) {
    settings::clearWifi();
    klog("[web] WiFi forgotten, restarting");
    request->send(200, JSON, "{\"ok\":true}");
    scheduleRestart(1000);
  });

  server.onNotFound(handleNotFound);
  server.begin();
}

bool restartDue() {
  return restartPending && static_cast<int32_t>(millis() - restartAt) >= 0;
}

}  // namespace web
