#include "mqtt.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <esp_timer.h>

#include "battery.h"
#include "config.h"
#include "control.h"
#include "dht.h"
#include "fans.h"
#include "klog.h"
#include "net.h"
#include "params.h"
#include "settings.h"
#include "sensors.h"

namespace {

enum class State { Off, Waiting, Connecting, Connected, Error };

constexpr uint32_t RETRY_MS = 30000;
constexpr uint16_t BUFFER_SIZE = 2048;  // the state message is close to 1 kB; discovery messages a few hundred bytes
const char* const ROLES[] = {"outside", "kiln", "hotbox"};
const char* const ROLE_NAMES[] = {"Outside", "Kiln", "Hotbox"};

Preferences prefs;
SemaphoreHandle_t lock = nullptr;
mqtt::Config cfg;        // guarded by lock
bool changed = false;    // guarded by lock: settings were saved, reconnect

mqtt::Config active;     // main loop only: the settings in use
WiFiClient tcp;
PubSubClient client(tcp);
State st = State::Off;
String detail;           // human-readable reason for Error, guarded by lock
uint32_t lastAttemptMs = 0;
uint32_t lastPublishMs = 0;
uint32_t published = 0;
uint8_t publishedSensors = 0;  // sensors whose entities were announced
String node;             // "kiln_xxxxxx", from the MAC address
String fanSignature;     // last published fan state, to publish changes at once
bool discoveryDue = false;
bool publishDue = false;      // a command from Home Assistant changed something
String paramsSignature;       // last published parameter values
uint32_t lastParamsCheckMs = 0;
constexpr uint32_t PARAMS_CHECK_MS = 2000;

// Controls Home Assistant gets. Switches are 0/1 parameters; numbers are
// tuning parameters, shown as boxes in the device's Configuration section.
struct Control {
  params::Id id;
  const char* label;
  float step;
  const char* icon;
};
const Control SWITCHES[] = {
    {params::FanAuto, "Automatic fan control", 1, "mdi:fan-auto"},
    {params::MixAuto, "Automatic mixing fans", 1, "mdi:fan-chevron-down"},
    {params::DewRelief, "Condensation relief", 1, "mdi:water-off"},
    {params::SpdAuto, "Automatic fan speed", 1, "mdi:speedometer"},
};
const Control NUMBERS[] = {
    {params::FanOnGap, "Water gap to start", 0.1f, "mdi:water-plus"},
    {params::FanOffGap, "Water gap to stop", 0.1f, "mdi:water-minus"},
    {params::HotOnDt, "Hotbox lead to start", 0.5f, "mdi:thermometer-chevron-up"},
    {params::HotOffDt, "Hotbox lead to stop", 0.5f, "mdi:thermometer-chevron-down"},
    {params::HotOffBatDt, "Hotbox lead to stop on battery", 0.5f, "mdi:battery-arrow-down-outline"},
    {params::HeatDryDt, "Strong heat lead", 0.5f, "mdi:white-balance-sunny"},
    {params::HeatDrySpare, "Strong heat dew spare", 0.5f, "mdi:water-thermometer-outline"},
    {params::OutCloseDt, "Mild dry air: outside at most this colder", 0.5f, "mdi:weather-windy"},
    {params::HotMax, "Hotbox limit", 1, "mdi:thermometer-alert"},
    {params::SpdV, "Battery voltage for full speed", 0.05f, "mdi:battery-charging-high"},
    {params::SpdBat, "Fan speed on battery", 5, "mdi:speedometer-medium"},
    {params::SpdMin, "Fan speed at cutoff", 5, "mdi:speedometer-slow"},
    {params::MixSpdV, "Mixing fans target voltage", 0.05f, "mdi:battery-charging-high"},
    {params::MixSpdMin, "Mixing fans lowest speed", 5, "mdi:speedometer-slow"},
    {params::NightFrac, "Night budget share of the day's charge", 0.05f, "mdi:weather-night"},
    {params::NightH, "Night budget spread over", 1, "mdi:clock-time-eight-outline"},
    {params::NightSoc, "Night budget floor", 5, "mdi:battery-heart-variant"},
    {params::SpdKp, "Vent fans speed P gain", 1, "mdi:tune-variant"},
    {params::SpdKi, "Vent fans speed I gain", 0.05f, "mdi:tune-variant"},
    {params::MixKp, "Mixing fans speed P gain", 1, "mdi:tune-variant"},
    {params::MixKi, "Mixing fans speed I gain", 0.05f, "mdi:tune-variant"},
    {params::MixRamp, "Mixing fans speed-up rate", 0.05f, "mdi:chart-line-variant"},
    {params::MixRest, "Mixing fans rest after battery stop", 60, "mdi:timer-pause-outline"},
    {params::WifiSleep, "WiFi power save", 1, "mdi:wifi-cog"},
    {params::CpuMhz, "Processor clock", 80, "mdi:cpu-32-bit"},
    {params::BatAh, "Battery capacity", 0.5f, "mdi:battery-high"},
    {params::BatEff, "Battery charge efficiency", 0.01f, "mdi:battery-sync-outline"},
    {params::NightRadio, "Night radio schedule", 1, "mdi:wifi-off"},
    {params::NightFromH, "Night radio from (hour)", 1, "mdi:clock-start"},
    {params::NightToH, "Night radio until (hour)", 1, "mdi:clock-end"},
    {params::RadioOffMin, "Night radio off time", 5, "mdi:timer-outline"},
    {params::RadioSoc, "Night radio below charge", 5, "mdi:battery-50"},
    {params::FanMinRun, "Minimum run time", 60, "mdi:timer-play-outline"},
    {params::FanMinRest, "Minimum rest time", 60, "mdi:timer-pause-outline"},
    {params::DewMargin, "Condensation margin", 0.5f, "mdi:water-thermometer"},
    {params::DewRun, "Condensation burst length", 60, "mdi:timer-play-outline"},
    {params::DewRest, "Condensation pause", 60, "mdi:timer-pause-outline"},
    {params::DewDayA, "Daytime burst needs panel current", 0.05f, "mdi:solar-power"},
    {params::DewNight, "Condensation bursts at night", 1, "mdi:weather-night"},
    {params::BatCutV, "Battery cutoff", 0.05f, "mdi:battery-alert-variant-outline"},
    {params::BatResumeV, "Battery resume", 0.05f, "mdi:battery-arrow-up-outline"},
    {params::BatHardV, "Battery absolute limit", 0.05f, "mdi:battery-off-outline"},
    {params::MixOnV, "Mixing fans start voltage", 0.05f, "mdi:battery-charging-high"},
    {params::MixOffV, "Mixing fans stop voltage", 0.05f, "mdi:battery-arrow-down"},
};
const char* const MODE_KEYS[] = {"mode_left", "mode_right", "mode_mix"};
const char* const MODE_NAMES[] = {"Vent fans left mode", "Vent fans right mode", "Mixing fans mode"};
const fans::Bank MODE_BANKS[] = {fans::Bank::Left, fans::Bank::Right, fans::Bank::Mix};
const char* const SPEED_KEYS[] = {"speed_left", "speed_right", "speed_mix"};

const char* modeLabel(control::Mode m) {
  return m == control::Mode::On ? "On" : m == control::Mode::Off ? "Off" : "Auto";
}

// Home Assistant's spelling of the parameter units.
const char* haUnit(const char* unit) {
  if (!strcmp(unit, "C")) return "°C";
  if (!strcmp(unit, "g/m3")) return "g/m³";
  return unit;
}

String escape(const String& in) {
  String out;
  for (char c : in) {
    if (c == '"' || c == '\\') out += '\\';
    if (static_cast<uint8_t>(c) >= 0x20) out += c;
  }
  return out;
}

void setState(State next, const String& why = String()) {
  xSemaphoreTake(lock, portMAX_DELAY);
  st = next;
  detail = why;
  xSemaphoreGive(lock);
}

const char* connectError(int code) {
  switch (code) {
    case MQTT_CONNECTION_TIMEOUT: return "broker did not answer in time";
    case MQTT_CONNECTION_LOST: return "connection lost";
    case MQTT_CONNECT_FAILED: return "could not reach the broker (check address and port)";
    case MQTT_DISCONNECTED: return "disconnected";
    case MQTT_CONNECT_BAD_PROTOCOL: return "broker refused the protocol version";
    case MQTT_CONNECT_BAD_CLIENT_ID: return "broker refused the client id";
    case MQTT_CONNECT_UNAVAILABLE: return "broker unavailable";
    case MQTT_CONNECT_BAD_CREDENTIALS: return "wrong user name or password";
    case MQTT_CONNECT_UNAUTHORIZED: return "not authorised";
  }
  return "unknown error";
}

String topic(const char* leaf) { return active.base + "/" + leaf; }

String json(float v, uint8_t decimals) { return isnan(v) ? String("null") : String(v, static_cast<unsigned>(decimals)); }

// --- Home Assistant discovery ----------------------------------------------

String deviceJson() {
  const String name = settings::isDefaultName() ? String("Kiln Controller") : "Kiln Controller " + settings::name();
  return "{\"identifiers\":[\"" + node + "\"],\"name\":\"" + name + "\",\"manufacturer\":\"DIY\","
         "\"model\":\"ESP32 kiln controller\",\"sw_version\":\"" FW_VERSION "\","
         "\"configuration_url\":\"http://" + WiFi.localIP().toString() + "/\"}";
}

void announce(const char* component, const String& id, const String& name, const String& extra,
              const char* stateLeaf = "state") {
  const String t = active.prefix + "/" + component + "/" + node + "/" + id + "/config";
  String p = "{\"name\":\"" + name + "\",\"unique_id\":\"" + node + "_" + id + "\"";
  p += ",\"state_topic\":\"" + topic(stateLeaf) + "\"";
  p += ",\"availability_topic\":\"" + topic("status") + "\"";
  p += ",\"value_template\":\"{{ value_json." + id + " }}\"";
  p += extra;
  p += ",\"device\":" + deviceJson() + "}";
  client.publish(t.c_str(), p.c_str(), true);
}

void remove(const char* component, const String& id) {
  const String t = active.prefix + "/" + component + "/" + node + "/" + id + "/config";
  client.publish(t.c_str(), "", true);
}

void announceAll() {
  const char* measurement = ",\"state_class\":\"measurement\"";
  const uint8_t n = sensors::count();
  for (uint8_t i = 0; i < sensors::MAX_SENSORS; i++) {
    const String role = ROLES[i];
    const String name = ROLE_NAMES[i];
    if (i < n) {
      announce("sensor", role + "_temperature", name + " temperature",
               String(",\"device_class\":\"temperature\",\"unit_of_measurement\":\"°C\"") + measurement);
      announce("sensor", role + "_humidity", name + " humidity",
               String(",\"device_class\":\"humidity\",\"unit_of_measurement\":\"%\"") + measurement);
      announce("sensor", role + "_water", name + " water content",
               String(",\"unit_of_measurement\":\"g/m³\",\"icon\":\"mdi:water\",\"suggested_display_precision\":1") +
                   measurement);
    } else {
      remove("sensor", role + "_temperature");
      remove("sensor", role + "_humidity");
      remove("sensor", role + "_water");
    }
  }
  publishedSensors = n;

  announce("sensor", "box_temperature", "Electronics box temperature",
           String(",\"device_class\":\"temperature\",\"unit_of_measurement\":\"°C\"") + measurement);
  announce("sensor", "box_humidity", "Electronics box humidity",
           String(",\"device_class\":\"humidity\",\"unit_of_measurement\":\"%\"") + measurement);

  announce("sensor", "battery_voltage", "Battery voltage",
           String(",\"device_class\":\"voltage\",\"unit_of_measurement\":\"V\",\"suggested_display_precision\":2") +
               measurement);
  announce("sensor", "battery_resistance", "Battery path resistance",
           String(",\"unit_of_measurement\":\"mΩ\",\"icon\":\"mdi:omega\",\"suggested_display_precision\":0") +
               measurement);
  announce("sensor", "battery_charge", "Battery charge (estimate)",
           String(",\"device_class\":\"battery\",\"unit_of_measurement\":\"%\",\"suggested_display_precision\":0") +
               measurement);
  announce("sensor", "battery_current", "Battery current",
           String(",\"device_class\":\"current\",\"unit_of_measurement\":\"A\",\"suggested_display_precision\":2") +
               measurement);

  const char* running = ",\"device_class\":\"running\"";
  announce("binary_sensor", "fan_left", "Vent fans left", running);
  announce("binary_sensor", "fan_right", "Vent fans right", running);
  announce("binary_sensor", "fan_mix", "Mixing fans", running);
  // Speeds the fans run at right now: 0 while off.
  const String speed = String(",\"unit_of_measurement\":\"%\",\"icon\":\"mdi:fan\"") + measurement;
  announce("sensor", "speed_left", "Vent fans left speed", speed);
  announce("sensor", "speed_right", "Vent fans right speed", speed);
  announce("sensor", "speed_mix", "Mixing fans speed", speed);
  announce("binary_sensor", "vent_wanted", "Venting wanted", ",\"icon\":\"mdi:fan-auto\"");
  // Replaced by the switch of the same name below.
  remove("binary_sensor", "fan_auto");
  announce("binary_sensor", "battery_low", "Battery low", ",\"device_class\":\"battery\"");
  announce("binary_sensor", "battery_critical", "Battery critical", ",\"device_class\":\"problem\"");
  announce("binary_sensor", "condensation_risk", "Condensation likely", ",\"device_class\":\"moisture\"");
  announce("binary_sensor", "condensation_burst", "Condensation vent burst", running);
  // Nightly budget: the day's net charge, and tonight's budget, use and pace.
  // The budget and pace are unknown by day and before the first dusk.
  const String ah = String(",\"unit_of_measurement\":\"Ah\",\"suggested_display_precision\":2") + measurement;
  announce("binary_sensor", "daytime", "Daytime (panel charging)", ",\"icon\":\"mdi:weather-sunny\"");
  announce("sensor", "day_charge", "Charge put in today", ah + ",\"icon\":\"mdi:solar-power\"");
  announce("sensor", "night_budget", "Night budget", ah + ",\"icon\":\"mdi:weather-night\"");
  announce("sensor", "night_used", "Night budget used", ah + ",\"icon\":\"mdi:battery-arrow-down\"");
  announce("sensor", "night_allowed", "Night budget due so far", ah + ",\"icon\":\"mdi:clock-outline\"");
  announce("sensor", "kiln_dew_point", "Kiln dew point",
           String(",\"device_class\":\"temperature\",\"unit_of_measurement\":\"°C\",\"suggested_display_precision\":1") +
               measurement);
  announce("sensor", "surface_margin", "Coldest surface above dew point",
           String(",\"unit_of_measurement\":\"°C\",\"icon\":\"mdi:water-thermometer\",\"suggested_display_precision\":1") +
               measurement);
  announce("sensor", "water_gap", "Water gap",
           String(",\"unit_of_measurement\":\"g/m³\",\"icon\":\"mdi:water-percent\",\"suggested_display_precision\":1") +
               measurement);
  announce("sensor", "heat_dt", "Heat difference",
           String(",\"unit_of_measurement\":\"°C\",\"icon\":\"mdi:thermometer-chevron-up\",\"suggested_display_precision\":1") +
               measurement);
  announce("sensor", "reason", "Fan decision", ",\"icon\":\"mdi:information-outline\"");
  announce("sensor", "rssi", "WiFi signal",
           String(",\"device_class\":\"signal_strength\",\"unit_of_measurement\":\"dBm\",\"entity_category\":\"diagnostic\"") +
               measurement);
  announce("sensor", "firmware", "Firmware version", ",\"icon\":\"mdi:chip\",\"entity_category\":\"diagnostic\"");
  announce("sensor", "uptime", "Uptime",
           ",\"device_class\":\"duration\",\"unit_of_measurement\":\"s\",\"entity_category\":\"diagnostic\"");

  // Controls. Commands arrive on <base>/set/<key>.
  for (uint8_t i = 0; i < 3; i++) {
    announce("select", MODE_KEYS[i], MODE_NAMES[i],
             ",\"command_topic\":\"" + topic("set/") + MODE_KEYS[i] +
                 "\",\"options\":[\"Auto\",\"On\",\"Off\"],\"icon\":\"mdi:fan\"");
  }
  for (const Control& c : SWITCHES) {
    const String key = params::name(c.id);
    announce("switch", key, c.label,
             ",\"command_topic\":\"" + topic("set/") + key +
                 "\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\",\"state_on\":\"ON\",\"state_off\":\"OFF\"," +
                 "\"icon\":\"" + c.icon + "\"",
             "params");
  }
  for (const Control& c : NUMBERS) {
    const String key = params::name(c.id);
    announce("number", key, c.label,
             ",\"command_topic\":\"" + topic("set/") + key + "\",\"min\":" + String(params::minOf(c.id), 2) +
                 ",\"max\":" + String(params::maxOf(c.id), 2) + ",\"step\":" + String(c.step, 2) +
                 ",\"mode\":\"box\",\"unit_of_measurement\":\"" + haUnit(params::unit(c.id)) +
                 "\",\"entity_category\":\"config\",\"icon\":\"" + c.icon + "\"",
             "params");
  }
}

// Switch states as ON/OFF, numbers as plain values.
String paramsJson() {
  String p = "{";
  for (const Control& c : SWITCHES) {
    p += "\"" + String(params::name(c.id)) + "\":\"" + (params::get(c.id) >= 0.5f ? "ON" : "OFF") + "\",";
  }
  for (const Control& c : NUMBERS) p += "\"" + String(params::name(c.id)) + "\":" + String(params::get(c.id), 2) + ",";
  p.setCharAt(p.length() - 1, '}');
  return p;
}

void publishParams() {
  paramsSignature = paramsJson();
  client.publish(topic("params").c_str(), paramsSignature.c_str(), true);
}

// --- State ------------------------------------------------------------------

const char* onOff(bool on) { return on ? "\"ON\"" : "\"OFF\""; }

String fanState() {
  const control::Status c = control::status();
  String sig = String(fans::isOn(fans::Bank::Left)) + fans::isOn(fans::Bank::Right) + fans::isOn(fans::Bank::Mix) +
               c.want + c.automatic + c.batteryLow + c.batteryCritical + c.dewRisk + c.dewBurst;
  for (fans::Bank b : MODE_BANKS) {
    sig += static_cast<int>(control::mode(b));
    sig += "," + String(fans::isOn(b) ? fans::speed(b) : 0);  // the speed loop steps at most every 5 s
  }
  return sig;
}

void publishState() {
  const control::Status c = control::status();
  String p = "{";
  for (uint8_t i = 0; i < sensors::MAX_SENSORS; i++) {
    const sensors::Reading r = i < sensors::count() ? sensors::get(i) : sensors::Reading();
    const String role = ROLES[i];
    const float t = r.ok ? r.tempC : NAN;
    const float h = r.ok ? r.humidity : NAN;
    const float w = r.ok ? control::waterContent(r.tempC, r.humidity) : NAN;
    p += "\"" + role + "_temperature\":" + json(t, 2) + ",";
    p += "\"" + role + "_humidity\":" + json(h, 2) + ",";
    p += "\"" + role + "_water\":" + json(w, 2) + ",";
  }
  const sensors::Reading box = dht::get();
  p += "\"box_temperature\":" + json(box.ok ? box.tempC : NAN, 1) + ",";
  p += "\"box_humidity\":" + json(box.ok ? box.humidity : NAN, 1) + ",";
  const battery::Reading bat = battery::get();
  p += "\"battery_voltage\":" + json(bat.ok ? bat.volts : NAN, 3) + ",";
  p += "\"battery_current\":" + json(bat.ok ? bat.amps : NAN, 3) + ",";
  p += "\"battery_charge\":" + json(bat.soc, 1) + ",";
  p += "\"battery_resistance\":" + json(bat.ok && bat.ohms > 0 ? bat.ohms * 1000 : NAN, 0) + ",";
  p += "\"fan_left\":" + String(onOff(fans::isOn(fans::Bank::Left)));
  p += ",\"fan_right\":" + String(onOff(fans::isOn(fans::Bank::Right)));
  p += ",\"fan_mix\":" + String(onOff(fans::isOn(fans::Bank::Mix)));
  for (uint8_t i = 0; i < 3; i++) {
    const fans::Bank b = MODE_BANKS[i];
    p += ",\"" + String(SPEED_KEYS[i]) + "\":" + String(fans::isOn(b) ? fans::speed(b) : 0);
  }
  p += ",\"vent_wanted\":" + String(onOff(c.want));
  p += ",\"fan_auto\":" + String(onOff(c.automatic));
  for (uint8_t i = 0; i < 3; i++) {
    p += ",\"" + String(MODE_KEYS[i]) + "\":\"" + modeLabel(control::mode(MODE_BANKS[i])) + "\"";
  }
  p += ",\"battery_low\":" + String(onOff(c.batteryLow));
  p += ",\"battery_critical\":" + String(onOff(c.batteryCritical));
  p += ",\"condensation_risk\":" + String(onOff(c.dewRisk));
  p += ",\"condensation_burst\":" + String(onOff(c.dewBurst));
  p += ",\"kiln_dew_point\":" + json(c.dewValid ? c.dewPoint : NAN, 2);
  p += ",\"daytime\":" + String(onOff(c.daytime));
  p += ",\"day_charge\":" + json(c.dayAh, 3);
  p += ",\"night_budget\":" + json(c.nightBudget, 3);
  const bool budget = !isnan(c.nightBudget);
  p += ",\"night_used\":" + json(budget ? c.nightUsed : NAN, 3);
  p += ",\"night_allowed\":" + json(budget ? c.nightAllowed : NAN, 3);
  p += ",\"surface_margin\":" + json(c.dewValid ? c.surfaceC - c.dewPoint : NAN, 2);
  p += ",\"water_gap\":" + json(c.valid ? c.waterGap : NAN, 2);
  p += ",\"heat_dt\":" + json(c.valid ? c.heatDt : NAN, 2);
  p += ",\"reason\":\"" + escape(c.why) + "\"";
  p += ",\"rssi\":" + String(WiFi.RSSI());
  p += ",\"firmware\":\"" FW_VERSION "\"";
  p += ",\"uptime\":" + String(static_cast<uint32_t>(esp_timer_get_time() / 1000000));
  p += "}";
  if (client.publish(topic("state").c_str(), p.c_str(), true)) published++;
  fanSignature = fanState();
  lastPublishMs = millis();
}

// Home Assistant announces itself on <prefix>/status after it restarts;
// sending discovery again then brings the entities back without a retained
// copy.
//
// Commands from Home Assistant arrive on <base>/set/<key>: a fan mode (Auto,
// On, Off) or a parameter from SWITCHES (ON/OFF) or NUMBERS (a value). Only
// those keys are accepted. This runs in the main loop (client.loop()).
void onCommand(const String& key, const String& value) {
  for (uint8_t i = 0; i < 3; i++) {
    if (key != MODE_KEYS[i]) continue;
    control::Mode m;
    if (value.equalsIgnoreCase("on")) {
      m = control::Mode::On;
    } else if (value.equalsIgnoreCase("off")) {
      m = control::Mode::Off;
    } else if (value.equalsIgnoreCase("auto")) {
      m = control::Mode::Auto;
    } else {
      klog("[mqtt] ignored %s: \"%s\"", key.c_str(), value.c_str());
      return;
    }
    klog("[mqtt] Home Assistant: %s %s", MODE_NAMES[i], modeLabel(m));
    control::setMode(MODE_BANKS[i], m);
    publishDue = true;
    return;
  }
  for (const Control& c : SWITCHES) {
    if (key != params::name(c.id)) continue;
    klog("[mqtt] Home Assistant: %s %s", c.label, value.c_str());
    params::set(key, value.equalsIgnoreCase("ON") ? "1" : value.equalsIgnoreCase("OFF") ? "0" : value);
    publishDue = true;
    return;
  }
  for (const Control& c : NUMBERS) {
    if (key != params::name(c.id)) continue;
    klog("[mqtt] Home Assistant: %s %s", c.label, value.c_str());
    params::set(key, value);
    publishDue = true;
    return;
  }
  klog("[mqtt] ignored unknown command %s", key.c_str());
}

void onMessage(char* t, uint8_t* payload, unsigned int length) {
  const String name(t);
  if (name == active.prefix + "/status" && length == 6 && memcmp(payload, "online", 6) == 0) {
    discoveryDue = true;
    return;
  }
  const String setPrefix = topic("set/");
  if (name.startsWith(setPrefix) && length <= 32) {
    String value;
    for (unsigned int i = 0; i < length; i++) value += static_cast<char>(payload[i]);
    value.trim();
    onCommand(name.substring(setPrefix.length()), value);
  }
}

// --- Connection ---------------------------------------------------------------

bool resolve(IPAddress& ip) {
  if (ip.fromString(active.host)) return true;
  if (active.host.endsWith(".local")) {
    ip = MDNS.queryHost(active.host.substring(0, active.host.length() - 6), 2000);
    return ip != IPAddress();
  }
  return WiFi.hostByName(active.host.c_str(), ip) == 1;
}

void connect() {
  lastAttemptMs = millis();
  setState(State::Connecting);
  IPAddress ip;
  if (!resolve(ip)) {
    setState(State::Error, "could not find " + active.host);
    klog("[mqtt] could not resolve %s", active.host.c_str());
    return;
  }
  client.setServer(ip, active.port);
  const String id = "kiln-" + node.substring(5);
  const bool auth = active.user.length() > 0;
  const bool ok = client.connect(id.c_str(), auth ? active.user.c_str() : nullptr, auth ? active.pass.c_str() : nullptr,
                                 topic("status").c_str(), 0, true, "offline");
  if (!ok) {
    const char* why = connectError(client.state());
    setState(State::Error, why);
    klog("[mqtt] connecting to %s:%u failed: %s", active.host.c_str(), active.port, why);
    return;
  }
  setState(State::Connected);
  klog("[mqtt] connected to %s:%u", active.host.c_str(), active.port);
  client.publish(topic("status").c_str(), "online", true);
  client.subscribe((active.prefix + "/status").c_str());
  client.subscribe(topic("set/+").c_str());
  announceAll();
  publishState();
  publishParams();
}

}  // namespace

namespace mqtt {

void begin() {
  lock = xSemaphoreCreateMutex();
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char buf[16];
  snprintf(buf, sizeof(buf), "kiln_%02x%02x%02x", mac[3], mac[4], mac[5]);
  node = buf;

  prefs.begin("kilnmqtt", false);
  if (prefs.isKey("enabled")) cfg.enabled = prefs.getBool("enabled", false);
  if (prefs.isKey("host")) cfg.host = prefs.getString("host", "");
  if (prefs.isKey("port")) cfg.port = prefs.getUShort("port", 1883);
  if (prefs.isKey("user")) cfg.user = prefs.getString("user", "");
  if (prefs.isKey("pass")) cfg.pass = prefs.getString("pass", "");
  cfg.base = settings::name();
  if (prefs.isKey("base")) cfg.base = prefs.getString("base", cfg.base);
  if (prefs.isKey("prefix")) cfg.prefix = prefs.getString("prefix", "homeassistant");
  active = cfg;

  client.setBufferSize(BUFFER_SIZE);
  client.setCallback(onMessage);
  // A broker on the LAN answers in milliseconds. Short timeouts keep a dead
  // broker from stalling the main loop for long on each retry.
  client.setSocketTimeout(3);
  tcp.setTimeout(2);
}

void loop() {
  // Pick up saved settings.
  xSemaphoreTake(lock, portMAX_DELAY);
  const bool reload = changed;
  if (reload) {
    active = cfg;
    changed = false;
  }
  xSemaphoreGive(lock);
  if (reload) {
    if (client.connected()) {
      client.publish(topic("status").c_str(), "offline", true);
      client.disconnect();
    }
    lastAttemptMs = 0;
    klog("[mqtt] settings changed");
  }

  if (!active.enabled || active.host.isEmpty()) {
    if (client.connected()) client.disconnect();
    if (st != State::Off) setState(State::Off);
    return;
  }
  if (net::state() != net::State::Connected) {
    if (net::state() == net::State::RadioOff && client.connected()) {
      // Night radio schedule: fresh readings, then a clean disconnect, so Home
      // Assistant keeps the last values instead of marking the kiln unavailable.
      publishState();
      client.disconnect();
    }
    if (st != State::Waiting) setState(State::Waiting, "not on WiFi");
    return;
  }

  if (!client.connected()) {
    if (st == State::Connected) {
      setState(State::Error, connectError(client.state()));
      klog("[mqtt] disconnected: %s", connectError(client.state()));
    }
    if (lastAttemptMs == 0 || millis() - lastAttemptMs >= RETRY_MS) connect();
    return;
  }

  client.loop();
  if (discoveryDue || sensors::count() != publishedSensors) {
    discoveryDue = false;
    announceAll();
    publishState();
    publishParams();
  }
  if (publishDue || millis() - lastPublishMs >= MQTT_PUBLISH_MS || fanState() != fanSignature) {
    publishDue = false;
    publishState();
  }
  // Parameters change rarely (Home Assistant, the console or the web page);
  // republish them when they do.
  if (millis() - lastParamsCheckMs >= PARAMS_CHECK_MS) {
    lastParamsCheckMs = millis();
    if (paramsJson() != paramsSignature) publishParams();
  }
}

Config config() {
  xSemaphoreTake(lock, portMAX_DELAY);
  Config c = cfg;
  xSemaphoreGive(lock);
  return c;
}

void save(const Config& next) {
  prefs.putBool("enabled", next.enabled);
  prefs.putString("host", next.host);
  prefs.putUShort("port", next.port);
  prefs.putString("user", next.user);
  prefs.putString("pass", next.pass);
  prefs.putString("base", next.base);
  prefs.putString("prefix", next.prefix);
  xSemaphoreTake(lock, portMAX_DELAY);
  cfg = next;
  changed = true;
  xSemaphoreGive(lock);
}

const char* stateName() {
  switch (st) {
    case State::Off: return "off";
    case State::Waiting: return "waiting";
    case State::Connecting: return "connecting";
    case State::Connected: return "connected";
    case State::Error: return "error";
  }
  return "";
}

String statusJson() {
  xSemaphoreTake(lock, portMAX_DELAY);
  const Config c = cfg;
  const String why = detail;
  xSemaphoreGive(lock);
  String j = "{\"enabled\":" + String(c.enabled ? "true" : "false");
  j += ",\"host\":\"" + escape(c.host) + "\"";
  j += ",\"port\":" + String(c.port);
  j += ",\"user\":\"" + escape(c.user) + "\"";
  j += ",\"hasPass\":" + String(c.pass.length() ? "true" : "false");
  j += ",\"base\":\"" + escape(c.base) + "\"";
  j += ",\"prefix\":\"" + escape(c.prefix) + "\"";
  j += ",\"state\":\"" + String(stateName()) + "\"";
  j += ",\"detail\":\"" + escape(why) + "\"";
  j += ",\"published\":" + String(published);
  j += ",\"node\":\"" + node + "\"";
  j += "}";
  return j;
}

}  // namespace mqtt
