#pragma once
#include "config.h"
#include "storage.h"

// Non-blocking beeper. A melody is {frequency, ms} pairs ending in {0,0}; frequency 1 = rest.
struct Note { uint16_t hz, ms; };

const Note SND_START[] = {{1319, 60}, {1760, 90}, {0, 0}};
const Note SND_WORK_DONE[] = {{1047, 120}, {1319, 120}, {1568, 120}, {2093, 260}, {1, 250},
                              {1568, 120}, {2093, 260}, {0, 0}};
const Note SND_BREAK_DONE[] = {{2093, 110}, {1, 90}, {2093, 110}, {1, 90}, {1568, 240}, {0, 0}};
const Note SND_FREEZE[] = {{2637, 60}, {2349, 60}, {2093, 60}, {1760, 60}, {1568, 60},
                           {1319, 60}, {1047, 220}, {0, 0}};

namespace sound {
  const Note* cur = nullptr;
  uint32_t noteAt = 0;

  void output(uint16_t hz) {
    if (BUZZER_PASSIVE) {
      if (hz > 1) tone(PIN_BUZZER, hz);
      else { noTone(PIN_BUZZER); digitalWrite(PIN_BUZZER, LOW); }
    } else {
      digitalWrite(PIN_BUZZER, hz > 1 ? HIGH : LOW);
    }
  }
  void begin() { pinMode(PIN_BUZZER, OUTPUT); digitalWrite(PIN_BUZZER, LOW); }
  void stop() { if (cur) { cur = nullptr; output(0); } }
  void play(const Note* melody) {
    if (!cfg.buzzer) return;
    cur = melody;
    noteAt = millis();
    output(cur->hz);
  }
  void update() {
    if (!cur || millis() - noteAt < cur->ms) return;
    cur++;
    noteAt = millis();
    if (cur->hz == 0) stop();
    else output(cur->hz);
  }
  bool playing() { return cur != nullptr; }
}
