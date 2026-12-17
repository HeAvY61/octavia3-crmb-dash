# The sketch

Open `Dashboard_5B.ino` in the Arduino IDE, or run `build.ps1`. The connections, the versions of the libraries and the board options are in the [README of the project](../README.md).

## Pages

| Page | How to open it |
| --- | --- |
| Main page: rev counter, speed, gear, 8 values, 7 warning lights | start page |
| Car: water, battery, oil, DPF, exhaust temperatures | swipe left, or touch the right quarter of the main page |
| Trip: now, A, B, history | swipe down on a main page |
| Status: the recognised car, ECU, session, CAN, card, clock | swipe up on a main page |
| Connection: Wi-Fi, the PC, live, logs, versions | swipe right on the main page, or Settings |
| Engine, DPF, EGT, with the tables of limits | the "i" buttons on Car |
| Regenerations, Card, Listening, Settings | Menu |
| Choice of values, board load, date and time, language, Demo, brightness | Settings |

On the other pages a swipe or a touch on an empty place does nothing: "Back", "Menu" and "Home", at the top, leave them. The list of networks moves with a swipe up or down.

## Changing it

- **What a page shows:** [src/config.h](src/config.h). One word changes a value.
- **The pages:** the table in [src/ui/pages.h](src/ui/pages.h); each page has its own file in `src/ui/`.
- **The texts:** English in the code, Romanian in [src/ui_text_ro.h](src/ui_text_ro.h).
- **The tests:** `python tests/run_tests.py`.

## Hardware notes

- The microSD card uses GPIO12, so the usual dimming of the light is not available; see [Brightness](../docs/en/V13.0.md#brightness).
- The clock is a PCF85063A; it keeps the time without power.
- The output of the buzzer (DO0 of the expander) is off until a buzzer is fitted.
