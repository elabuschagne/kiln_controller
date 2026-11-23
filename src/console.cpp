#include "console.h"

#include "battery.h"
#include "control.h"
#include "fans.h"
#include "history.h"
#include "klog.h"
#include "net.h"
#include "params.h"
#include "sensors.h"
#include "settings.h"

namespace {

constexpr size_t MAX_LINE = 64;

QueueHandle_t queue = nullptr;
char serialLine[MAX_LINE];
size_t serialLength = 0;

void fanCommand(const String& bank, const String& value) {
  const long pct = value.toInt();
  const bool isSpeed = pct >= 1 && pct <= 100 && String(pct) == value;
  if ((value != "on" && value != "off" && value != "auto" && !isSpeed) ||
      (bank != "left" && bank != "right" && bank != "all" && bank != "mix")) {
    klog("usage: fan <left|right|all|mix> <on|off|auto|1-100>");
    return;
  }
  if (isSpeed) {
    if (bank == "mix") {
      fans::setSpeed(fans::Bank::Mix, pct);
      return;
    }
    if (bank != "right") fans::setSpeed(fans::Bank::Left, pct);
    if (bank != "left") fans::setSpeed(fans::Bank::Right, pct);
    return;
  }
  const control::Mode mode =
      value == "on" ? control::Mode::On : value == "off" ? control::Mode::Off : control::Mode::Auto;
  if (bank == "mix") {
    control::setMode(fans::Bank::Mix, mode);
    return;
  }
  if (bank != "right") control::setMode(fans::Bank::Left, mode);
  if (bank != "left") control::setMode(fans::Bank::Right, mode);
}

void execute(String line) {
  line.trim();
  line.toLowerCase();
  if (line.isEmpty()) return;
  klog("> %s", line.c_str());

  // Split into up to three words.
  String words[3];
  uint8_t count = 0;
  int start = 0;
  while (count < 3 && start < static_cast<int>(line.length())) {
    int end = line.indexOf(' ', start);
    if (end < 0) end = line.length();
    if (end > start) words[count++] = line.substring(start, end);
    start = end + 1;
  }

  if (words[0] == "help") {
    klog("i2c                            scan the I2C buses");
    klog("fan <left|right|all|mix> <on|off|auto>  force a vent bank (all = both) or the mixing fans, or hand back to auto");
    klog("fan <left|right|all|mix> <1-100>  speed in %, used whenever it runs (100 after a restart)");
    klog("get                            list the tuning parameters");
    klog("set <name> <value>             change a tuning parameter");
    klog("unset <name|all>               put a tuning parameter back to its default");
    klog("cal amps <A>                   set shunt_mohm so the current now reads <A> (from a meter)");
    klog("save                           write history to flash now");
    klog("history trim                   drop history from before the first battery reading");
    klog("wifi outage                    pretend the WiFi is gone until restart");
    klog("name <name>                    rename the controller (hostname, MQTT topic) and restart");
    klog("reboot                         save history and restart");
  } else if (words[0] == "i2c") {
    sensors::scanBuses();
  } else if (words[0] == "fan") {
    fanCommand(words[1], words[2]);
  } else if (words[0] == "get") {
    params::logAll();
  } else if (words[0] == "set") {
    params::set(words[1], words[2]);
  } else if (words[0] == "cal" && words[1] == "amps") {
    const battery::Reading bat = battery::get();
    const float amps = fabsf(words[2].toFloat());
    if (!bat.ok || amps < 0.01f || fabsf(bat.shuntMv) < 0.01f) {
      klog("cal amps: need a battery reading, a current of at least 0.01 A and at least 0.01 mV across the shunt (now %.4f mV)",
           bat.shuntMv);
    } else {
      klog("cal amps: shunt %.4f mV at %.3f A", bat.shuntMv, amps);
      params::set("shunt_mohm", String(fabsf(bat.shuntMv) / amps, 3));
    }
  } else if (words[0] == "unset") {
    params::unset(words[1]);
  } else if (words[0] == "wifi" && words[1] == "outage") {
    net::testOutage();
  } else if (words[0] == "history" && words[1] == "trim") {
    history::trimBeforeBattery();
  } else if (words[0] == "save") {
    history::save();
    klog("history saved");
  } else if (words[0] == "name") {
    if (words[1].isEmpty()) {
      klog("controller name: %s", settings::name().c_str());
    } else if (const char* error = settings::checkName(words[1])) {
      klog("%s", error);
    } else if (words[1] != settings::name()) {
      settings::saveName(words[1]);
      klog("controller name set to \"%s\", restarting", words[1].c_str());
      history::save();
      logbuf::flush();
      delay(300);
      ESP.restart();
    }
  } else if (words[0] == "reboot") {
    klog("restarting");
    history::save();
    logbuf::flush();
    delay(300);  // let the HTTP reply and the log line get out
    ESP.restart();
  } else {
    klog("unknown command, try: help");
  }
}

}  // namespace

namespace console {

void begin() { queue = xQueueCreate(4, MAX_LINE); }

void loop() {
  while (Serial.available()) {
    const char c = Serial.read();
    if (c == '\n' || c == '\r') {
      serialLine[serialLength] = '\0';
      serialLength = 0;
      execute(serialLine);
    } else if (serialLength < MAX_LINE - 1) {
      serialLine[serialLength++] = c;
    }
  }

  char line[MAX_LINE];
  while (xQueueReceive(queue, line, 0) == pdTRUE) execute(line);
}

bool submit(const String& line) {
  if (line.length() >= MAX_LINE) return false;
  char buf[MAX_LINE] = {};
  strncpy(buf, line.c_str(), MAX_LINE - 1);
  return xQueueSend(queue, buf, 0) == pdTRUE;
}

}  // namespace console
