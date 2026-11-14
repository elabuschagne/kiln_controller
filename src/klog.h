#pragma once
#include <Arduino.h>

// Logs one line to USB serial, to an in-memory buffer (GET /api/log) and to a
// file in flash that survives restarts (GET /api/saved-log). No trailing
// newline needed. Safe from any task.
void klog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// Why the chip last restarted, e.g. "power on" or "brownout".
const char* resetReasonText();

// The last crash saved in the core dump partition: task, program counter,
// exception cause, backtrace and which firmware build crashed. Empty when
// there is none. Decode the addresses against that build's firmware.elf with
// xtensa-esp32-elf-addr2line. Read once at boot by crashBegin() (setup only).
void crashBegin();
const String& lastCrash();

namespace logbuf {

constexpr char SAVED_PATH[] = "/log.txt";
constexpr char SAVED_OLD_PATH[] = "/log.old";  // previous file, kept when the log is rotated

void begin();

// Starts writing the log to flash. Call once the filesystem is mounted; lines
// logged before this are kept and written on the first flush.
void startSaving();

// Writes pending lines to flash. Main loop only.
void loop();
void flush();

// Sequence number the next line will get. Lines are numbered from 1.
uint32_t next();

// Prints buffered lines numbered `since` or later as "<seq> <uptime s> <text>".
void write(Print& out, uint32_t since);

}  // namespace logbuf
