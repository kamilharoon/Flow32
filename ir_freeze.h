#pragma once
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include "config.h"

// Captured Carrier AC frame (decoded as UNKNOWN, 0x8705ED4C, 74 bits)
const uint16_t FREEZE_RAW[] = {
  8394,4106, 456,578, 452,580, 454,1486, 456,1486, 456,578, 454,580, 452,1486, 456,1486,
  454,1486, 456,1486, 456,1486, 454,580, 452,578, 454,578, 454,1486, 454,1486, 456,578,
  454,578, 454,1486, 454,1486, 454,578, 454,578, 454,580, 452,1486, 456,580, 452,580,
  454,1486, 456,578, 452,580, 454,1486, 456,578, 454,578, 454,1486, 454,1484, 456,1486,
  456,1486, 454,1486, 456,1486, 454,1486, 454,1484, 456,580, 454,578, 454,578, 454,578,
  454,580, 452,580, 454,578, 454,578, 454,578, 454,580, 452,580, 452,580, 454,578,
  454,578, 454,580, 452,580, 454,578, 454,580, 454,1484, 456,578, 454,580, 454,578,
  454,1486, 454,578, 454,578, 454,1486, 456,1486, 456,1486, 456,578, 454,1486, 456,578,
  454,578, 454};
constexpr uint16_t FREEZE_LEN = sizeof(FREEZE_RAW) / sizeof(FREEZE_RAW[0]);
static_assert(FREEZE_LEN == 147, "IR frame must have 147 entries");

namespace ir {
  IRsend tx(PIN_IR);
  void begin() { tx.begin(); digitalWrite(PIN_IR, LOW); }
  void freeze() { tx.sendRaw(FREEZE_RAW, FREEZE_LEN, 38); }   // 38 kHz carrier
}
