#include "history.h"

#include <LittleFS.h>
#include <time.h>

#include "battery.h"
#include "fans.h"
#include "klog.h"
#include "sensors.h"

namespace {

constexpr uint8_t N = sensors::MAX_SENSORS;
constexpr int16_t NO_DATA = INT16_MIN;
constexpr uint8_t FANS = 3;          // left bank, right bank, mixing fans
constexpr uint8_t NO_FAN = 255;      // no fan record (from before version 3, or a gap)
constexpr uint32_t TICK_MS = 60000;
constexpr uint32_t SAVE_EVERY_MINUTES = 10;

constexpr char FILE_PATH[] = "/history.bin";
constexpr char TEMP_PATH[] = "/history.tmp";
constexpr uint32_t FILE_MAGIC = 0x4B484953;  // "KHIS"
constexpr uint16_t FILE_VERSION = 4;         // bump when Sample, TierState or the tier sizes change

struct Sample {
  int16_t t[N];     // 0.01 C, NO_DATA when the sensor had no reading
  uint16_t h[N];    // 0.01 % RH
  uint16_t v;       // battery, mV; 0 when there was no reading
  uint8_t f[FANS];  // average speed in %, counting off as 0; NO_FAN when not recorded
  int16_t a;        // battery current, 10 mA, + charging; NO_DATA when there was no reading
};

struct TierState {
  uint16_t head;  // next slot to write
  uint16_t count;
  // Running totals for the sample being averaged.
  int32_t sumT[N];
  uint32_t sumH[N];
  uint16_t n[N];
  uint32_t sumV;
  uint16_t nV;
  uint32_t sumF[FANS];
  uint16_t nF;
  float sumA;  // A, each a minute's mean
  uint16_t nA;
};

// Version 3 files, from before the battery current, are converted on load.
struct SampleV3 {
  int16_t t[N];
  uint16_t h[N];
  uint16_t v;
  uint8_t f[FANS];
};

struct TierStateV3 {
  uint16_t head;
  uint16_t count;
  int32_t sumT[N];
  uint32_t sumH[N];
  uint16_t n[N];
  uint32_t sumV;
  uint16_t nV;
  uint32_t sumF[FANS];
  uint16_t nF;
};

// Version 2 files, from before the fan speeds, are converted on load.
struct SampleV2 {
  int16_t t[N];
  uint16_t h[N];
  uint16_t v;
};

struct TierStateV2 {
  uint16_t head;
  uint16_t count;
  int32_t sumT[N];
  uint32_t sumH[N];
  uint16_t n[N];
  uint32_t sumV;
  uint16_t nV;
};

// Version 1 files, from before the battery reading, are converted on load.
struct SampleV1 {
  int16_t t[N];
  uint16_t h[N];
};

struct TierStateV1 {
  uint16_t head;
  uint16_t count;
  int32_t sumT[N];
  uint32_t sumH[N];
  uint16_t n[N];
};

struct Tier {
  uint32_t intervalS;
  uint16_t capacity;
  Sample* buf;
  TierState s;
  uint32_t lastPushMs;
};

Sample minuteBuf[360];     // 6 hours
Sample tenMinuteBuf[432];  // 3 days
Sample hourBuf[720];       // 30 days

Tier tiers[] = {
    {60, 360, minuteBuf, {}, 0},
    {600, 432, tenMinuteBuf, {}, 0},
    {3600, 720, hourBuf, {}, 0},
};
constexpr uint8_t TIER_COUNT = sizeof(tiers) / sizeof(tiers[0]);

struct Range {
  const char* name;
  uint8_t tier;
  uint16_t points;
};

const Range RANGES[] = {
    {"1h", 0, 60}, {"6h", 0, 360}, {"12h", 1, 72}, {"24h", 1, 144}, {"3d", 1, 432}, {"7d", 2, 168}, {"30d", 2, 720},
};

struct FileHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t sampleSize;
  uint32_t savedEpoch;  // 0 when the clock was not set
  uint32_t minutes;
  TierState tier[TIER_COUNT];
};

struct FileHeaderV3 {
  uint32_t magic;
  uint16_t version;
  uint16_t sampleSize;
  uint32_t savedEpoch;
  uint32_t minutes;
  TierStateV3 tier[TIER_COUNT];
};

struct FileHeaderV2 {
  uint32_t magic;
  uint16_t version;
  uint16_t sampleSize;
  uint32_t savedEpoch;
  uint32_t minutes;
  TierStateV2 tier[TIER_COUNT];
};

struct FileHeaderV1 {
  uint32_t magic;
  uint16_t version;
  uint16_t sampleSize;
  uint32_t savedEpoch;
  uint32_t minutes;
  TierStateV1 tier[TIER_COUNT];
};

// The main loop is the only writer; the web server task reads under the lock.
SemaphoreHandle_t lock = nullptr;
bool fsOk = false;
uint32_t minutes = 0;
uint32_t lastTickMs = 0;
uint32_t savedEpoch = 0;
bool resumePending = false;

uint32_t epochNow() {
  const time_t now = time(nullptr);
  return now > 1700000000 ? static_cast<uint32_t>(now) : 0;  // 0 until NTP has set the clock
}

const Range* findRange(const String& name) {
  for (const Range& r : RANGES) {
    if (name == r.name) return &r;
  }
  return nullptr;
}

void push(Tier& t, const Sample& sample) {
  xSemaphoreTake(lock, portMAX_DELAY);
  t.buf[t.s.head] = sample;
  t.s.head = (t.s.head + 1) % t.capacity;
  if (t.s.count < t.capacity) t.s.count++;
  t.lastPushMs = millis();
  xSemaphoreGive(lock);
}

void clearAll() {
  for (Tier& t : tiers) t.s = TierState{};
  minutes = 0;
}

bool loadCurrent(File& f) {
  size_t expected = sizeof(FileHeader);
  for (const Tier& t : tiers) expected += t.capacity * sizeof(Sample);

  FileHeader h;
  bool ok = f.size() == expected && f.read(reinterpret_cast<uint8_t*>(&h), sizeof(h)) == sizeof(h) &&
            h.magic == FILE_MAGIC && h.version == FILE_VERSION && h.sampleSize == sizeof(Sample);
  for (uint8_t i = 0; ok && i < TIER_COUNT; i++) {
    Tier& t = tiers[i];
    const size_t bytes = t.capacity * sizeof(Sample);
    ok = h.tier[i].head < t.capacity && h.tier[i].count <= t.capacity &&
         f.read(reinterpret_cast<uint8_t*>(t.buf), bytes) == bytes;
    t.s = h.tier[i];
  }
  if (!ok) return false;
  minutes = h.minutes;
  savedEpoch = h.savedEpoch;
  return true;
}

bool loadV1(File& f) {
  size_t expected = sizeof(FileHeaderV1);
  for (const Tier& t : tiers) expected += t.capacity * sizeof(SampleV1);

  FileHeaderV1 h;
  bool ok = f.size() == expected && f.read(reinterpret_cast<uint8_t*>(&h), sizeof(h)) == sizeof(h) &&
            h.magic == FILE_MAGIC && h.version == 1 && h.sampleSize == sizeof(SampleV1);
  for (uint8_t i = 0; ok && i < TIER_COUNT; i++) {
    Tier& t = tiers[i];
    ok = h.tier[i].head < t.capacity && h.tier[i].count <= t.capacity;
    for (uint16_t j = 0; ok && j < t.capacity; j++) {
      SampleV1 old;
      ok = f.read(reinterpret_cast<uint8_t*>(&old), sizeof(old)) == sizeof(old);
      memcpy(t.buf[j].t, old.t, sizeof(old.t));
      memcpy(t.buf[j].h, old.h, sizeof(old.h));
      t.buf[j].v = 0;
      memset(t.buf[j].f, NO_FAN, sizeof(t.buf[j].f));
      t.buf[j].a = NO_DATA;
    }
    t.s = TierState{};
    t.s.head = h.tier[i].head;
    t.s.count = h.tier[i].count;
    memcpy(t.s.sumT, h.tier[i].sumT, sizeof(t.s.sumT));
    memcpy(t.s.sumH, h.tier[i].sumH, sizeof(t.s.sumH));
    memcpy(t.s.n, h.tier[i].n, sizeof(t.s.n));
  }
  if (!ok) return false;
  minutes = h.minutes;
  savedEpoch = h.savedEpoch;
  return true;
}

bool loadV3(File& f) {
  size_t expected = sizeof(FileHeaderV3);
  for (const Tier& t : tiers) expected += t.capacity * sizeof(SampleV3);

  FileHeaderV3 h;
  bool ok = f.size() == expected && f.read(reinterpret_cast<uint8_t*>(&h), sizeof(h)) == sizeof(h) &&
            h.magic == FILE_MAGIC && h.version == 3 && h.sampleSize == sizeof(SampleV3);
  for (uint8_t i = 0; ok && i < TIER_COUNT; i++) {
    Tier& t = tiers[i];
    ok = h.tier[i].head < t.capacity && h.tier[i].count <= t.capacity;
    for (uint16_t j = 0; ok && j < t.capacity; j++) {
      SampleV3 old;
      ok = f.read(reinterpret_cast<uint8_t*>(&old), sizeof(old)) == sizeof(old);
      memcpy(t.buf[j].t, old.t, sizeof(old.t));
      memcpy(t.buf[j].h, old.h, sizeof(old.h));
      t.buf[j].v = old.v;
      memcpy(t.buf[j].f, old.f, sizeof(old.f));
      t.buf[j].a = NO_DATA;
    }
    t.s = TierState{};
    t.s.head = h.tier[i].head;
    t.s.count = h.tier[i].count;
    memcpy(t.s.sumT, h.tier[i].sumT, sizeof(t.s.sumT));
    memcpy(t.s.sumH, h.tier[i].sumH, sizeof(t.s.sumH));
    memcpy(t.s.n, h.tier[i].n, sizeof(t.s.n));
    t.s.sumV = h.tier[i].sumV;
    t.s.nV = h.tier[i].nV;
    memcpy(t.s.sumF, h.tier[i].sumF, sizeof(t.s.sumF));
    t.s.nF = h.tier[i].nF;
  }
  if (!ok) return false;
  minutes = h.minutes;
  savedEpoch = h.savedEpoch;
  return true;
}

bool loadV2(File& f) {
  size_t expected = sizeof(FileHeaderV2);
  for (const Tier& t : tiers) expected += t.capacity * sizeof(SampleV2);

  FileHeaderV2 h;
  bool ok = f.size() == expected && f.read(reinterpret_cast<uint8_t*>(&h), sizeof(h)) == sizeof(h) &&
            h.magic == FILE_MAGIC && h.version == 2 && h.sampleSize == sizeof(SampleV2);
  for (uint8_t i = 0; ok && i < TIER_COUNT; i++) {
    Tier& t = tiers[i];
    ok = h.tier[i].head < t.capacity && h.tier[i].count <= t.capacity;
    for (uint16_t j = 0; ok && j < t.capacity; j++) {
      SampleV2 old;
      ok = f.read(reinterpret_cast<uint8_t*>(&old), sizeof(old)) == sizeof(old);
      memcpy(t.buf[j].t, old.t, sizeof(old.t));
      memcpy(t.buf[j].h, old.h, sizeof(old.h));
      t.buf[j].v = old.v;
      memset(t.buf[j].f, NO_FAN, sizeof(t.buf[j].f));
      t.buf[j].a = NO_DATA;
    }
    t.s = TierState{};
    t.s.head = h.tier[i].head;
    t.s.count = h.tier[i].count;
    memcpy(t.s.sumT, h.tier[i].sumT, sizeof(t.s.sumT));
    memcpy(t.s.sumH, h.tier[i].sumH, sizeof(t.s.sumH));
    memcpy(t.s.n, h.tier[i].n, sizeof(t.s.n));
    t.s.sumV = h.tier[i].sumV;
    t.s.nV = h.tier[i].nV;
  }
  if (!ok) return false;
  minutes = h.minutes;
  savedEpoch = h.savedEpoch;
  return true;
}

bool load(const char* path) {
  if (!LittleFS.exists(path)) return false;
  File f = LittleFS.open(path, "r");
  if (!f) return false;

  struct {
    uint32_t magic;
    uint16_t version;
  } start = {};
  bool ok = f.read(reinterpret_cast<uint8_t*>(&start), sizeof(start)) == sizeof(start) && f.seek(0) &&
            start.magic == FILE_MAGIC;
  if (ok) ok = start.version == FILE_VERSION ? loadCurrent(f)
                                      : start.version == 3 ? loadV3(f)
                                      : start.version == 2 ? loadV2(f)
                                      : start.version == 1 ? loadV1(f)
                                                           : false;
  f.close();

  if (!ok) {
    clearAll();
    return false;
  }
  if (start.version != FILE_VERSION) klog("[history] converted saved history from version %u", start.version);
  return true;
}

// After a restart the time the board was off shows as a gap in the graph. This
// needs the clock, so without WiFi the old and new readings simply join up.
void fillGap() {
  const uint32_t now = epochNow();
  // The reading about to be taken covers the last minute of the gap.
  if (!savedEpoch || now <= savedEpoch + TICK_MS / 1000) return;
  const uint32_t gapS = now - savedEpoch - TICK_MS / 1000;

  Sample empty;
  for (uint8_t i = 0; i < N; i++) {
    empty.t[i] = NO_DATA;
    empty.h[i] = 0;
  }
  empty.v = 0;
  memset(empty.f, NO_FAN, sizeof(empty.f));
  empty.a = NO_DATA;
  for (Tier& t : tiers) {
    const uint32_t missed = min<uint32_t>(gapS / t.intervalS, t.capacity);
    for (uint32_t i = 0; i < missed; i++) push(t, empty);
  }
}

void sampleNow() {
  sensors::Reading readings[N];
  for (uint8_t i = 0; i < N; i++) readings[i] = sensors::get(i);
  const battery::Reading bat = battery::get();
  float amps = 0;
  const bool ampsOk = battery::takeMeanAmps(amps);
  constexpr fans::Bank BANKS[FANS] = {fans::Bank::Left, fans::Bank::Right, fans::Bank::Mix};
  uint8_t speeds[FANS];
  for (uint8_t i = 0; i < FANS; i++) speeds[i] = fans::isOn(BANKS[i]) ? fans::speed(BANKS[i]) : 0;

  minutes++;
  for (Tier& t : tiers) {
    for (uint8_t i = 0; i < N; i++) {
      if (!readings[i].ok) continue;
      t.s.sumT[i] += lroundf(readings[i].tempC * 100);
      t.s.sumH[i] += lroundf(readings[i].humidity * 100);
      t.s.n[i]++;
    }
    if (bat.ok) {
      t.s.sumV += lroundf(constrain(bat.volts, 0.0f, 60.0f) * 1000);
      t.s.nV++;
    }
    for (uint8_t i = 0; i < FANS; i++) t.s.sumF[i] += speeds[i];
    t.s.nF++;
    if (ampsOk) {
      t.s.sumA += amps;
      t.s.nA++;
    }
    if (minutes % (t.intervalS / 60) != 0) continue;

    Sample sample;
    for (uint8_t i = 0; i < N; i++) {
      const uint16_t n = t.s.n[i];
      sample.t[i] = n ? t.s.sumT[i] / n : NO_DATA;
      sample.h[i] = n ? t.s.sumH[i] / n : 0;
      t.s.sumT[i] = 0;
      t.s.sumH[i] = 0;
      t.s.n[i] = 0;
    }
    // A battery reading of exactly 0 V is stored as 1 mV so it still shows.
    sample.v = t.s.nV ? max<uint32_t>(1, t.s.sumV / t.s.nV) : 0;
    t.s.sumV = 0;
    t.s.nV = 0;
    for (uint8_t i = 0; i < FANS; i++) {
      sample.f[i] = t.s.nF ? static_cast<uint8_t>((t.s.sumF[i] + t.s.nF / 2) / t.s.nF) : NO_FAN;
      t.s.sumF[i] = 0;
    }
    t.s.nF = 0;
    sample.a = t.s.nA ? static_cast<int16_t>(lroundf(constrain(t.s.sumA / t.s.nA, -300.0f, 300.0f) * 100)) : NO_DATA;
    t.s.sumA = 0;
    t.s.nA = 0;
    push(t, sample);
  }
}

}  // namespace

namespace history {

void begin() {
  lock = xSemaphoreCreateMutex();
  lastTickMs = millis();
  for (Tier& t : tiers) t.lastPushMs = lastTickMs;

  fsOk = LittleFS.begin(true);  // formats the partition on first use
  if (!fsOk) {
    klog("[history] flash storage unavailable, history will not survive a restart");
    return;
  }
  // The temp file is only left behind if power failed in the middle of a save.
  if (load(FILE_PATH) || load(TEMP_PATH)) {
    resumePending = true;
    klog("[history] restored %u minute, %u ten-minute and %u hourly points",
                  tiers[0].s.count, tiers[1].s.count, tiers[2].s.count);
  } else {
    klog("[history] no saved history, starting empty");
  }
}

void loop() {
  if (millis() - lastTickMs < TICK_MS) return;
  lastTickMs += TICK_MS;

  if (resumePending) {
    resumePending = false;
    fillGap();
  }
  sampleNow();
  if (minutes % SAVE_EVERY_MINUTES == 0) save();
}

void save() {
  if (!fsOk) return;

  FileHeader h = {};
  h.magic = FILE_MAGIC;
  h.version = FILE_VERSION;
  h.sampleSize = sizeof(Sample);
  // Until the gap from the last restart has been filled in, keep the original
  // save time so that gap is not lost if we restart again first.
  h.savedEpoch = resumePending ? savedEpoch : epochNow();
  h.minutes = minutes;
  for (uint8_t i = 0; i < TIER_COUNT; i++) h.tier[i] = tiers[i].s;

  File f = LittleFS.open(TEMP_PATH, "w");
  if (!f) {
    klog("[history] save failed: cannot open file");
    return;
  }
  bool ok = f.write(reinterpret_cast<const uint8_t*>(&h), sizeof(h)) == sizeof(h);
  for (const Tier& t : tiers) {
    const size_t bytes = t.capacity * sizeof(Sample);
    ok = ok && f.write(reinterpret_cast<const uint8_t*>(t.buf), bytes) == bytes;
  }
  f.close();

  if (!ok) {
    LittleFS.remove(TEMP_PATH);
    klog("[history] save failed: write error");
    return;
  }
  if (LittleFS.exists(FILE_PATH)) LittleFS.remove(FILE_PATH);
  LittleFS.rename(TEMP_PATH, FILE_PATH);
}

void trimBeforeBattery() {
  uint16_t dropped[TIER_COUNT];
  xSemaphoreTake(lock, portMAX_DELAY);
  for (uint8_t i = 0; i < TIER_COUNT; i++) {
    Tier& t = tiers[i];
    const uint16_t oldest = (t.s.head + t.capacity - t.s.count) % t.capacity;
    uint16_t k = 0;
    // Below 5 V the monitor was answering but not yet wired to the battery.
    while (k < t.s.count && t.buf[(oldest + k) % t.capacity].v < 5000) k++;
    t.s.count -= k;
    dropped[i] = k;
  }
  xSemaphoreGive(lock);
  klog("[history] dropped %u minute, %u ten-minute and %u hourly points from before the first battery reading",
       dropped[0], dropped[1], dropped[2]);
  save();
}

bool validRange(const String& range) { return findRange(range) != nullptr; }

size_t jsonSize(const String& range) {
  const Range* r = findRange(range);
  // A full row: "[" then "-12.3,100.0," per sensor, then "14.07," and
  // "100," per fan with the closing "],".
  constexpr size_t ROW = 2 + N * 12 + 6 + FANS * 4 + 8 + 2;
  return r ? 96 + r->points * ROW : 16;
}

void writeJson(const String& range, Print& out) {
  const Range* r = findRange(range);
  if (!r) {
    out.print("{}");
    return;
  }
  Tier& t = tiers[r->tier];

  // Copy the points out under the lock, then format without holding it.
  xSemaphoreTake(lock, portMAX_DELAY);
  uint16_t n = min(t.s.count, r->points);
  Sample* copy = n ? static_cast<Sample*>(malloc(n * sizeof(Sample))) : nullptr;
  if (!copy) n = 0;
  const uint16_t start = (t.s.head + t.capacity - n) % t.capacity;
  for (uint16_t i = 0; i < n; i++) copy[i] = t.buf[(start + i) % t.capacity];
  const uint32_t ageS = (millis() - t.lastPushMs) / 1000;
  xSemaphoreGive(lock);

  // Rows run oldest to newest; each is [temp, humidity] per sensor, then the
  // battery voltage, then each fan's average speed (left, right, mixing; null
  // where not recorded), then the battery current (A, + charging; null where
  // not recorded). The newest row is "age" seconds old and rows are
  // "interval" seconds apart.
  out.printf("{\"interval\":%u,\"points\":%u,\"age\":%u,\"data\":[", t.intervalS, r->points, ageS);
  for (uint16_t i = 0; i < n; i++) {
    out.print(i ? ",[" : "[");
    for (uint8_t s = 0; s < N; s++) {
      if (s) out.print(',');
      if (copy[i].t[s] == NO_DATA) {
        out.print("null,null");
      } else {
        out.printf("%.1f,%.1f", copy[i].t[s] / 100.0f, copy[i].h[s] / 100.0f);
      }
    }
    if (copy[i].v) {
      out.printf(",%.2f", copy[i].v / 1000.0f);
    } else {
      out.print(",null");
    }
    for (uint8_t s = 0; s < FANS; s++) {
      if (copy[i].f[s] == NO_FAN) {
        out.print(",null");
      } else {
        out.printf(",%u", copy[i].f[s]);
      }
    }
    if (copy[i].a == NO_DATA) {
      out.print(",null");
    } else {
      out.printf(",%.2f", copy[i].a / 100.0f);
    }
    out.print(']');
  }
  out.print("]}");
  free(copy);
}

}  // namespace history
