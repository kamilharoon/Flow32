#pragma once
#include <Preferences.h>
#include <LittleFS.h>
#include <sys/time.h>
#include <esp_sleep.h>

struct Preset { uint8_t work, shortBrk, longBrk; };

struct Settings {
  uint8_t version = 1;
  uint8_t sleepIdx = 2;       // index into SLEEP_SECS
  uint8_t brightIdx = 1;
  bool    autoStart = false;
  bool    buzzer = true;
  uint8_t lastPreset = 1;
  Preset  presets[3] = {{15, 3, 10}, {25, 5, 15}, {50, 10, 30}};
};

const char* const PRESET_NAMES[3] = {"Spark", "Flow", "Deep Dive"};
const uint16_t SLEEP_SECS[] = {15, 30, 60, 120, 300};
const char* const SLEEP_NAMES[] = {"15s", "30s", "1m", "2m", "5m"};
const uint8_t BRIGHT_VALUES[] = {10, 100, 255};
const char* const BRIGHT_NAMES[] = {"Low", "Mid", "High"};

// One focus session. 16 bytes on flash.
struct Record {
  uint32_t stamp;      // unix time if synced, else seconds since power-on
  uint32_t focusSec;
  uint16_t boot;       // power-on counter, used to back-date unsynced records
  uint8_t  plannedMin;
  uint8_t  preset;
  uint8_t  pauses;
  uint8_t  completed;
  uint8_t  synced;     // 1 when stamp is real unix time
  uint8_t  reserved;
};
static_assert(sizeof(Record) == 16, "record layout changed");

Settings cfg;
RTC_DATA_ATTR uint16_t bootId = 0;       // survive deep sleep
RTC_DATA_ATTR bool     clockSynced = false;

namespace store {
  const char* const LOG_PATH = "/log.bin";
  constexpr size_t MAX_RECORDS = 2000;
  Preferences prefs;
  bool fsOk = false;
  uint32_t totalCount = 0, totalSec = 0;   // cached lifetime numbers
  uint32_t bootCount = 0, bootSec = 0;     // since power-on

  size_t count() {
    if (!fsOk) return 0;
    File f = LittleFS.open(LOG_PATH, "r");
    if (!f) return 0;
    size_t n = f.size() / sizeof(Record);
    f.close();
    return n;
  }

  void rescan() {
    totalCount = totalSec = bootCount = bootSec = 0;
    if (!fsOk) return;
    File f = LittleFS.open(LOG_PATH, "r");
    if (!f) return;
    Record r;
    while (f.read((uint8_t*)&r, sizeof r) == sizeof r) {
      totalCount++; totalSec += r.focusSec;
      if (r.boot == bootId) { bootCount++; bootSec += r.focusSec; }
    }
    f.close();
  }

  void saveSettings() { prefs.putBytes("cfg", &cfg, sizeof cfg); }

  void begin() {
    prefs.begin("flow32", false);
    Settings tmp;
    if (prefs.getBytesLength("cfg") == sizeof tmp) {
      prefs.getBytes("cfg", &tmp, sizeof tmp);
      if (tmp.version == 1) cfg = tmp;
    }
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED) {   // real power-on
      bootId = prefs.getUShort("boot", 0) + 1;
      prefs.putUShort("boot", bootId);
    }
    fsOk = LittleFS.begin(true);   // formats on first run
    rescan();
  }

  // Drop the oldest quarter when the log is full.
  void trim() {
    File in = LittleFS.open(LOG_PATH, "r");
    File out = LittleFS.open("/log.tmp", "w");
    if (!in || !out) return;
    in.seek((MAX_RECORDS / 4) * sizeof(Record));
    Record r;
    while (in.read((uint8_t*)&r, sizeof r) == sizeof r) out.write((uint8_t*)&r, sizeof r);
    in.close(); out.close();
    LittleFS.remove(LOG_PATH);
    LittleFS.rename("/log.tmp", LOG_PATH);
    rescan();
  }

  bool add(uint32_t focusSec, uint8_t plannedMin, uint8_t preset, uint8_t pauses, bool completed) {
    if (!fsOk) return false;
    if (count() >= MAX_RECORDS) trim();
    Record r = {(uint32_t)time(nullptr), focusSec, bootId, plannedMin, preset, pauses,
                (uint8_t)completed, (uint8_t)clockSynced, 0};
    File f = LittleFS.open(LOG_PATH, "a");
    if (!f) return false;
    bool ok = f.write((uint8_t*)&r, sizeof r) == sizeof r;
    f.close();
    if (ok) { totalCount++; totalSec += focusSec; bootCount++; bootSec += focusSec; }
    return ok;
  }

  // Adds "+5 min" time onto the session that was just logged.
  void extendLast(uint32_t extraSec) {
    size_t n = count();
    if (!n) return;
    File f = LittleFS.open(LOG_PATH, "r+");
    if (!f) return;
    Record r;
    f.seek((n - 1) * sizeof r);
    if (f.read((uint8_t*)&r, sizeof r) == sizeof r) {
      r.focusSec += extraSec;
      f.seek((n - 1) * sizeof r);
      f.write((uint8_t*)&r, sizeof r);
      totalSec += extraSec; bootSec += extraSec;
    }
    f.close();
  }

  // The browser tells us the time. Fix up records from this power-on.
  void syncClock(uint32_t epoch) {
    if (epoch < 1700000000UL) return;
    int64_t offset = (int64_t)epoch - (int64_t)time(nullptr);
    timeval tv = {(time_t)epoch, 0};
    settimeofday(&tv, nullptr);
    clockSynced = true;
    size_t n = count();
    if (!n) return;
    File f = LittleFS.open(LOG_PATH, "r+");
    if (!f) return;
    Record r;
    for (size_t i = 0; i < n; i++) {
      f.seek(i * sizeof r);
      if (f.read((uint8_t*)&r, sizeof r) != sizeof r) break;
      if (!r.synced && r.boot == bootId) {
        r.stamp = (uint32_t)(r.stamp + offset);
        r.synced = 1;
        f.seek(i * sizeof r);
        f.write((uint8_t*)&r, sizeof r);
      }
    }
    f.close();
  }

  void erase() {
    if (fsOk) LittleFS.remove(LOG_PATH);
    rescan();
  }
}
