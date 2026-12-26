#pragma once
#include "config.h"

enum class Btn : uint8_t { None, Down, Click, Long };

namespace input {
  volatile int16_t quarterSteps = 0;
  volatile uint8_t encState = 0;

  // Quadrature table: invalid (bouncing) transitions count as zero.
  void IRAM_ATTR isr() {
    static const DRAM_ATTR int8_t TABLE[16] = {0,-1,1,0, 1,0,0,-1, -1,0,0,1, 0,1,-1,0};
    encState = ((encState << 2) | (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B)) & 0x0F;
    quarterSteps = quarterSteps + TABLE[encState];
  }

  bool rawDown = false, stableDown = false, longSent = false, swallow = false;
  uint32_t changedAt = 0, downAt = 0;

  void attach() {
    encState = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
    attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), isr, CHANGE);
    attachInterrupt(digitalPinToInterrupt(PIN_ENC_B), isr, CHANGE);
  }

  // Ignore the current press entirely (used for the wake-up press).
  void swallowPress() {
    swallow = true;
    stableDown = rawDown = digitalRead(PIN_ENC_SW) == LOW;
  }

  void begin() {
    pinMode(PIN_ENC_A, INPUT_PULLUP);
    pinMode(PIN_ENC_B, INPUT_PULLUP);
    pinMode(PIN_ENC_SW, INPUT_PULLUP);
    attach();
  }

  int readRotation() {
    noInterrupts();
    int d = quarterSteps / ENC_STEPS_PER_DETENT;
    quarterSteps = quarterSteps - d * ENC_STEPS_PER_DETENT;
    interrupts();
    return ENC_REVERSE ? -d : d;
  }

  Btn readButton() {
    uint32_t now = millis();
    bool down = digitalRead(PIN_ENC_SW) == LOW;
    if (down != rawDown) { rawDown = down; changedAt = now; }
    if (now - changedAt >= 15 && rawDown != stableDown) {
      stableDown = rawDown;
      if (stableDown) { downAt = now; longSent = false; return swallow ? Btn::None : Btn::Down; }
      bool wasSwallowed = swallow;
      swallow = false;
      return (wasSwallowed || longSent) ? Btn::None : Btn::Click;
    }
    if (swallow && !stableDown && !rawDown) swallow = false;
    if (stableDown && !longSent && !swallow && now - downAt >= LONG_PRESS_MS) {
      longSent = true;
      return Btn::Long;
    }
    return Btn::None;
  }

  bool busy() { return rawDown || stableDown; }
}
