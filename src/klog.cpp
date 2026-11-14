#include "klog.h"

#include <LittleFS.h>
#include <esp_core_dump.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <stdarg.h>
#include <time.h>

namespace {

constexpr uint8_t LINES = 80;
constexpr uint8_t LINE_LENGTH = 120;
constexpr size_t PENDING_SIZE = 2048;
constexpr size_t MAX_FILE_BYTES = 32 * 1024;
constexpr uint32_t FLUSH_INTERVAL_MS = 5000;  // batches writes to limit flash wear

struct Entry {
  uint32_t seq;
  uint32_t ms;
  char text[LINE_LENGTH];
};

Entry entries[LINES];
uint32_t nextSeq = 1;
SemaphoreHandle_t lock = nullptr;

// Lines waiting to be written to flash, already formatted.
char pending[PENDING_SIZE];
size_t pendingLength = 0;
bool saving = false;
uint32_t lastFlushMs = 0;

}  // namespace

void klog(const char* fmt, ...) {
  char text[LINE_LENGTH];
  va_list args;
  va_start(args, fmt);
  vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);

  Serial.println(text);

  if (!lock) return;
  const uint32_t ms = millis();
  const time_t now = time(nullptr);

  xSemaphoreTake(lock, portMAX_DELAY);
  Entry& e = entries[nextSeq % LINES];
  e.seq = nextSeq++;
  e.ms = ms;
  memcpy(e.text, text, sizeof(text));

  // Saved lines carry the clock time when it is known (0 otherwise) and the
  // uptime. A line that does not fit is dropped from the file.
  char line[LINE_LENGTH + 32];
  const int length = snprintf(line, sizeof(line), "%lu %.1f %s\n",
                              static_cast<unsigned long>(now > 1700000000 ? now : 0), ms / 1000.0f, text);
  if (pendingLength + length <= PENDING_SIZE) {
    memcpy(pending + pendingLength, line, length);
    pendingLength += length;
  }
  xSemaphoreGive(lock);
}

const char* resetReasonText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout (supply voltage dipped)";
    case ESP_RST_DEEPSLEEP: return "deep sleep wake";
    case ESP_RST_EXT: return "reset pin";
    default: return "unknown";
  }
}

namespace {
String crash;
}

void crashBegin() {
  if (esp_core_dump_image_check() != ESP_OK) return;
  auto* s = static_cast<esp_core_dump_summary_t*>(malloc(sizeof(esp_core_dump_summary_t)));
  if (!s) return;
  if (esp_core_dump_get_summary(s) == ESP_OK) {
    char running[9];
    esp_ota_get_app_elf_sha256(running, sizeof(running));
    const String build = String(reinterpret_cast<const char*>(s->app_elf_sha256)).substring(0, 8);
    char head[160];
    snprintf(head, sizeof(head), "task %.16s, pc 0x%08lx, cause %lu, address 0x%08lx, build %s (%s)", s->exc_task,
             static_cast<unsigned long>(s->exc_pc), static_cast<unsigned long>(s->ex_info.exc_cause),
             static_cast<unsigned long>(s->ex_info.exc_vaddr), build.c_str(),
             build == running ? "this firmware" : "an earlier firmware");
    String bt;
    for (uint32_t i = 0; i < s->exc_bt_info.depth && i < 16; i++) {
      char a[12];
      snprintf(a, sizeof(a), " 0x%08lx", static_cast<unsigned long>(s->exc_bt_info.bt[i]));
      bt += a;
    }
    if (s->exc_bt_info.corrupted) bt += " (corrupted)";
    crash = String(head) + ", backtrace" + bt;
    klog("[kiln] last crash: %s", head);
    klog("[kiln] backtrace:%s", bt.c_str());
  }
  free(s);
}

const String& lastCrash() { return crash; }

namespace logbuf {

void begin() { lock = xSemaphoreCreateMutex(); }

void startSaving() { saving = true; }

void loop() {
  if (millis() - lastFlushMs >= FLUSH_INTERVAL_MS) flush();
}

void flush() {
  lastFlushMs = millis();
  if (!saving || pendingLength == 0) return;

  char chunk[PENDING_SIZE];
  xSemaphoreTake(lock, portMAX_DELAY);
  const size_t length = pendingLength;
  memcpy(chunk, pending, length);
  pendingLength = 0;
  xSemaphoreGive(lock);

  File f = LittleFS.open(SAVED_PATH, "a");
  if (!f) return;
  if (f.size() + length > MAX_FILE_BYTES) {
    f.close();
    if (LittleFS.exists(SAVED_OLD_PATH)) LittleFS.remove(SAVED_OLD_PATH);
    LittleFS.rename(SAVED_PATH, SAVED_OLD_PATH);
    f = LittleFS.open(SAVED_PATH, "a");
    if (!f) return;
  }
  f.write(reinterpret_cast<const uint8_t*>(chunk), length);
  f.close();
}

uint32_t next() { return nextSeq; }

void write(Print& out, uint32_t since) {
  xSemaphoreTake(lock, portMAX_DELAY);
  const uint32_t oldest = nextSeq > LINES ? nextSeq - LINES : 1;
  for (uint32_t seq = max(since, oldest); seq < nextSeq; seq++) {
    const Entry& e = entries[seq % LINES];
    out.printf("%u %.1f %s\n", e.seq, e.ms / 1000.0f, e.text);
  }
  xSemaphoreGive(lock);
}

}  // namespace logbuf
