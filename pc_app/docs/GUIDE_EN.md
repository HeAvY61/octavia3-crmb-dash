# Capture guide

The short start is in [README.md](../README.md). Here: the wiring, the keys, the test plan and the report. The purpose of the captures with VCDS: to learn what VCDS asks for, what the ECU answers and where the angle, the gear and the DPF values are.

## Safety

- **The driver drives, the passenger works on the PC.** Without a passenger, work only with the car parked.
- The PC runs **on battery**, not on the charger.
- The board is powered **only by the PC's USB**. While the USB cable is in, **do not connect 12 V** or the board's battery: fed from 12 V, its converter puts its own 5 V on the same line as the USB socket, so it would push current into the port of the PC.
- Fasten the cables so that they cannot reach the pedals.
- Keep the engine running only outdoors or with the garage door open.
- Do nothing in VCDS that writes to the car: no coding, adaptation, login, output tests or forced regeneration.

## 1. Wiring (ignition off)

| Board | OBD socket |
| --- | --- |
| CAN_H | pin 6 |
| CAN_L | pin 14 |
| GND | pin 4 or 5 |
| USB | PC |

1. The **120 ohm switch on the board stays OFF**. The car already has its own resistors.
2. Pin 16 of the socket (12 V) stays **unconnected** while the board is on the USB of the PC. If your plug has this wire, take it out of `VIN` and insulate it.
3. For captures with VCDS, the board and VCDS must be connected at the same time: you need an OBD Y cable, or another way to reach pins 6, 14 and 4/5. Check the pins with a meter first.

## 2. When no data comes

The page writes the reason on the line under the title. The lost frames are in the **Capture** tab; good means that they do not grow. If the board was already running when the PC came, one number is there from the beginning: what nobody read until then.

With `START.bat --console` the black window stays too, with a status line and the same keys. A good example: `0:01:20 frames 4210 (52/s) | bad 0 lost 0 | board USB 0 SD 0 CAN 0 | sent 0`

| You see | What to do |
| --- | --- |
| `waiting for the board (no cable; ...)` | Check the cable. If the board has another port: `START.bat --port COM5` (the port shown in Device Manager). Without a cable, the text says what is missing for Wi-Fi. |
| `PORT IN USE` | Close Serial Monitor or any other program using the board. |
| Text is coming, but not a capture | The board does not have V12.4 or newer, or its capture is off. |
| It sees no CAN frames | The ignition, the CAN_H / CAN_L wires, the 120 ohm switch on OFF. |
| `lost` or `board USB` grow | Data towards the PC is being lost. Continue; the file on the card may be complete. |

If the cable comes out, plug it back in and the capture continues in the same file. The board restarts, because USB is its only supply.

## 3. Keys

| Key | Note |
| --- | --- |
| `1`-`6`, `0` | engaged gear; 0 = neutral |
| `p` / `o` | engine started / engine stopped |
| `v` | VCDS connected |
| `s` / `b` | standard session / Bosch session |
| space | plain marker |
| `n` | type a note and press Enter. Esc = cancel |
| `q` twice | stop, only in the black window; otherwise close the page |

The keys work in the page, in the **Live** and **Events** tabs, while you are not typing in a field. Each one writes a note and confirms it next to it.
The note gets the time of the key press. For a value, type a word and the number: `angle 12.1`. Always use **the same word** for the same thing. A note can also be typed in the live page; it gets into the report by itself.

## 4. What the live page knows

- **Events it recognises by itself:** engine started and stopped, the regeneration (start, duration, soot before and after), the engine stopped during it, the gears, an ECU that no longer answers, another tester, new fault codes, lost data.
- **Gears:** it compares the measured ratio with the one in the program. Here you see which gears were not measured yet.
- **State of the engine:** idle, rail pressure, turbo, cooling, oil, charging, filter, soot. Only measurements, no verdict; compare similar drives.
- **Comparison with the car's display:** type the figure of the car's computer (average, instant, km, oil) and the page shows our value at that moment and the difference. For the average and the km, reset the car's computer and press **I have just reset the car's computer** at the same moment. The instant value is compared above 20 km/h, with the average of the last 10 s; the average one, after at least 1 km. It also works with the `n` key: `dash zero`, `dash average 5.8`, `dash instant 7.2`, `dash km 12.3`, `dash oil 90`.
- **Pedal** shows 0 when it is not pressed; the ECU then sends 15%.
- The page only reads the file: if it breaks, the capture goes on and the page opens again by itself. If you close it, the capture stops too. It can be seen only from this PC.

## 5. Test plan

Choose the board's mode on its screen (Menu > Listening). **When VCDS is connected, the board must only listen (LISTEN).** Otherwise two devices query the ECU at the same address. While listening, the board does not acknowledge frames, so with the ignition off you may see nothing.

**A. Trial, 2 minutes, without VCDS.** Ignition on. Check that `bad` and `lost` do not grow. Stop, then double-click `extra\ANALYZE.bat`.

**B. VCDS, standard session (LISTEN).**
1. Start the capture, **then** VCDS. Press `v`.
2. Open 01 Engine, press `s`. Wait 30 s.
3. Open the measured values one by one: rpm, soot, ash, EGT temperatures. Before each group type a note: `n`, `soot group`.
4. Keep each group open for 30 s.

**C. VCDS, Bosch session (LISTEN).** As B, but select the Bosch session and press `b`. Stop the capture and make a new file, separate from B.

**D. The angle, car standing still (LISTEN).**
1. Show the angle in VCDS.
2. Bring it to a value and hold it **still for 3 seconds**. In the middle of the 3 seconds press `n`, type `angle 12.1` and Enter.
3. Take at least **8 values**, small and large, on both sides of zero. **Not in order**: mix them.

**E. Gears, on the road (LISTEN).** The passenger presses `1`-`6` once the gear is engaged and the clutch has been released for 2 seconds. Each gear at least twice, going up and down. Note `0` between them.

**F. Board alone (NORMAL, VCDS disconnected).** Ignition off, disconnect VCDS, then the same short drive with the board only, 10 minutes.

## 6. The report

- **Double-click `extra\ANALYZE.bat`:** the report of the newest capture.
- **Drop one file on it:** the report of that file. It also works with the file from the SD card.
- **Comparison:** select the VCDS capture and the board capture and drop both on it. Windows may change the order; the report says at the top which is A (VCDS) and which is B (board). If they are swapped: `ANALYZE.bat compare vcds.log board.log`.

The report opens in the browser. The CSV files next to it open in Excel: in Romanian with `;` and decimal comma, in English with `,` and decimal point.

In `messages.csv` and `values_in_time.csv`, the last column, `binary`, shows values of exactly 2 bytes as bits: `00 0F` = `00000000 00001111`. It stays empty for other lengths. The raw `.log` file is not changed.

- Start with the first lines: if there are losses, a missing request may simply not have been seen.
- "Search for known values" shows **candidates, not proof**. A good candidate also stays first in a second capture.
- The session is inferred from the traffic. If the board started after VCDS, it shows "unknown".

For the rare cases, from a command window opened in `pc_app\extra`:

    ANALYZE.bat report card.log --notes-from ..\captures\capture_usb.log    the notes of the USB capture made at the same time
    ANALYZE.bat report file.log --notes points.csv                          handwritten notes, lines such as 10:15:30;angle 12.1
    ANALYZE.bat correlate file.log --label angle                            looks only for the word "angle"
    ANALYZE.bat report file.log --lang ro                                   a report in Romanian, without changing the choice

## 7. Personal data

The access seed and key (service 27) are hidden in the report. **The raw `.log` file may contain them** if the firmware does not mask them. Both the `.log` and the report may contain the chassis number. Do not publish them.
