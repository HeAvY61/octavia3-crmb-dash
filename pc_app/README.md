# Octavia3 PC

The PC application: it records what the board sends, over the cable or over Wi-Fi, and shows the values at once, on a single page. It copies the logs from the board's card by itself and sends new versions to the board. It sends nothing to the car. It needs no internet.

## Where to start

**Double-click `START.bat`**. That is all. The black window appears for a moment and goes away; only the page of the application stays, and the capture runs behind it.

**With the cable:** the board on USB, Serial Monitor and Arduino IDE closed, the CAN capture started on the board (firmware V12.4 or newer). The port is COM3; for another one: `START.bat --port COM5`.

> **Warning:** before you plug in the USB cable, disconnect the + (12 V) of the OBD plug from the board and insulate the wire. With both connected, the board can push current into the USB port of the PC. Over Wi-Fi, without the cable, the + may stay.

**Without the cable:** the board and the PC in the same Wi-Fi network, the board paired once in the **Board** tab (firmware V13.6 or newer). When the cable is missing, the capture comes over Wi-Fi by itself.

**To stop:** close the page with its X. The capture and all its programs stop too; what was recorded is saved. To put it aside only, minimise it: the capture goes on.

**The browser:** the page opens in Edge, which comes with Windows, as a window without tabs. When it is missing, Chrome, Brave, Vivaldi or Chromium is used. With any other browser, Firefox for example, the page opens as an ordinary tab; when you close it, everything stops after a few seconds.

| I want to... | Open |
| --- | --- |
| record and see the values | `START.bat` |
| get the report of the newest capture | `extra\ANALYZE.bat` |
| get the report of a file, or compare two | drop the file or the files on `extra\ANALYZE.bat` |
| see an old drive again, as if I were driving now | `extra\REPLAY.bat` (the newest capture with data), or drop a file on it |
| open only the live page again | `extra\PANEL.bat` |

## Where the captures are

In `pc_app\captures`, one file `capture_YYYYMMDD_HHMMSS.log` for every start. They are written at once, so they survive even if the window is closed. The notes typed in the page (`_note.csv`) and the reports (`_report`) are next to them.

**They are personal data.** The `.log` file and the report may contain the chassis number (VIN). Do not publish them.

## What each tab does

| Tab | What it shows |
| --- | --- |
| **Live** | all 36 values in groups (Driving, Temperatures, DPF filter, Air and injection, ECU and battery), 12 charts, the latest events and the field for notes |
| **Trip and engine** | distance, consumption, the measured gears (6 on the manual gearbox, 7 on the automatic one), the comparison with the car's display, the state of the engine |
| **Events** | everything that happened, in pages: regenerations, starts, gears, notes, fault codes |
| **Capture** | the link to the board, lost frames, refusals from the ECU; here you choose an old capture and press **Play** |
| **Board** | the link over Wi-Fi, the logs on the card (over the cable too), the board's version |

Everything fits without scrolling from 1240 x 590 up, so also on 1366 x 768 and 1920 x 1080; on a larger window the letters and the buttons grow with it. The line under the title is always there: it says why no data comes (the cable, the port in use, the network), and during a regeneration it turns red and tells you not to stop the engine.

- `--` means that the value has not come yet. A faded value is old.
- Keep the mouse on a value to see how old it is.
- The consumption is estimated from air and lambda, as on the board.

**On the road, only the passenger looks at the page.**

## The board over Wi-Fi

The first time:

1. On the board: from the first page drag to the right, to **Connection**. Turn Wi-Fi on and choose the same network as the PC.
2. In the **Board** tab press **Find the board**. If it is not found, type its address, from the list of devices in the page of the router.
3. On the board press **Link**, then type the 6 digits in the application.
4. For live values without the cable, turn on **Live values on the PC** on the same page of the board.

After that they find each other.

- **The logs** and the new pictures are copied by themselves to `pc_app\logs`, only with the engine stopped. Over the cable it works too, without Wi-Fi and without pairing, with firmware V13.7 or newer. The PC deletes nothing from the card; the board itself later deletes the logs older than 7 days that were copied. The raw CAN captures, which are large, are taken only with the command from [docs/AUTOMATION_EN.md](docs/AUTOMATION_EN.md).
- **A new version:** the `.bin` file is in `pc_app\firmware`. Press **Send to the board**, then **Install** on its screen. If the version does not work, the board goes back to the old one by itself.
- **The recognised car** (firmware V13.9 or newer): the table of the capture shows, on rows of their own, the make, model and year, the chassis number (VIN), the engine code and the gearbox (from PC 3.7 on). The gearbox is a name from the sheet of the engine, not a code read from the car. The **Board** tab and the reports show the car on one row, without the VIN. The page is seen only on this PC. **A picture of the page now contains the VIN: cover it before you publish it. Do not send capture files or logs to anybody without deleting the `CAR` rows (`MASINA` in V13.9) and the `CAR` markers.**
- `board.json` holds the key of the pairing. Give it to nobody; if it was lost, pair the board again.
- **Forget** breaks the pairing on the PC. It asks for a second press within 4 seconds, so a touch by mistake changes nothing.

## Playing a drive again

Every capture holds the whole drive, so you can see it again at any time, even without the board. In the **Capture** tab choose the capture and press **Play**. Captures made with the board on the desk are marked "no data from the car": there is nothing to see in them. A yellow row appears under the title:

- **Pause / Play** stops and continues;
- the bar moves to any moment of the drive. At its ends it shows the hours of the start and of the end, and next to it the hour of the recording and the speed of the car, also while you drag it;
- the speed: 1x (as in reality), 2x, 5x, 10x, 30x;
- **Back to live** returns to the capture of now.

The values, the charts and the events come exactly when they came then. It also reads the `CAN_....log` file from the SD card (tried with real files, from the Listening page; one of a whole drive has not been tried yet). Playing only reads: the old file does not change, and a capture running meanwhile goes on. Notes are written only in the live capture.

## Language

The **RO | EN** buttons at the top right change the page at once, and the choice is kept. The reports use the chosen language from the next start.

## More

| Document | Contents |
| --- | --- |
| [docs/GUIDE_EN.md](docs/GUIDE_EN.md) | the wiring, the keys, the notes, the test plan, the report, what to do when something does not work |
| [docs/HOW_IT_WORKS_EN.md](docs/HOW_IT_WORKS_EN.md) | the parts of the program, the way of the data, the tests |
| [docs/FORMAT_EN.md](docs/FORMAT_EN.md) | the format of the capture file |
| [docs/NETWORK_EN.md](docs/NETWORK_EN.md) | the language between the PC and the board, over Wi-Fi |
| [docs/AUTOMATION_EN.md](docs/AUTOMATION_EN.md) | the same things from the command line |

Only Windows and Python 3.12 or newer are needed.

Romana: [README.ro.md](README.ro.md)
