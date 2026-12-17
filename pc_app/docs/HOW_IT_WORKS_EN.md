# How it works

The capture, the live page and the report are three small programs, joined by a single thing: **the capture file**. The capture writes it; the live page and the report read it.

```
 car --CAN--> board --USB or--> capture.py -> captures\capture_....log
                      Wi-Fi  (only listens)           |
                                                      +--> panel.py ----> the live page, on this PC
                                                      |        |
                                                      |        +--> capture_..._note.csv (notes typed in the page)
                                                      |                     |
                                                      +--> analyze.py <-----+
                                                               |
                                                               +--> capture_..._report\ (HTML and CSV)
```

Three good things come from this:

- a broken page does not stop the capture, because it is another program, does not touch the board's port and has its own link over Wi-Fi; the capture starts it again;
- an old capture looks the same as a new one;
- everything the page shows can be calculated again, at any time, from the file.

## The start and the stop

`capture.py` starts itself again without the black window, which then closes. It opens the page and tells it, over a link of their own (`live_page.py`), what is not in the file: why it waits for the board, the port in use, a full disk. Edge, Chrome and their relatives get a separate profile, so their process lives exactly as long as the window. In another browser the page is a tab: it keeps a connection open (`/alive`), which breaks when you close it; if it is not back in 5 seconds, it was not only loaded again. When the page is closed, the page's program ends, the capture sees that, writes the last line of the file and ends too. An error without the black window is shown in a small window.

## The way of a value

1. **The port** (`serial_port.py`). Opens COM3. The only thing it can write are the four commands for the files of the card, from [FORMAT_EN.md](FORMAT_EN.md), section 12; a test checks this. The DTR and RTS lines stay off, so that the board does not restart.
   Without a cable, `network_port.py` takes the same lines over Wi-Fi. From here on it does not matter which way they came.
2. **The recording** (`recorder.py`). Writes the bytes exactly as they come. Between two lines of the board it adds the PC's lines: the time, the notes, the disconnections. Every 2 seconds it asks the disk to save everything.
3. **The format** (`can_format.py`). Every line has a sequence number, a time and a checksum. A bad line is counted and skipped; a missing number means a loss.
4. **The messages** (`isotp.py`). Joins several CAN frames into a whole answer. When a piece is missing the message is dropped, not guessed. The access seed and key are also erased here.
5. **The values** (`decode.py`). The formulas are those of the board's program.
6. **The events and the calculations** (`live.py`, `engine_state.py`). Regeneration, starts, gears, distance, consumption, the state of the engine.
7. **The page** (`follower.py`, `page_state.py`, `panel.py`, `web\`). The program reads what was added to the file, and the page asks for the state once a second.

**The playback** (`playback.py`) takes an old capture through the same steps 3-7, but reads the file only up to the chosen moment. When you move the bar back, it reads again from the beginning; this takes a few seconds for a long drive. Files from the card do not have the PC's time, so the board's clock is used.

**The board over Wi-Fi** (the Board tab). `board_link.py` keeps the link on a thread of its own and does one thing at a time: finds the board, copies the logs, sends a version. A log has the ending `.part` until it is whole and checked, so a broken copy never looks like a good one. The language is in [NETWORK_EN.md](NETWORK_EN.md).

**The logs over the cable** (`cable.py`). With a board from V13.7 on, the same logs are copied over USB too, beside the capture. `recorder.py` takes their lines out, so the capture file stays as before. When the cable copies, Wi-Fi leaves the card alone.

The report uses the same steps 3-6, plus the question-answer pairs (`uds.py`), from which it learns the refusals, the sessions and the times.

## The files

| Part | Files in `app\` |
| --- | --- |
| Capture | `capture.py` (the start), `live_page.py` (the link with the page), `console.py` (the black window), `recorder.py`, `serial_port.py` |
| Live page, program | `panel.py` (the server), `follower.py` (follows the file), `playback.py` (plays an old capture), `page_state.py` (what the page receives), `window.py` (the window of the page, the browsers, the start without the black window), `web_files.py` |
| Live page, screen | `web\index.html`, `web\style.css`, `web\js\`: `main` (the tabs), `values`, `charts`, `events`, `tables`, `notes`, `playback`, `i18n`, `format`, `dom` |
| The board over Wi-Fi | `board_api.py` (the requests and the signature), `board_find.py` (finding it and `board.json`), `network_port.py` (live), `board_logs.py` (what is copied, for both ways), `cable.py` (over USB), `board_update.py`, `board_link.py` (for the page), `board.py` (the command line), `web\js\board.js` |
| Calculations | `decode.py`, `live.py`, `engine_state.py` |
| Protocol | `can_format.py`, `isotp.py`, `uds.py`, `uds_names.py`, `capture_file.py` |
| Report | `analyze.py` (the start), `report.py`, `report_data.py`, `html_page.py`, `comparison.py`, `correlate.py` |
| Shared | `app_info.py` (version and folders), `i18n.py` and `web\lang\ro.json` (the language) |

There are no libraries to install: only Python, HTML, CSS and JavaScript.

## Why the page fits without scrolling

The page is as tall as the window. The header, the notice line and the groups of values have a fixed height; the charts take what is left, and the list of events shows only as many rows as fit. The other events are in their own tab, in pages. The old panel had all its parts one under another, about 1900 pixels.

To add a value: put it in `VALUES` and its formula in `decode.py`, then its place in `GROUPS` in `web\js\values.js` and its Romanian name in `ro.json`. The tests tell you if something was forgotten or no longer fits.

## Language

The texts in the code are in English. `web\lang\ro.json` has the Romanian pair of each one and is used by both Python and the page. The choice is kept in `settings.json`.

The words of the capture file (`NOTE`, `CAPTURE`, `PORT open`) **are not translated**: they are part of the format. Up to PC 3.2 they were Romanian (`NOTA`, `CAPTURA`, `PORT deschis`) and the files were named `captura_...`; such captures are read the same way. The comparison with the car's display understands both `bord mediu 5,8` and `dash average 5.8`.

## Data safety

- The server answers only on `127.0.0.1`. It also checks the host name asked for, and writing a note or changing the language needs a header that another web page cannot send.
- The board is looked for only after you ask, and only at addresses of the home network. The key is in `board.json` and never appears in the page, in the logs or on the command line.
- The page cannot load anything from outside; the rule is sent to the browser with every answer.
- Text from the capture or from the notes is never executed: it is shown as text, and in CSV files formulas are disarmed.

## The tests

Run them from `pc_app`, at any time: they do not open the board's port.

    for %t in (tests\test_*.py) do py -3 %t

| Test | What it checks |
| --- | --- |
| `test_protocol.py` | the format, the examples of the documents, the messages, the sessions, the losses |
| `test_recorder.py` | the port, the disconnection, the notes, the keys, a whole run with a replayed capture |
| `test_live.py` | the formulas, the events, the gears, the consumption, the state of the engine |
| `test_panel.py` | the server, the notes, the language, requests coming from elsewhere |
| `test_playback.py` | the playback: the time, the speed, the moves, the file from the card, the choice of the capture |
| `test_board.py` | the board over Wi-Fi, with a made-up board: the signature, the pairing, logs broken in the middle, live, damaged or refused versions |
| `test_cable.py` | the logs over the cable: lost and damaged lines, the engine started, an old board |
| `test_board_firmware.py` | the same with the real code of the board, over the network and over a made-up cable |
| `test_board_link.py` | what the Board tab does |
| `test_report.py` | the report, the comparison, the search for values, the hiding of the keys |
| `test_languages.py` | every text has its pair, nothing of one language is left in the other |
| `test_window.py` | when the page is closed, other browsers, what the capture tells the page, the clean end |
| `test_page.py` | with Edge or Chrome: every tab, at six sizes, in both languages, with all the values and long texts, without scrolling and without cut text; the buttons of the playback, the keys |

A trial without the board, replaying an old capture:

    START.bat --simulate captures\capture_....log --folder %TEMP%\trial

## Options

| Program | Options |
| --- | --- |
| `START.bat` | `--port COM5` or `WIFI` (otherwise the cable, then Wi-Fi), `--folder`, `--simulate`, `--seconds`, `--console` (the black window stays), `--no-panel`, `--lang ro` or `en` |
| `extra\PANEL.bat` | `--file`, `--play`, `--folder`, `--port 8714` (the address of the page), `--text` (only the events), `--no-browser`, `--console`, `--lang` |
| `extra\ANALYZE.bat` | `report`, `compare`, `correlate`; see [GUIDE_EN.md](GUIDE_EN.md) |
