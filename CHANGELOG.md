# Changelog

Dates are day.month.year. Versions before V13.6 were not published.

## V13.10 (18.12.2026)

Not run on the board or on a car yet; checked only on a PC.

- Everything the board writes into a file is English, whatever language the screen shows: the columns of the log of values, the types and the texts of the events, the page in the name of a picture, the text lines over USB. For example `turatie_rpm` is `engine_rpm`, `MASINA` is `CAR`, `_neconfirmat` is `_unconfirmed`.
- **A program that reads the logs by the names of the columns has to use the new names.** The order of the columns, their number and the units are the same.
- The screen, the values, the limits and the frames sent to the car are those of V13.9.
- The reason of the DPF verdict is written whole in the log; it was cut at 63 characters.
- `tools/log_names`: the table old - new and a program that rewrites an old log with the new names.
- Details and the whole table: [docs/en/V13.10.md](docs/en/V13.10.md).

## V13.9 (18.12.2026)

Not run on the board or on a car yet; checked only on a PC.

- The board recognises the car: the engine code, the lists of the ECU, the VIN and the gearbox. A "Car" row on the Status page; the VIN is never on the screen.
- The colours and the verdict for DPF and exhaust only on the engine the limits were written for. On the 1.6 TDI CXXB the values stay white: with the limits of the 2.0 TDI its ash value, 83 g, was shown as "Critical", and those limits were never written for it.
- Six new read-only requests: the engine code (`22 F1AD`) and the VIN (`09 02`) once; the oil temperature from the instrument cluster (`714`) and the gear and clutch temperatures from the automatic gearbox (`7E1`), only on a car that needs them. The identifiers for the cluster and the gearbox come from public lists and are unconfirmed.
- The logs and the captures begin with the car and its VIN. They stay on the card and on the PC; delete those rows before you share a file. `DASH_LOG_VIN 0` leaves the VIN out.
- The picture button stays beside the message of the main page, so a picture can be taken during a regeneration.
- PC application 3.6 shows the recognised car, without the VIN, also in the reports.
- Fixed on the same day in the PC application: in the live page the row of the recognised car was missing, and the fields of the `CAR` marker, the VIN among them, were passed to the local page without being shown.
- PC application 3.7: the table of the capture shows the car on rows of their own: make, model and year, the VIN, the engine code and the gearbox. The page is seen only on your PC; a picture of it now contains the VIN. The Board tab and the reports stay without the VIN.
- Five new columns at the end of the log. Details: [docs/en/V13.9.md](docs/en/V13.9.md).

## V13.8 (17.12.2026)

- A swipe changes the page only on the main page and on Car. Elsewhere only the buttons at the top leave a page, and a touch on an empty place does nothing.
- The list of Wi-Fi networks moves with a swipe up or down.
- Two new tests of the PC application: it finds the oil temperature and the position of the lever from what another tester reads and the notes you write. Details: [docs/en/V13.8.md](docs/en/V13.8.md).

## V13.7 (17.12.2026)

- A second engine and an automatic gearbox: the 1.6 TDI CXXB with the DQ200 G2, after a drive with V13.6. The title of the project changed with it.
- Consumption also where lambda is at `01 24`; not confirmed on the car yet.
- The 7 gears of the automatic gearbox, which the board recognises by itself.
- The PC application 3.5 copies the logs over the USB cable too, without Wi-Fi.
- "Forget" also for a remembered network that is not seen.
- Fixed in the PC application: two requests sent at the same time could overtake each other until one failed.
- Two new columns at the end of the log. Details: [docs/en/V13.7.md](docs/en/V13.7.md).

## V13.6 (17.12.2026)

- The Connection page: the board enters a Wi-Fi network and takes the time from the internet. Wi-Fi is off until you turn it on.
- The PC application receives the live values and copies the logs without a cable, and offers new versions. They are installed only after "Install" on the board.
- A version that does not work goes back by itself to the one before. A blocked screen or ECU reading restarts the board.
- "Home" is always on the right. The trip enters the history one minute after the engine stops.
- Old logs are deleted from the card only if the PC has copied them.
- Fixed: the picture could stay moved by 30 lines after a write in the flash.
- PC application 3.4: the page could stay empty when the PC was slow or one connection broke while it opened; now it uses a few connections for everything and asks again by itself.
- PC application 3.3: the start files and the words written in the captures are in English (`START.bat`, `capture_*.log`). Older captures are still read.
- Details and measurements: [docs/en/V13.6.md](docs/en/V13.6.md).

## V13.5 (16.12.2026)

- Air flow and lambda are read one after the other, every 4 seconds, and used only together. The consumption shown is somewhat higher and closer to the car computer.
- The Regenerations page says at how many grams of soot the last one started.
- The log has 9 new columns, and an event with the counters of the ECU at each start.
- The whole code was reviewed. Fixed: a trip stored several times in the history after short starts; a regeneration unseen for 10 minutes after a single "wait" from the ECU.
- Details: [docs/en/V13.5.md](docs/en/V13.5.md).

## V13.4 (16.12.2026)

- Without the car the board shows the last real values, in grey, with their date. Demo starts only from Settings.
- No page opens by itself during a regeneration: a flame in the header and a message.
- "Soot" is the measured value. The gauge was written again. Details: [docs/en/V13.4.md](docs/en/V13.4.md).

## V13.3 (16.12.2026)

- More values for study, only in the log on the card. Details: [docs/en/V13.3.md](docs/en/V13.3.md).

## V13.2 (16.12.2026)

- The history of the trips and that of the regenerations can be emptied from the Card page.
- A finished trip is written to the log on the card.
- The OBD client and the card log are split into smaller files. The requests to the ECU are the same: the two clients were compared on 8.8 million requests, without a difference. Details: [docs/en/V13.2.md](docs/en/V13.2.md).

## V13.1 (16.12.2026)

- A busy main page is drawn at about 15 pictures a second instead of 13, and the requests to the ECU stay at about 19 a second instead of falling to 14.
- The brightness slider follows the finger.
- LVGL is compiled for speed. Details and measurements: [docs/en/V13.1.md](docs/en/V13.1.md).

## V13.0 (15.12.2026)

- New interface in Romanian and English: 8 values to choose, 7 warning lights, large digits for DPF and exhaust.
- Consumption now, trips A and B, the history of the trips.
- Pages for the load of the board and for date and time.
- What each page shows is in one file, `src/config.h`. Details: [docs/en/V13.0.md](docs/en/V13.0.md).

## Earlier

- **V12.9:** pressure offset that adapts, trip, history of the regenerations.
- **V12.8:** regeneration read from the ECU (`01 8B`), DPF pressure in hPa. Made the first drive.
- **V12.3 to V12.7:** calculated gear, extended session, CAN capture, Listening mode, card management, pictures of the screen.
- **V12 to V12.2:** DPF and exhaust pages, log on the card.
- **V11:** the first one that reads real values.
