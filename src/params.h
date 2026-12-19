#pragma once
#include <Arduino.h>

// Tuning parameters that can be changed on the running board, without a
// reflash. Changes take effect at once and are kept in flash across restarts.
//
// Read them with GET /api/params; change them with the console commands
// "set <name> <value>" and "unset <name>" (serial or POST /api/cmd).
//
// To add a parameter: add an Id here and a matching row to the table in
// params.cpp.
namespace params {

enum Id : uint8_t {
  FanAuto,
  FanOnGap,
  FanOffGap,
  FanMinDt,
  FanMinRun,
  FanMinRest,
  HotOnDt,
  HotOffDt,
  HotMax,
  MixAuto,
  MixOnV,
  MixOffV,
  FanLowTrig,
  BatCutV,
  BatResumeV,
  DewRelief,
  DewMargin,
  DewRun,
  DewRest,
  DewMinV,
  DewDayA,
  DewNight,
  FlushRun,
  FlushRest,
  HeatDryDt,
  HeatDrySpare,
  HotOffBatDt,
  BatHardV,
  PwmHz,
  FanKickS,
  MixSpeedWire,
  SpdAuto,
  SpdV,
  SpdMin,
  SpdBat,
  SpdKp,
  SpdKi,
  MixSpdV,
  MixSpdMin,
  MixRamp,
  MixKp,
  MixKi,
  MixRest,
  ShuntMohm,
  ShuntFlip,
  WifiSleep,
  CpuMhz,
  BatAh,
  BatEff,
  NightRadio,
  NightFromH,
  NightToH,
  RadioOffMin,
  RadioSoc,
  SpdTau,
  SpdRamp,
  BatComp,
  MixAloneDt,
  BatCutSoc,
  NightFrac,
  NightH,
  NightSoc,
  OutCloseDt,
  WetStopGap,
  ColdStopDt,
  Count,
};

void begin();
float get(Id id);
const char* name(Id id);  // as used by set
float minOf(Id id);
float maxOf(Id id);
const char* unit(Id id);  // "C", "g/m3", "s", "V", "%" or ""

// Both log the outcome. Names are as shown by GET /api/params.
void set(const String& name, const String& value);
void unset(const String& name);  // back to the firmware default; "all" for every parameter
void logAll();

void writeJson(Print& out);

}  // namespace params
