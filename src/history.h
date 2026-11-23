#pragma once
#include <Arduino.h>

// Temperature, humidity, battery and fan history for the status page graph.
//
// Readings are kept at three resolutions: every minute for 6 hours, 10-minute
// averages for 3 days and hourly averages for 30 days. The buffers live in RAM
// and are written to flash every 10 minutes and before a planned restart, so
// at most 10 minutes are lost on a power cut.
namespace history {

void begin();
void loop();

// Writes the buffers to flash now. Call from the main loop only.
void save();

// Drops every point older than the first one with a battery reading, in each
// tier, and saves. For clearing out readings from before the kiln was set up.
// Main loop only.
void trimBeforeBattery();

// Ranges: 1h, 6h, 12h, 24h, 3d, 7d, 30d.
bool validRange(const String& range);
void writeJson(const String& range, Print& out);
size_t jsonSize(const String& range);  // upper bound on writeJson's output, in bytes

}  // namespace history
