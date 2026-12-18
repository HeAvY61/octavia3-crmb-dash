# Octavia 3 TDI Dash

A read-only car dashboard on an ESP32-S3 with a 5-inch touch screen. It asks the engine ECU through the OBD socket and shows engine speed, road speed, gear, temperatures, the state of the particle filter (DPF), fuel consumption and trips. It was made for a Skoda Octavia 3 (2016) with the 2.0 TDI CRMB and the manual gearbox, and was then driven with a 1.6 TDI CXXB and the automatic gearbox DQ200; see [Engines and gearboxes](#engines-and-gearboxes).

[Romana](README.ro.md) | [Safety](docs/en/SAFETY.md) | [What is new: V13.10](docs/en/V13.10.md) | [How V13 is made](docs/en/V13.0.md) | [Requests and formulas](docs/en/PARAMETERS.md) | [Changelog](CHANGELOG.md) | [Credits](docs/en/CREDITS.md)

![Main page](docs/images/en/main.png)

> [!WARNING]
> This is a hobby project, not a certified instrument. Do not use it as your only speed indication, and do not operate it while driving. Read [SAFETY](docs/en/SAFETY.md) before you connect it. You use it at your own risk.

| The board, with invented values (demo) | The back, with the supply (+, -) and the CAN wires (L, H); see [Hardware](#hardware) before you connect it |
| --- | --- |
| ![The board, from the front](docs/photos/board_front.jpg) | ![The board, from the back](docs/photos/board_back.jpg) |

## What it does

- **Main page:** rev counter, speed, calculated gear (6 on the manual gearbox, 7 on the automatic one), 8 values that you choose in Settings, 7 warning lights.
- **It recognises the car** (V13.9): from the engine code, the lists of the ECU, the VIN and the gearbox. The Status page says, for example, "Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual". The VIN is never shown on the screen.
- **DPF:** soot, ash, pressure and distance since the last regeneration, with a verdict in colours on the engine the limits were written for. While a regeneration runs, a blue flame stays in the header of every page, and the main page asks you to keep the engine running. No page opens by itself.
- **Regenerations:** the list of the last ones, with duration, distance, soot and the highest temperature.
- **Exhaust temperatures**, with the limits for each sensor.
- **Trips:** now, A and B, with a history that can be emptied; consumption estimated from air flow and lambda.
- **Log on a microSD card** (CSV) and capture of the CAN traffic, on the card or over USB. From V13.9 on they begin with the car and its VIN: see [Your VIN is in your logs](#your-vin-is-in-your-logs). From V13.10 on every name in these files is English, whatever language the screen shows; [tools/log_names](tools/log_names/README.md) rewrites an older log with the new names.
- **Without the car** it shows the last real values, in grey, with their date. Old speed, engine speed or pressure are never shown.
- **Wi-Fi**, off until you turn it on: the clock sets itself, the PC sees the live values without a cable, copies the logs and offers new versions, which are installed only after you touch "Install" on the board. Over the USB cable the logs are copied too, without Wi-Fi.
- **Demo:** only from Settings; it walks once through the pages with invented values and says so.
- **Listening mode:** sends nothing at all, so that VCDS can be used at the same time.
- Romanian and English on the screen. It starts in Romanian; for English: **Meniu > Setari > Limba > English**.

| Car | DPF | Trip |
| --- | --- | --- |
| ![Car](docs/images/en/car.png) | ![DPF](docs/images/en/dpf.png) | ![Trip](docs/images/en/trip.png) |
| **Settings** | **Exhaust** | **Board load** |
| ![Settings](docs/images/en/settings.png) | ![Exhaust](docs/images/en/egt.png) | ![Board load](docs/images/en/load.png) |

| A regeneration is running | Choosing what the main page shows |
| --- | --- |
| ![Regeneration message](docs/images/en/regeneration.png) | ![The places of the main page](docs/images/en/places.png) |
| **Choosing a value** | **Date and time** |
| ![The list of values](docs/images/en/values.png) | ![Date and time](docs/images/en/clock.png) |
| **Without the car: the last real values** | **Regenerations** |
| ![The last values](docs/images/en/last_values.png) | ![The list of regenerations](docs/images/en/regenerations.png) |
| **Connection: Wi-Fi, the PC, the logs** | **The PC application** |
| ![The Connection page](docs/images/en/connection.png) | ![The PC application](docs/images/en/pc_app.png) |

The two photos show the real board. The other pictures of the screen come from a PC simulator of the screen, which is not published. The values and the names of networks in all the pictures are invented.

## Engines and gearboxes

| | 2.0 TDI CRMB | 1.6 TDI CXXB |
| --- | --- | --- |
| Engine ECU | Bosch EDC17C64 | not identified |
| Gearbox | manual, 6 gears | DQ200 G2, automatic, 7 gears |
| Tried on the car | V13.2: 28 km, one complete regeneration | V13.6: one drive; V13.7 was written from its logs |
| Engine speed, road speed, water, intake, rail, exhaust before the turbo and before the DPF | yes | yes |
| Exhaust after the DPF | yes | no, the engine has no value for it |
| Soot, ash, distance since the regeneration, regeneration running | yes | yes, at other identifiers; the board finds them by itself |
| Gear | calculated, 1 to 6 | calculated, 1 to 7; V13.9 asks the gearbox and shows its gear once it has agreed with the calculated one (unconfirmed). R, N and P are not shown |
| Consumption and trips | yes, an estimate | from V13.7 on; not confirmed on the car yet |
| Oil temperature | yes | the engine ECU refuses it; V13.9 asks the instrument cluster (unconfirmed) |
| Pressure over the filter | yes | no, refused |
| Torque, EGR (only in the log) | yes | no |
| The colours and the verdict for DPF and exhaust | made for this engine | none from V13.9 on: white values, "No limits for this engine". Up to V13.8 the limits of the CRMB were applied, wrongly |

The board is told nothing: it asks the engine what it offers, tries the known identifiers in order and recognises the automatic gearbox by its own computer. From V13.9 on it also reads the engine code and the VIN, and each known engine has a sheet in `Dashboard_5B/src/vehicle.cpp`: [V13.9](docs/en/V13.9.md). On another engine it can show less, or nothing, and it shows no colours. All the identifiers are in [PARAMETERS](docs/en/PARAMETERS.md).

## State of the project

| Part | State |
| --- | --- |
| V13.10 | **only on a PC so far**, like V13.9, which it starts from: the same frames sent and the same values, compared on simulated and recorded drives; only the names written into the files differ |
| V13.9 | **only on a PC so far**: the tests, a simulated ECU and a simulator of the screen. It has not run on the board or on a car. Its requests to the instrument cluster and to the automatic gearbox use identifiers from public lists that we have not seen answered |
| V13.8 on the board, on a desk | copies the logs over the cable at about 425 KB a second, the same bytes, with the capture running but no car connected; goes back into the Wi-Fi network by itself |
| V13.7, V13.8 on the car | not yet; the drive of the 1.6 TDI was played back on a PC: gearbox and gears recognised |
| V13.6 on the board, on a desk | 40 minutes without restarts, in a Wi-Fi network. With a simulated ECU the main page has about 18 pictures a second, 14 with every value changing; no CAN frame lost |
| V13.6 on the car | one drive with the 1.6 TDI CXXB; live values over Wi-Fi with the full traffic of the car are not tried |
| V13.2 on the car | two drives with the 2.0 TDI CRMB, 28 km, one with a complete regeneration; no loss on CAN |
| Consumption | an estimate; compare it with the pump |
| Values of the DPF | identifiers from public lists for related engines; see [PARAMETERS](docs/en/PARAMETERS.md) for which ones are confirmed |
| Gears | calculated. Manual, 1 to 6: measured within 2 % (few readings in 5 and 6). Automatic, 2 to 7: within 1.3 %; 1 is 4 to 5 % lower |
| Another car or engine | not tried |

## What it is made with

| Part | What |
| --- | --- |
| Board | Waveshare ESP32-S3-Touch-LCD-5B: ESP32-S3-WROOM-1-N16R8, two cores at 240 MHz, 16 MB flash, 8 MB PSRAM |
| Screen | 5 inch, 1024 x 600, RGB bus; GT911 touch |
| Also on the board | CAN transceiver, microSD slot, PCF85063A clock, CH422G outputs |
| Program of the board | C++, Arduino core for ESP32 3.3.12 (ESP-IDF 5.5), FreeRTOS |
| Screen library | LVGL 8.4.0, with ESP32_Display_Panel 1.0.5 |
| Cores | the screen and the ECU on one, Wi-Fi and the card on the other |
| Network | HTTP in the home network, requests signed with HMAC-SHA256; the time over SNTP |
| PC application | Python 3.12, only its standard library; HTML, CSS and JavaScript without frameworks |
| Tests | 43 C++ programs and 252 Python tests, all on a PC |

## Hardware

- [Waveshare ESP32-S3-Touch-LCD-5B](https://www.waveshare.com/esp32-s3-touch-lcd-5.htm): the 1024 x 600 version ("Upgraded Ver" on the page), with CAN, microSD and PCF85063A clock.
- An OBD plug with three wires, and a supply that turns off with the ignition.
- Optional: a microSD card; a wire that lets the program change the light of the screen, see [V13.0](docs/en/V13.0.md#brightness).

| Board | OBD socket |
| --- | --- |
| `CAN_H` | pin 6 |
| `CAN_L` | pin 14 |
| `GND` | pin 4 or 5 |

Keep the **120 ohm terminator of the board OFF**: the car has its own. Do not feed the board from permanent 12 V: its requests can keep the network of the car awake and drain the battery.

> [!WARNING]
> **Never have the + of the OBD plug and the USB cable to a PC connected at the same time.** Before you plug in the USB cable, take the + wire out of the `VIN` terminal and insulate its end; the board then runs from USB, and `GND`, `CAN_H` and `CAN_L` stay connected. Fed from 12 V, its converter puts its own 5 V on the same line as the USB socket, so it can push current into the port of the PC. To keep the +, use Wi-Fi instead of the cable.

## What it sends to the car

| Frame | To | Why |
| --- | --- | --- |
| Mode `01` | `7DF` | standard values |
| `22` | `7E0` | reads values from a fixed list |
| `10 03`, `3E 80`, `10 01` | `7E0` | opens, keeps and closes the extended session; can be turned off in Settings |
| flow control | `7E0` | receives long answers |
| `22 F1AD`, once | `7E0` | the engine code (V13.9) |
| `09 02`, once | `7DF` | the VIN, read on the board (V13.9) |
| `22 202F` | `714`, the instrument cluster | the oil temperature, only on an engine that does not give it (V13.9, unconfirmed) |
| `22 3816`, `22 102B`, `22 102C` | `7E1`, the automatic gearbox | the gear and the clutch temperatures, only when that gearbox answers (V13.9, unconfirmed) |

The cluster and the gearbox get only these read requests: no session, no other service, no flow control. To go back to a board that talks only to the engine, use V13.8.

There is no code for writing, coding, clearing errors, routines, resets or security access, and contributions that add them are not accepted. When the board sees another tester on the bus it stops asking.

## Your VIN is in your logs

From V13.9 on, the log on the card and the CAN capture begin with the car: VIN, make, model, year, engine, gearbox (the `CAR` row of the events file, called `MASINA` in V13.9, and the `CAR` marker of the capture). They stay on your card and on your PC; nothing is sent anywhere. From 3.7 on the PC application shows the VIN in its page, which is seen only on your PC.

- **Before you give a log or a capture to anybody, delete the `CAR` rows (`MASINA` in V13.9) and the `CAR` markers.**
- **Before you publish a picture of the page of the PC application, cover the VIN.**
- To keep the VIN out of the logs, set `DASH_LOG_VIN` to `0` in `Dashboard_5B/Dashboard_5B.ino` and build.

## Building

Arduino core and libraries, in exactly these versions (version 2 of the display libraries and LVGL 9 do not fit). Skip the first line if you already have a configuration:

```powershell
arduino-cli config init
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@3.3.12
arduino-cli lib install "lvgl@8.4.0" "ESP32_Display_Panel@1.0.5" "ESP32_IO_Expander@1.1.1" "esp-lib-utils@0.2.3"
```

The country of the Wi-Fi channels, the time zone and the summer time are set for Romania in `Dashboard_5B/src/config.h` (`WIFI_COUNTRY`, `TIME_ZONE_HOURS`, `TIME_SUMMER_EU`); change them if you live elsewhere.

Then, on Windows, from this folder:

```powershell
powershell -ExecutionPolicy Bypass -File .\Dashboard_5B\build.ps1
powershell -ExecutionPolicy Bypass -File .\Dashboard_5B\build.ps1 -Port COM3
```

The first command only builds, the second also writes to the board. LVGL looks for its configuration beside its own folder, so the script copies `lv_conf.h` to the `libraries` folder; if another one is there, it keeps it as `lv_conf.h.bak`. The warning "`esp_panel_board_custom_conf.h` file version is outdated" is expected.

In the Arduino IDE, copy `lv_conf.h` yourself and choose: board `ESP32S3 Dev Module`, USB CDC On Boot `Enabled`, USB Mode `Hardware CDC and JTAG`, PSRAM `OPI PSRAM`, flash `16MB`, partitions `16M Flash (3MB APP/9.9MB FATFS)`, Arduino Runs On `Core 1`.

## Tests

The logic has no Arduino in it, so it is tested on a PC. You need Python 3 and `g++`:

```
python Dashboard_5B/tests/run_tests.py
python -m unittest discover -s pc_app/tests
```

The second line tests the PC application and needs Windows.

## The PC application

[pc_app](pc_app/README.md) records what the board sends, over USB or Wi-Fi, shows the values live in one page, copies the logs from the card, plays old drives again and makes reports. Over Wi-Fi it also offers new versions. It has no command for the car. Windows and Python 3.12 are enough.

## Where things are

```text
Dashboard_5B/               the Arduino sketch
|-- src/config.h            what each page shows, the menu, the limits: start here
|-- src/ui/                 the pages; only drawing
|-- src/*.h, src/*.cpp      the logic: DPF, trips, capture, clock
|-- src/obd/                the OBD client, in parts
|-- src/sd/                 the log on the card
|-- src/net/                Wi-Fi: the connection, the requests of the PC, the updates
|-- src/ui_text_ro.h        the Romanian texts
|-- tests/                  PC tests
\-- fonts/                  fonts, icons and their generators
docs/                       English and Romanian
pc_app/                     the PC application
```

## Contact

- Website: [www.heavy61.com](https://www.heavy61.com)
- E-mail: [mihai.popescu@heavy61.com](mailto:mihai.popescu@heavy61.com)

For a defect or an idea, open an issue. Do not send a VIN or a raw capture.

## Licence

[MIT](LICENSE) for the code of this project. Some files have their own licence: see [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES.md).

This project has no connection with Skoda, Volkswagen, Bosch, Ross-Tech or Waveshare. The names are used only to say what it works with.
