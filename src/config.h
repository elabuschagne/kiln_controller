#pragma once
#include <Arduino.h>

#define FW_VERSION "0.37.0-mains"

// ---- Pins ----
// Reserved for later: battery/solar ADC 34/35, tach mux select 16-19,
// tach signal 27, external reset button 33.
constexpr uint8_t PIN_LED = 2;        // onboard LED
constexpr uint8_t PIN_BUTTON = 0;     // BOOT button, active low
constexpr uint8_t PIN_FAN_LEFT = 26;  // MOSFET trigger, high = on
constexpr uint8_t PIN_FAN_RIGHT = 25;
constexpr uint8_t PIN_FAN_MIX = 32;   // optional mixing fans inside the kiln
constexpr uint8_t PIN_MIX_SPEED = 23;  // mixing fans' 4th (PWM) wire, through an open-drain transistor
constexpr uint8_t PIN_I2C_SDA = 21;   // main bus: multiplexer, or sensor 1 directly
constexpr uint8_t PIN_I2C_SCL = 22;
constexpr uint8_t PIN_I2C2_SDA = 13;  // second bus: battery monitor, and sensor 2 when there is no multiplexer
constexpr uint8_t PIN_I2C2_SCL = 14;
constexpr uint8_t PIN_DHT_BOX = 4;    // DHT22 in the electronics box

// ---- Sensors ----
constexpr uint32_t I2C_FREQUENCY_HZ = 100000;
constexpr uint32_t MQTT_PUBLISH_MS = 30000;  // readings to MQTT at least this often
constexpr uint32_t SENSOR_INTERVAL_MS = 5000;

// ---- Network ----
#define DEFAULT_NAME "kiln"           // http://kiln.local; a saved name replaces it (settings.h)
#define AP_SSID_PREFIX "Kiln-Setup-"  // last two MAC bytes are appended
#define AP_PASSWORD "kilnsetup"       // WPA2 needs at least 8 characters

constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 20000;  // offline this long counts as an outage
constexpr uint32_t WIFI_RETRY_INTERVAL_MS = 30000;   // background retries during an outage
// The setup AP is up after every restart and during an outage. It goes down
// once the saved WiFi has been connected without a break for this long.
// Local time, for the night radio schedule (POSIX TZ: Atlantic, with daylight saving).
constexpr const char* TIME_ZONE = "AST4ADT,M3.2.0,M11.1.0";
// Night radio schedule: how long the radio stays up after joining before it
// may go off again, so the readings reach Home Assistant and commands get in.
constexpr uint32_t RADIO_AWAKE_MS = 2 * 60 * 1000;
constexpr uint32_t AP_LINGER_MS = 10 * 60 * 1000;

// ---- Reset button ----
constexpr uint32_t BUTTON_HOLD_MS = 5000;  // hold this long to forget WiFi
