#pragma once
#include <Arduino.h>

// ---------- Pins ----------
constexpr uint8_t PIN_SDA    = 21;
constexpr uint8_t PIN_SCL    = 22;
constexpr uint8_t PIN_ENC_A  = 32;   // CLK
constexpr uint8_t PIN_ENC_B  = 33;   // DT
constexpr uint8_t PIN_ENC_SW = 25;   // push switch, wake pin
constexpr uint8_t PIN_IR     = 26;
constexpr uint8_t PIN_BUZZER = 27;

// ---------- Hardware options ----------
constexpr int  ENC_STEPS_PER_DETENT = 4;      // use 2 if one click moves only every other time
constexpr bool ENC_REVERSE          = false;  // true if rotation feels backwards
constexpr bool BUZZER_PASSIVE       = true;   // false for an "active" buzzer (beeps on DC)

// ---------- Web portal ----------
constexpr char     WIFI_NAME[]     = "flow32";          // open network
constexpr uint32_t PORTAL_IDLE_MS  = 5UL * 60 * 1000;   // auto off

// ---------- Timing ----------
constexpr uint32_t LONG_PRESS_MS     = 600;
constexpr uint32_t ZEN_AFTER_MS      = 6000;              // hide details on the timer
constexpr uint32_t DEEP_SLEEP_MS     = 10UL * 60 * 1000;  // screen off + no session
constexpr uint32_t PAUSE_GIVE_UP_MS  = 60UL * 60 * 1000;  // end a forgotten pause
