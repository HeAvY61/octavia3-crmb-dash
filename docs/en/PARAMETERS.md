# Requests and formulas

Romana: [PARAMETRI.md](../ro/PARAMETRI.md). Engines: 2.0 TDI CRMB (EA288), Bosch EDC17C64, MQB; and 1.6 TDI CXXB, driven once, on 17.12.2026.

The gateway of the car does not send these values by itself. The board asks, the engine ECU answers. It asks on `7DF` (Mode 01) or `7E0` (the others); the answers come on `7E8`, at 500 kbit/s. The computer of the automatic gearbox answers the standard requests too, at `7E9`; the board uses only the fact that it answers.

`A`, `B`, `C`... are the data bytes of the answer. `u16` = 256 x A + B; `s16` is the same with a sign; `u32` has 4 bytes.

## How sure we are

| Word | Meaning |
| --- | --- |
| **confirmed** | the answer and its meaning were checked on a car |
| **answers** | the ECU answers and the value is plausible, but it was not compared with VCDS at the same moment |
| **not asked** | another identifier of the same value answered first |
| **refused** | this ECU answers `7F 22 31`, also in the extended session |
| **not tried** | taken from a list, never asked on a car |

## Standard values, Mode 01

| PID | Value | Formula | Unit |
| --- | --- | --- | --- |
| `01` | number of stored faults | A and 7F | |
| `04` | engine load | A x 100 / 255 | % |
| `05`, `0F` | water, intake air | A - 40 | C |
| `0B` | intake pressure, absolute | A | kPa |
| `0C` | engine speed | u16 / 4 | rpm |
| `0D` | road speed | A | km/h |
| `10` | air flow | u16 / 100 | g/s |
| `11`, `4C` | throttle, measured and asked | A x 100 / 255 | % |
| `1F` | time since the engine started | u16 | s |
| `21`, `31` | distance with the engine lamp on; since the faults were cleared | u16 | km |
| `23` | fuel rail pressure | u16 / 10 | bar |
| `30` | warm-ups since the faults were cleared | A | |
| `33` | outside pressure | A | kPa |
| `24` | lambda, sensor 1, where `34` is missing (the CXXB); announced, the answer was not seen yet | u16 x scale / 65535 | |
| `34`, `35` | lambda, sensors 1 and 2 | u16 x scale / 65535; the scale is byte A of `4F`, usually 2 | |
| `42` | voltage at the ECU | u16 / 1000 | V |
| `46` | outside air | A - 40 | C |
| `49` | accelerator pedal | A x 100 / 255 | % |
| `62`, `63` | torque; reference torque | A - 125; u16 | %; Nm |
| `67` | coolant, sensor 2 | C - 40 | C |
| `69` | EGR, asked and measured | B, C x 100 / 255 | % |
| `77` | charge air after the cooler, 2 sensors | B - 40, C - 40 | C |
| `78` | exhaust temperatures | sensor 1: bytes B, C; sensor 3: F, G; sensor 4: H, I; each u16 / 10 - 40 | C |
| `8B` | state of the regeneration | see `src/obd_extra.h`; **confirmed** on a drive, with a real regeneration | |

The board also asks which PIDs exist (`00`, `20`, `40`, `60`, `80`). The CRMB does not announce `2F` (fuel level), `5C` (oil), `7A` (DPF pressure) and `7C` (DPF temperatures). The CXXB does not announce these either, nor `34`, `62`, `63`, `69`; in `78` it has the sensors 1, 2 and 3.

## Values of the particle filter, service 22

| Value | Identifier | Formula | Unit | On the CRMB | On the CXXB | Source |
| --- | --- | --- | --- | --- | --- | --- |
| Calculated soot | `114F` | u16 / 100 | g | answers | not asked | T6, WC, YG |
| | `2609`, `208B` | s16 / 100; u16 / 100 | g | refused | `2609` refused; **`208B` answers** | G7, T6 |
| Measured soot | `114E` | s16 / 100 | g | answers | not asked | G7 |
| | `1ABE`, `208C` | s16 / 100 | g | refused | `1ABE` refused; **`208C` answers** | G7, T6 |
| Ash | `178C` | u16 / 10 | g | answers | not asked | T6, WC |
| | `406C` | u16 / 100 | g | refused | **answers** | T6 |
| Distance since the regeneration | `1156` | u32 / 1000 | km | answers | not asked | G7, YG |
| | `1ABA`, `208D` | u16 / 10 | km | refused | `1ABA` refused; **`208D` answers** | G7, T6 |
| Pressure over the filter | `14F5` | s16 minus the offset read with the engine stopped | hPa | answers; rises with the engine speed; scale of 1 hPa not yet compared | refused | G7 |
| EGT 4 | `10F9` | u16 / 10 - 273.1 | C | answers; shows 0 C with the engine off | always `7F 96`: no sensor | G7, T6, WC |
| EGT 3 | `11B2` | u16 / 10 - 273.1 | C | used only if `78` gives nothing | not asked | G7, T6, WC |
| Regeneration lock | `1AC8` | A | | refused | refused | G7 |
| Oil temperature | `11BE` | u16 / 10 - 273.1 | C | answers | refused | G7 |

The program tries the identifiers of a value in the order of `CANDIDATES`, in `src/obd/tables.h`, and keeps the first one that answers.

## Who the car is, and the other computers (V13.9)

Read-only requests, each one always with the same bytes. The first two are sent once after the engine answers; without an answer they are tried three times and then left until the next start.

| Value | Request | To | Formula | State | Source |
| --- | --- | --- | --- | --- | --- |
| Engine code | `22 F1AD` | `7E0` | 4 letters | seen answered to VCDS on the CRMB; not asked by the board on a car yet | a capture of our own |
| VIN | `09 02` | `7DF` | 17 characters, read on the board: make, model, year | seen answered to VCDS on the CRMB; not asked by the board on a car yet | SAE J1979 |
| Oil temperature | `22 202F` | `714`, instrument cluster | A - 58 C; `FF` = no value | **not tried**: in none of our captures | G7, where it is marked as a candidate, not checked on that car; TT |
| Gear of the gearbox | `22 3816` | `7E1`, DQ200 | A - 2, or A - 1 in another list; the board keeps the one that agrees with the calculated gear | **not tried** | OB |
| Clutch temperatures | `22 102B`, `22 102C` | `7E1`, DQ200 | A, in C | **not tried**; only in the log | OB |

Because they are not tried, the board does not trust them: the gear of the gearbox is shown only after it has agreed with the gear calculated from the speeds, several times and in at least two gears, and R, N and P are not shown at all; the oil is shown only between -40 and 170 C; every raw answer is written in the log. The oil is asked only on an engine whose sheet says the ECU does not give it, and the gearbox only when it has answered at `7E9`.

## Sources

| Code | Car | Link |
| --- | --- | --- |
| G7 | Golf 7 GTD, the closest: MQB, EA288 | https://github.com/SaulGoodman1337/Golf7_GTD_Torque_Custom_PIDS |
| T6 | VW T6 | https://www.t6forum.com/threads/vw-t6-custom-pid-codes-for-dpf.33964/ |
| WC | Audi A4 B8 2011 | https://github.com/meatpiHQ/wican-fw/issues/503 |
| YG | 2.0 TDI CAGA | https://github.com/yangosoft/dpf |
| DP | 1.4 TDI EA288; there `114F` needs the extended session | https://github.com/Dvorinka/dashpi |
| TT | Audi TT, a proposal for the OBDb list: `FF` means no value; only read here, nothing copied | https://github.com/OBDb/Audi-TT/pull/47 |
| OB | the OBDb lists for Skoda, Volkswagen, Audi A3 and Seat Leon; the Polo list has A - 1 for the gear. Only read here, nothing copied | https://github.com/OBDb |

## The limits behind the colours

**They are for the CRMB.** From V13.9 on the board applies them only when it has recognised that engine; on the CXXB, and on an engine it does not know, the values stay white and no verdict is given. Up to V13.8 they were applied to every engine.

They come from a guide for VCDS users, not from Skoda or Volkswagen. The exact numbers are in `src/dpf_analysis.cpp`.

| Value | Normal | Attention or critical |
| --- | --- | --- |
| Calculated soot | up to 23-24 g, when a regeneration starts | from 23 g, red from 30 g; above 40 g a regeneration is a fire risk |
| Ash | 0-65 g | yellow above 65 g, red above 80 g |
| Pressure, warm idle | 3-12 hPa | yellow above 12 hPa (up to 850 rpm), red above 25 hPa |
| Pressure, under load | 50-150 hPa | yellow above 150 hPa, red above 250 hPa |
| EGT 1, before the turbo | 400-650 C under load | yellow above 800 C, red above 850 C |
| EGT 3, before the DPF | 150-300 C; 580-650 C in a regeneration | yellow above 650 C, red above 750 C |
| EGT 4, after the DPF | 130-280 C; 600-680 C in a regeneration | yellow above 750 C, red above 800 C |

## Checking a value with VCDS

**Only with the car parked.** Connect VCDS and the board with an OBD Y cable and open **Listening** on the board: it sends nothing and records the requests of VCDS. Show one value at a time in VCDS and write down three different readings. Two readings give the scale and the offset, the third one checks them. Remove the VIN before you publish anything.
