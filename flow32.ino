/*
  flow32: distraction-free pomodoro tracker
  Built by Kamil

  Libraries (Library Manager): U8g2, IRremoteESP8266 (2.9.0+)
  Board: ESP32 Dev Module
*/
#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <esp_timer.h>

#include "config.h"
#include "storage.h"
#include "input.h"
#include "anim.h"
#include "sound.h"
#include "ir_freeze.h"
#include "portal.h"

U8G2_SH1106_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, PIN_SCL, PIN_SDA);

// =====================================================================
//  State
// =====================================================================
enum class Screen : uint8_t {
  Boot, Home, Timer, Paused, ConfirmEnd, Done, Settings, PresetList, PresetEdit,
  Stats, About, Portal, ConfirmErase, Freeze
};
enum class Phase : uint8_t { Work, ShortBreak, LongBreak };

Screen screen = Screen::Boot;
typedef void (*RowFn)(int i, char* label, char* value, size_t n);

struct Session {
  Phase    phase = Phase::Work;
  uint8_t  preset = 1;
  uint8_t  cycle = 0;          // finished work blocks in this set of four
  uint8_t  pauses = 0;
  uint64_t totalMs = 0;        // length of the current block
  uint64_t endAt = 0;          // while running
  uint64_t leftMs = 0;         // while paused
  uint64_t pausedAt = 0;
  bool     extension = false;  // this block is a "+5 min"
  bool     logged = false;     // current work block already has a record
} ses;

int cursor = 0;                // selection on the current screen
int settingsCursor = 0;
int editPreset = 0, editField = 0;
bool editing = false;
float listScroll = 0;          // smooth scroll position in rows

bool screenOn = true;
uint64_t lastInput = 0, lastUser = 0, screenOffAt = 0, doneAt = 0;
uint8_t shiftX = 0, shiftY = 0;  // burn-in protection

anim::Tween slideT, popupT, bootT, freezeT, flashT;
int slideDir = 1;

uint64_t nowMs() { return esp_timer_get_time() / 1000; }   // keeps counting in light sleep

// =====================================================================
//  Screen power
// =====================================================================
void wakeScreen() {
  if (!screenOn) { oled.setPowerSave(0); screenOn = true; }
  lastInput = nowMs();
}
void sleepScreen() {
  if (!screenOn) return;
  anim::skipAll();
  oled.setPowerSave(1);
  screenOn = false;
  screenOffAt = nowMs();
}

void go(Screen s, int dir = 1) {
  screen = s;
  slideDir = dir;
  slideT.play(160);
}

// =====================================================================
//  Session logic
// =====================================================================
uint8_t phaseMinutes(Phase p) {
  const Preset& pr = cfg.presets[ses.preset];
  return p == Phase::Work ? pr.work : p == Phase::ShortBreak ? pr.shortBrk : pr.longBrk;
}

uint64_t remainingMs() {
  if (screen == Screen::Paused || (screen == Screen::ConfirmEnd && ses.pausedAt)) return ses.leftMs;
  uint64_t n = nowMs();
  return ses.endAt > n ? ses.endAt - n : 0;
}

void startBlock(Phase p, uint32_t minutes, bool extension = false) {
  ses.phase = p;
  ses.extension = extension;
  if (!extension) { ses.pauses = 0; if (p == Phase::Work) ses.logged = false; }
  ses.totalMs = (uint64_t)minutes * 60000;
  ses.endAt = nowMs() + ses.totalMs;
  ses.pausedAt = 0;
  wakeScreen();
  sound::play(SND_START);
  popupT.play(700);             // "FOCUS" / "BREAK" banner
  go(Screen::Timer);
}

void logWork(uint32_t sec, bool completed) {
  if (ses.extension && ses.logged) { store::extendLast(sec); return; }
  if (sec < 60) return;          // ignore accidental starts
  ses.logged = store::add(sec, phaseMinutes(Phase::Work), ses.preset, ses.pauses, completed);
}

void finishBlock() {
  if (ses.phase == Phase::Work) {
    logWork(ses.totalMs / 1000, true);
    if (!ses.extension) ses.cycle++;
  }
  wakeScreen();
  cursor = 0;
  doneAt = nowMs();
  flashT.play(1400);
  sound::play(ses.phase == Phase::Work ? SND_WORK_DONE : SND_BREAK_DONE);
  go(Screen::Done);
}

Phase nextPhase() {
  if (ses.phase != Phase::Work) return Phase::Work;
  return ses.cycle >= 4 ? Phase::LongBreak : Phase::ShortBreak;
}

void startNext() {
  if (ses.phase == Phase::LongBreak) ses.cycle = 0;
  Phase p = nextPhase();
  startBlock(p, phaseMinutes(p));
}

void pauseTimer() {
  ses.leftMs = remainingMs();
  ses.pausedAt = nowMs();
  ses.pauses++;
  cursor = 0;
  go(Screen::Paused);
}

void resumeTimer() {
  ses.endAt = nowMs() + ses.leftMs;
  ses.pausedAt = 0;
  go(Screen::Timer, -1);
}

void goHome() {
  cursor = cfg.lastPreset;
  go(Screen::Home, -1);
}

// Auto-start stops chaining if nobody has touched the knob for two hours.
bool autoStartActive() { return cfg.autoStart && nowMs() - lastUser < 2ULL * 60 * 60 * 1000; }

// Stop early, keeping whatever focus time was earned.
void endSession() {
  if (ses.phase == Phase::Work) {
    uint64_t left = ses.pausedAt ? ses.leftMs : remainingMs();
    logWork((ses.totalMs - left) / 1000, false);
  }
  ses.pausedAt = 0;
  goHome();
}

// Skip a break (or finish a work block early) from the pause menu.
void skipBlock() {
  if (ses.phase == Phase::Work) {
    logWork((ses.totalMs - ses.leftMs) / 1000, false);
    if (!ses.extension) ses.cycle++;
  }
  startNext();
}

// =====================================================================
//  Input
// =====================================================================
const int SETTINGS_COUNT = 11;
enum { S_SLEEP, S_BRIGHT, S_AUTO, S_BUZZ, S_PRESETS, S_STATS, S_PORTAL, S_FREEZE, S_ERASE, S_ABOUT, S_BACK };

int wrap(int v, int n) { return ((v % n) + n) % n; }

void openSettings(int at = 0) {
  settingsCursor = cursor = at;
  listScroll = max(0, min(at - 1, SETTINGS_COUNT - 4));
  go(Screen::Settings);
}

void selectSetting() {
  settingsCursor = cursor;
  switch (cursor) {
    case S_SLEEP:  cfg.sleepIdx = (cfg.sleepIdx + 1) % 5; store::saveSettings(); break;
    case S_BRIGHT: cfg.brightIdx = (cfg.brightIdx + 1) % 3;
                   oled.setContrast(BRIGHT_VALUES[cfg.brightIdx]); store::saveSettings(); break;
    case S_AUTO:   cfg.autoStart = !cfg.autoStart; store::saveSettings(); break;
    case S_BUZZ:   cfg.buzzer = !cfg.buzzer; store::saveSettings();
                   if (cfg.buzzer) sound::play(SND_START); else sound::stop(); break;
    case S_PRESETS: cursor = 0; listScroll = 0; go(Screen::PresetList); break;
    case S_STATS:  go(Screen::Stats); break;
    case S_PORTAL: if (portal::start()) go(Screen::Portal); break;
    case S_FREEZE: ir::freeze();              // sent first, so skipping never cancels it
                   freezeT.play(2200); sound::play(SND_FREEZE); go(Screen::Freeze); break;
    case S_ERASE:  cursor = 0; go(Screen::ConfirmErase); break;
    case S_ABOUT:  go(Screen::About); break;
    case S_BACK:   goHome(); break;
  }
}

uint8_t* presetField(int i, int f) {
  Preset& p = cfg.presets[i];
  return f == 0 ? &p.work : f == 1 ? &p.shortBrk : &p.longBrk;
}

void onRotate(int d) {
  switch (screen) {
    case Screen::Home:
      cursor = wrap(cursor + d, 3);
      slideDir = d > 0 ? 1 : -1;
      slideT.play(160);
      break;
    case Screen::Timer:       break;   // rotating just leaves zen mode
    case Screen::Paused:      cursor = wrap(cursor + d, 3); break;
    case Screen::Done:        cursor = wrap(cursor + d, 2); doneAt = nowMs(); break;
    case Screen::ConfirmEnd:
    case Screen::ConfirmErase: cursor = wrap(cursor + d, 2); break;
    case Screen::Settings:    cursor = constrain(cursor + d, 0, SETTINGS_COUNT - 1); break;
    case Screen::PresetList:  cursor = constrain(cursor + d, 0, 3); break;
    case Screen::PresetEdit:
      if (editing) {
        uint8_t* v = presetField(editPreset, editField);
        *v = constrain((int)*v + d, 1, 120);
      } else cursor = constrain(cursor + d, 0, 3);
      break;
    default: break;
  }
}

void onClick() {
  switch (screen) {
    case Screen::Home:
      ses.preset = cfg.lastPreset = cursor;
      ses.cycle = 0;
      store::saveSettings();
      startBlock(Phase::Work, phaseMinutes(Phase::Work));
      break;
    case Screen::Timer: pauseTimer(); break;
    case Screen::Paused:
      if (cursor == 0) resumeTimer();
      else if (cursor == 1) skipBlock();
      else endSession();
      break;
    case Screen::ConfirmEnd:
      if (cursor == 1) endSession();
      else if (ses.pausedAt) { cursor = 0; go(Screen::Paused, -1); }
      else go(Screen::Timer, -1);
      break;
    case Screen::Done:
      if (cursor == 0) startNext();
      else startBlock(ses.phase, 5, true);
      break;
    case Screen::Settings: selectSetting(); break;
    case Screen::PresetList:
      if (cursor == 3) openSettings(S_PRESETS);
      else { editPreset = cursor; cursor = 0; editing = false; listScroll = 0; go(Screen::PresetEdit); }
      break;
    case Screen::PresetEdit:
      if (cursor == 3) { cursor = editPreset; go(Screen::PresetList, -1); }
      else {
        editField = cursor;
        editing = !editing;
        if (!editing) store::saveSettings();
      }
      break;
    case Screen::ConfirmErase:
      if (cursor == 1) store::erase();
      openSettings(S_ERASE);
      break;
    case Screen::Stats:  openSettings(S_STATS); break;
    case Screen::About:  openSettings(S_ABOUT); break;
    case Screen::Portal: portal::stop(); openSettings(S_PORTAL); break;
    default: break;
  }
}

void onLong() {
  switch (screen) {
    case Screen::Home: openSettings(); break;
    case Screen::Timer:
    case Screen::Paused: cursor = 0; go(Screen::ConfirmEnd); break;
    case Screen::Done: goHome(); break;
    case Screen::Settings: goHome(); break;
    case Screen::PresetList: openSettings(S_PRESETS); break;
    case Screen::PresetEdit:
      if (editing) store::saveSettings();
      editing = false; cursor = editPreset; go(Screen::PresetList, -1); break;
    case Screen::ConfirmEnd:
      if (ses.pausedAt) { cursor = 0; go(Screen::Paused, -1); } else go(Screen::Timer, -1);
      break;
    case Screen::ConfirmErase: openSettings(S_ERASE); break;
    case Screen::Stats: openSettings(S_STATS); break;
    case Screen::About: openSettings(S_ABOUT); break;
    case Screen::Portal: portal::stop(); openSettings(S_PORTAL); break;
    default: break;
  }
}

void handleInput() {
  int rot = input::readRotation();
  Btn b = input::readButton();
  if (!rot && b == Btn::None) return;
  lastUser = nowMs();

  if (!screenOn) {                       // a press only wakes; turning is ignored
    if (b != Btn::None) { wakeScreen(); input::swallowPress(); }
    return;
  }
  lastInput = nowMs();
  sound::stop();

  // Skip whatever is animating, then carry out the action.
  anim::skipAll();
  if (screen == Screen::Boot) { goHome(); anim::skipAll(); }
  if (screen == Screen::Freeze) {        // any input jumps out of the cutscene
    openSettings(S_FREEZE);
    anim::skipAll();
    if (b != Btn::None) input::swallowPress();
    if (rot) onRotate(rot);
    return;
  }
  if (rot) onRotate(rot);
  if (b == Btn::Click) onClick();
  else if (b == Btn::Long) onLong();
}

// =====================================================================
//  Drawing
// =====================================================================
// Every helper adds the pixel shift, so call these instead of oled.* directly.
void text(int x, int y, const char* s) { oled.drawStr(x + shiftX, y + shiftY, s); }
void centered(int y, const char* s, int dx = 0) { text((126 - oled.getStrWidth(s)) / 2 + dx, y, s); }
void box(int x, int y, int w, int h) { if (w > 0 && h > 0) oled.drawBox(x + shiftX, y + shiftY, w, h); }
void frame(int x, int y, int w, int h) { oled.drawFrame(x + shiftX, y + shiftY, w, h); }

void fontSmall() { oled.setFont(u8g2_font_6x10_tf); }
void fontTiny()  { oled.setFont(u8g2_font_5x7_tf); }
void fontTitle() { oled.setFont(u8g2_font_helvB12_tr); }
void fontBig()   { oled.setFont(u8g2_font_logisoso32_tn); }

int slideOffset(int amount) { return (int)((1.0f - slideT.p()) * amount) * slideDir; }

void drawBoot() {
  float p = bootT.p();
  fontTitle();
  centered(34 - (int)((1 - p) * 10), "flow32");
  int w = (int)(70 * p);
  box(63 - w / 2, 44, w, 2);
}

void drawHome() {
  int dx = slideOffset(100);
  const Preset& pr = cfg.presets[cursor];
  char buf[24];
  fontTitle();
  centered(16, PRESET_NAMES[cursor], dx);
  fontBig();
  snprintf(buf, sizeof buf, "%u", pr.work);
  centered(52, buf, dx);
  fontTiny();
  snprintf(buf, sizeof buf, "%um", pr.shortBrk);
  text(4 + dx, 34, "short"); text(4 + dx, 44, buf);
  snprintf(buf, sizeof buf, "%um", pr.longBrk);
  text(104 + dx, 34, "long"); text(104 + dx, 44, buf);
  for (int i = 0; i < 3; i++) box(52 + i * 10 + (i == cursor ? 0 : 1), 58 + (i == cursor ? 0 : 1),
                                   i == cursor ? 5 : 3, i == cursor ? 5 : 3);
}

const char* phaseName(Phase p) {
  return p == Phase::Work ? "Focus" : p == Phase::ShortBreak ? "Short break" : "Long break";
}

void clockText(char* buf, size_t n, uint64_t ms) {
  uint32_t s = (ms + 999) / 1000;
  snprintf(buf, n, "%02lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}

void drawCycleDots(int y) {
  for (int i = 0; i < 4; i++) {
    int x = 49 + i * 9;
    if (i < ses.cycle) box(x, y, 5, 5); else frame(x, y, 5, 5);
  }
}

void drawTimer() {
  char buf[16];
  uint64_t left = remainingMs();
  clockText(buf, sizeof buf, left);

  if (popupT.running()) {                       // phase banner, skippable
    float p = popupT.p();
    fontTitle();
    centered(38, phaseName(ses.phase), (int)((1 - p) * 60));
    int w = (int)(100 * p);
    box(63 - w / 2, 46, w, 2);
    return;
  }

  bool zen = nowMs() - lastInput > ZEN_AFTER_MS;
  fontBig();
  centered(zen ? 44 : 46, buf, slideOffset(30));

  if (zen) {                                    // a slow wave, nothing else
    float t = millis() / 700.0f;
    for (int x = 0; x < 124; x += 2) {
      int y = 56 + (int)(3.0f * sinf(x / 14.0f + t));
      box(x, y, 1, 1);
    }
    return;
  }
  fontSmall();
  text(0, 9, phaseName(ses.phase));
  text(126 - oled.getStrWidth(PRESET_NAMES[ses.preset]), 9, PRESET_NAMES[ses.preset]);
  float done = ses.totalMs ? 1.0f - (float)left / ses.totalMs : 0;
  frame(0, 51, 126, 4);
  box(0, 51, (int)(126 * done), 4);
  drawCycleDots(57);
}

void drawButtons(const char* const* labels, int n, int y) {
  fontSmall();
  int w = 126 / n;
  for (int i = 0; i < n; i++) {
    int tx = i * w + (w - oled.getStrWidth(labels[i])) / 2;
    if (i == cursor) { oled.drawRBox(i * w + 1 + shiftX, y - 10 + shiftY, w - 2, 14, 3); oled.setDrawColor(0); }
    text(tx, y, labels[i]);
    oled.setDrawColor(1);
  }
}

void drawPaused() {
  char buf[16];
  clockText(buf, sizeof buf, ses.leftMs);
  fontSmall();
  centered(10, "Paused");
  fontBig();
  if ((millis() / 800) % 4 != 3) centered(44, buf);   // gentle blink
  const char* labels[3] = {"Resume", ses.phase == Phase::Work ? "Finish" : "Skip", "End"};
  drawButtons(labels, 3, 59);
}

void drawConfirm(const char* title, const char* sub, const char* no, const char* yes) {
  fontTitle();
  centered(20, title, slideOffset(40));
  fontSmall();
  centered(34, sub);
  const char* labels[2] = {no, yes};
  drawButtons(labels, 2, 56);
}

void drawDone() {
  fontTitle();
  centered(18, ses.phase == Phase::Work ? "Nice work" : "Break over", slideOffset(40));
  fontSmall();
  Phase n = nextPhase();
  char buf[32];
  if (autoStartActive()) {
    int s = 5 - (int)((nowMs() - doneAt) / 1000);
    snprintf(buf, sizeof buf, "%s in %d", phaseName(n), max(s, 0));
  } else snprintf(buf, sizeof buf, "Next: %s %um", phaseName(n), phaseMinutes(n));
  centered(32, buf);
  drawCycleDots(37);
  const char* labels[2] = {"Start", "+5 min"};
  drawButtons(labels, 2, 58);
}

// Scrolling list used by settings and preset menus. Four rows are visible.

void drawList(const char* title, int count, RowFn row) {
  const int VISIBLE = 4;
  // first visible row that keeps the selection on screen, then ease toward it
  static int top = 0;
  if (cursor < top) top = cursor;
  if (cursor >= top + VISIBLE) top = cursor - VISIBLE + 1;
  top = constrain(top, 0, max(0, count - VISIBLE));
  float target = top;
  listScroll += (target - listScroll) * (slideT.running() ? 1.0f : 0.45f);
  if (fabsf(target - listScroll) < 0.05f) listScroll = target;

  fontSmall();
  int dx = slideOffset(40);
  for (int i = 0; i < count; i++) {
    int y = 13 + (int)((i - listScroll) * 13);
    if (y < 8 || y > 60) continue;
    char label[24] = "", value[10] = "";
    row(i, label, value, sizeof value);
    if (i == cursor) { oled.drawRBox(shiftX, y + shiftY, 121, 12, 2); oled.setDrawColor(0); }
    text(4 + dx, y + 9, label);
    text(117 - oled.getStrWidth(value) + dx, y + 9, value);
    oled.setDrawColor(1);
  }
  if (count > VISIBLE) {                        // scrollbar
    int h = 51 * VISIBLE / count;
    int y = 13 + (int)((51 - h) * listScroll / (count - VISIBLE));
    box(124, y, 2, h);
  }
  oled.setDrawColor(0); box(0, 0, 127, 12); oled.setDrawColor(1);   // header mask
  centered(9, title);
  box(0, 11, 126, 1);
}

void settingsRow(int i, char* label, char* value, size_t n) {
  static const char* const NAMES[SETTINGS_COUNT] = {"Sleep after", "Brightness", "Auto-start",
    "Buzzer", "Edit presets", "Stats", "Web portal", "Freeze Ray", "Erase history", "About", "Back"};
  strcpy(label, NAMES[i]);
  if (i == S_SLEEP) snprintf(value, n, "%s", SLEEP_NAMES[cfg.sleepIdx]);
  if (i == S_BRIGHT) snprintf(value, n, "%s", BRIGHT_NAMES[cfg.brightIdx]);
  if (i == S_AUTO) snprintf(value, n, "%s", cfg.autoStart ? "On" : "Off");
  if (i == S_BUZZ) snprintf(value, n, "%s", cfg.buzzer ? "On" : "Off");
}

void presetRow(int i, char* label, char* value, size_t n) {
  strcpy(label, i < 3 ? PRESET_NAMES[i] : "Back");
  if (i < 3) snprintf(value, n, "%u/%u/%u", cfg.presets[i].work, cfg.presets[i].shortBrk, cfg.presets[i].longBrk);
}

void editRow(int i, char* label, char* value, size_t n) {
  static const char* const NAMES[4] = {"Work", "Short break", "Long break", "Back"};
  strcpy(label, NAMES[i]);
  if (i < 3) snprintf(value, n, (editing && i == editField) ? "<%um>" : "%um", *presetField(editPreset, i));
}

void drawStats() {
  char buf[32];
  fontSmall();
  centered(9, "Stats");
  box(0, 11, 126, 1);
  text(0, 24, "Since power-on");
  snprintf(buf, sizeof buf, "%lu done, %lu min", (unsigned long)store::bootCount, (unsigned long)(store::bootSec / 60));
  text(8, 35, buf);
  text(0, 48, "All time");
  snprintf(buf, sizeof buf, "%lu done, %luh %lum", (unsigned long)store::totalCount,
           (unsigned long)(store::totalSec / 3600), (unsigned long)(store::totalSec / 60 % 60));
  text(8, 59, buf);
}

void drawAbout() {
  int dx = slideOffset(60);
  fontTitle();
  centered(20, "flow32", dx);
  fontSmall();
  centered(36, "Built by Kamil", dx);
  fontTiny();
  centered(50, "distraction-free focus", dx);
  centered(61, "press to go back");
}

void drawPortal() {
  fontSmall();
  centered(9, "Web portal");
  box(0, 11, 126, 1);
  text(0, 24, "1 Join Wi-Fi: flow32");
  text(0, 36, "2 Open 192.168.4.1");
  char buf[24];
  snprintf(buf, sizeof buf, "Connected: %d", portal::clients());
  text(0, 48, buf);
  fontTiny();
  centered(62, "press to close");
}

// Charge-up, beam, then frost creeping over the screen.
void drawFreeze() {
  float p = freezeT.linear();
  if (p < 0.3f) {
    int r = 2 + (int)(p / 0.3f * 10);
    oled.drawCircle(20 + shiftX, 32 + shiftY, r);
    oled.drawDisc(20 + shiftX, 32 + shiftY, r / 3);
    fontSmall();
    text(44, 36, "Charging...");
  } else if (p < 0.6f) {
    int len = (int)((p - 0.3f) / 0.3f * 120);
    oled.drawDisc(8 + shiftX, 32 + shiftY, 6);
    box(12, 29, len, 6);
    for (int x = 16; x < len; x += 12) {
      int j = (millis() / 40 + x) % 2 ? -7 : 6;
      box(x, 32 + j, 3, 1);
      box(x + 1, 31 + j, 1, 3);
    }
  } else {
    float k = min(1.0f, (p - 0.6f) / 0.3f);
    int flakes = (int)(k * 26);
    for (int i = 0; i < flakes; i++) {          // fixed pseudo-random positions
      int x = (i * 47 + 5) % 120 + 3, y = (i * 29 + 7) % 58 + 3, s = 2 + i % 2;
      oled.drawLine(x - s + shiftX, y + shiftY, x + s + shiftX, y + shiftY);
      oled.drawLine(x + shiftX, y - s + shiftY, x + shiftX, y + s + shiftY);
      oled.drawPixel(x - 1 + shiftX, y - 1 + shiftY);
      oled.drawPixel(x + 1 + shiftX, y + 1 + shiftY);
    }
    oled.setDrawColor(0); box(24, 20, 80, 22); oled.setDrawColor(1);
    frame(24, 20, 80, 22);
    fontTitle();
    centered(37, "Frozen!");
  }
}

void render() {
  uint32_t minute = millis() / 60000;
  shiftX = minute % 2;
  shiftY = (minute / 2) % 2;
  oled.clearBuffer();
  oled.setDrawColor(1);
  switch (screen) {
    case Screen::Boot:       drawBoot(); break;
    case Screen::Home:       drawHome(); break;
    case Screen::Timer:      drawTimer(); break;
    case Screen::Paused:     drawPaused(); break;
    case Screen::ConfirmEnd: drawConfirm("End session?", "Focus time is saved", "Keep", "End"); break;
    case Screen::Done:       drawDone(); break;
    case Screen::Settings:   drawList("Settings", SETTINGS_COUNT, settingsRow); break;
    case Screen::PresetList: drawList("Edit presets", 4, presetRow); break;
    case Screen::PresetEdit: drawList(PRESET_NAMES[editPreset], 4, editRow); break;
    case Screen::Stats:      drawStats(); break;
    case Screen::About:      drawAbout(); break;
    case Screen::Portal:     drawPortal(); break;
    case Screen::ConfirmErase: drawConfirm("Erase history?", "This can't be undone", "Keep", "Erase"); break;
    case Screen::Freeze:     drawFreeze(); break;
  }
  if (screen == Screen::Done && flashT.running() && ((int)(flashT.linear() * 8) % 2 == 0)) {
    oled.setDrawColor(2);                        // XOR flash
    oled.drawBox(0, 0, 128, 64);
    oled.setDrawColor(1);
  }
  oled.sendBuffer();
}

// =====================================================================
//  Power
// =====================================================================
void deepSleep() {
  oled.setPowerSave(1);
  sound::stop();
  rtc_gpio_pullup_en((gpio_num_t)PIN_ENC_SW);
  rtc_gpio_pulldown_dis((gpio_num_t)PIN_ENC_SW);
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_ENC_SW, 0);
  esp_deep_sleep_start();                        // reboots on wake
}

// Sleeps until the knob is pressed or `ms` passes (0 = no timer).
void lightSleep(uint64_t ms) {
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  gpio_wakeup_enable((gpio_num_t)PIN_ENC_SW, GPIO_INTR_LOW_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  if (ms) esp_sleep_enable_timer_wakeup(ms * 1000ULL);
  esp_light_sleep_start();
  bool pressed = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO;
  gpio_wakeup_disable((gpio_num_t)PIN_ENC_SW);
  if (pressed) { wakeScreen(); input::swallowPress(); }
}

void powerManagement() {
  uint64_t now = nowMs();
  bool busyScreen = screen == Screen::Boot || screen == Screen::Freeze;

  if (screenOn) {
    if (!busyScreen && now - lastInput > (uint64_t)SLEEP_SECS[cfg.sleepIdx] * 1000) sleepScreen();
    return;
  }
  if (portal::active || sound::playing() || input::busy()) return;

  uint64_t offFor = now - screenOffAt;
  switch (screen) {
    case Screen::Timer: {
      uint64_t left = remainingMs();
      if (left > 50) lightSleep(left);
      break;
    }
    case Screen::Paused:
      lightSleep(PAUSE_GIVE_UP_MS);
      break;
    case Screen::Done:
      if (autoStartActive()) break;              // stay awake for the countdown
      if (offFor >= DEEP_SLEEP_MS) deepSleep();
      else lightSleep(DEEP_SLEEP_MS - offFor);
      break;
    default:
      if (ses.pausedAt) lightSleep(PAUSE_GIVE_UP_MS);   // confirm dialog over a pause
      else if (screen == Screen::ConfirmEnd) lightSleep(max<uint64_t>(remainingMs(), 100));
      else if (offFor >= DEEP_SLEEP_MS) deepSleep();
      else lightSleep(DEEP_SLEEP_MS - offFor);
      break;
  }
}

// Things that happen on their own.
void updateEvents() {
  uint64_t now = nowMs();
  bool running = screen == Screen::Timer || (screen == Screen::ConfirmEnd && !ses.pausedAt);
  if (running && now >= ses.endAt) finishBlock();

  if (screen == Screen::Done && autoStartActive() && now - doneAt >= 5000) onClick();

  if (ses.pausedAt && (screen == Screen::Paused || screen == Screen::ConfirmEnd)
      && now - ses.pausedAt >= PAUSE_GIVE_UP_MS) {
    endSession();
  }
  if (screen == Screen::Boot && !bootT.running()) goHome();
  if (screen == Screen::Freeze && !freezeT.running()) openSettings(S_FREEZE);

  if (portal::timedOut()) {
    portal::stop();
    if (screen == Screen::Portal) openSettings(S_PORTAL);
  }
}

// =====================================================================
void setup() {
  Serial.begin(115200);
  bool fromSleep = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0;
  rtc_gpio_deinit((gpio_num_t)PIN_ENC_SW);

  store::begin();
  sound::begin();
  ir::begin();
  input::begin();
  if (fromSleep) input::swallowPress();

  oled.setBusClock(400000);
  oled.begin();
  oled.setContrast(BRIGHT_VALUES[cfg.brightIdx]);

  lastInput = nowMs();
  cursor = cfg.lastPreset < 3 ? cfg.lastPreset : 1;
  if (fromSleep) screen = Screen::Home;
  else bootT.play(900);
}

void loop() {
  handleInput();
  updateEvents();
  sound::update();
  portal::update();

  static uint32_t lastFrame = 0;
  bool calm = screen == Screen::Timer && !popupT.running() && !slideT.running();
  uint32_t interval = calm ? 100 : 25;           // fewer redraws while focusing
  static uint32_t lastGen = 0;
  if (screenOn && (millis() - lastFrame >= interval || lastGen != anim::generation)) {
    lastFrame = millis();
    lastGen = anim::generation;
    render();
  }
  powerManagement();
  delay(2);                                      // yield; never used for animation
}
