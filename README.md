# flow32
Built by Kamil

## Install
1. Arduino IDE, "esp32 by Espressif Systems" board package, board **ESP32 Dev Module**.
2. Library Manager: **U8g2** and **IRremoteESP8266** (2.9.0).
3. Keep every file in one folder named `flow32`, open `flow32.ino`, upload.
   Default partition scheme (with SPIFFS) is needed: history lives there.

## Wiring
| Part | Pin |
|---|---|
| OLED SCK / SDA | GPIO 22 / 21 |
| Encoder CLK / DT / SW | GPIO 32 / 33 / 25 |
| IR SIG | GPIO 26 |
| Buzzer + (or module SIG) | GPIO 27 |
Buzzer minus goes to GND. A buzzer drawing more than about 20 mA, or a bare IR LED, needs a transistor.

## Controls
- Home: turn to pick a preset, press to start, hold for Settings.
- Timer: press to pause (then Resume / Skip or Finish / End), hold to end.
- Finished: turn for Start or +5 min, press to choose, hold for Home.
- Screen off: press to wake. Turning does nothing.

## Web portal
Settings > Web portal, join Wi-Fi `flow32`, open http://192.168.4.1
Opening the page also sets the clock. Sessions from the current power-on get dated then.
If you unplug the device before ever opening the page, those sessions show as "Undated".
The network is open, so anyone nearby can read the history while the portal is on.
It closes after 5 minutes without a page request.

## Tuning (config.h)
- `ENC_REVERSE`, `ENC_STEPS_PER_DETENT` if the knob behaves oddly.
- `BUZZER_PASSIVE = false` for an active buzzer.

## Notes
- Work sessions of at least 1 minute are stored (up to 2000; oldest dropped after that).
- Auto-start stops after 2 hours with no knob input.
- A forgotten pause is ended and saved after 1 hour.
