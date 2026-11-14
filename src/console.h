#pragma once
#include <Arduino.h>

// Text commands for troubleshooting, accepted over USB serial and over the
// network (POST /api/cmd). Commands run in the main loop and report through
// klog, so the output is in the serial monitor and in GET /api/log.
//
// Send "help" for the command list.
namespace console {

void begin();
void loop();

// Queues a command from another task. Returns false if the queue is full or
// the command is too long.
bool submit(const String& line);

}  // namespace console
