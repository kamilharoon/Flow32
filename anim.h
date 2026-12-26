#pragma once
#include <Arduino.h>

// All animation is computed from the clock, never with delay().
// skipAll() makes every running tween report its final value at once.
namespace anim {
  uint32_t generation = 0;
  void skipAll() { generation++; }

  struct Tween {
    uint32_t start = 0, gen = 0xFFFFFFFF;
    uint16_t dur = 1;
    void play(uint16_t ms) { start = millis(); dur = ms; gen = generation; }
    // 0..1 with ease-out
    float p() const {
      if (gen != generation) return 1.0f;
      uint32_t t = millis() - start;
      if (t >= dur) return 1.0f;
      float k = 1.0f - (float)t / dur;
      return 1.0f - k * k * k;
    }
    // 0..1 without easing
    float linear() const {
      if (gen != generation) return 1.0f;
      uint32_t t = millis() - start;
      return t >= dur ? 1.0f : (float)t / dur;
    }
    bool running() const { return linear() < 1.0f; }
  };
}
