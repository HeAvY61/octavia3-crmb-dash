# The CAN capture format, version 1

For whoever writes the V12.4 firmware. The same format on USB and on the SD card. Reference: `can_format.py`; the tests read the examples from the Romanian file, `FORMAT.md`, and the examples below are copies of them.

"MUST" = without it the tools do not work correctly. "Recommended" = the choice is the author's.

## 1. The line

ASCII, one record per line, ended by `\n` (`\r\n` is accepted). It mixes freely with ordinary text lines.

    $<body>*<CRC>

- `$` followed by `F,` or `M,`. An ordinary text line must not contain `$F,` or `$M,`.
- `<CRC>`: 4 uppercase hex digits, CRC-16/CCITT-FALSE (polynomial `1021`, start `FFFF`, no reflection, no final xor), over the bytes between `$` and `*`, excluding both. Check: `123456789` gives `29B1`.
- Hex numbers: uppercase, no `0x`, no leading zeros (zero = `0`). Exception: the ID has a fixed width.
- Maximum length: 64 bytes for `F`, 258 for `M` (240 up to V13.5), including `\n`.
- A record MUST be written whole, in a single call. A `Serial.print` from another task can break it. The CRC shows the break, but the frame is lost. Recommended: ordinary text also goes through the same writing task.
- If a text line is left without `\n`, the record stuck after it is still read.

## 2. CAN frame

    $F,<seq>,<t>,<dir>,<id>,<dlc>,<data>*<CRC>

| Field | Content |
| --- | --- |
| `seq` | 32-bit sequence number, **shared** by `F` and `M`, +1 for each record, from 0 when the board starts. |
| `t` | Microseconds since start, on **64 bits** (`esp_timer_get_time()`). `micros()` is not used: on 32 bits it returns to zero after 71 minutes. |
| `dir` | `R` = received from the bus. `T` = sent by the board, that is, accepted by the driver (`twai_transmit` returned `ESP_OK`). For an RTR frame `r` is added: `Rr`, `Tr`. |
| `id` | Standard: exactly 3 digits. Extended: exactly 8 digits. **The length tells the type.** |
| `dlc` | `0`-`8` |
| `data` | Exactly `dlc` hex pairs, no spaces. Empty for `dlc` 0 and for RTR. `XX` = masked byte (section 5). |

`seq` and `t` MUST be assigned together, in the same critical section, **before** the split towards USB and card. Thus:

- `seq` and `t` both increase in file order;
- a frame dropped only towards USB remains on the card, with the same number;
- a gap in `seq` means a loss on that path.

For `R`, `t` is the moment the frame was taken out of the driver queue, not the moment on the wire. Any delay of the receiving task adds to the latencies. For `T`, `t` is taken right after `twai_transmit`; the frame goes on the wire slightly later. With `ss = 1` (a single attempt, as now in `can_manager.cpp`) a `T` frame may not reach the wire. If the driver reports the failure, the `TXFAIL` marker is written.

## 3. Markers

    $M,<seq>,<t>,<NAME>,<key>=<value>;<key>=<value>*<CRC>

`NAME`: 1-16 characters, `A-Z` and `_`. Keys and values: only `A-Z a-z 0-9 _ . : + -`. Unknown keys are kept, so others can be added. Numeric values are **decimal**, except `boot`.

| Marker | When | Keys |
| --- | --- | --- |
| `START` | once, the first record after the board starts (`seq` 0) | `fmt=1`, `fw`, `boot`, `reset` |
| `INFO` | every 5 s and at the start of every new file | `fmt`, `fw`, `boot`, `mode`, `rtc`, `rtc_ok` |
| `MODE` | when CAN starts and at every change | `mode=LISTEN` or `NORMAL`, `bitrate=500000` |
| `RTC` | when the clock is set | `rtc=2026-12-15T10:20:30`, `rtc_ok=1` or `0` |
| `STAT` | every 1 s | `rx`, `tx`, `twai_lost`, `usb_drop`, `sd_drop`, `bus_err`, `usb_max`, `sd_max` |
| `TXFAIL` | frame accepted but not sent | `id`, `n` |
| `CAR` | from V13.9 on: after the car was recognised, then after every `INFO` | `vin`, `make`, `model`, `year`, `engine`, `engine_name`, `gearbox`, `gearbox_name`, `proof`, `limits`; the unknown ones are missing |

- `boot`: 8 random hex digits (`esp_random()`), the same until the next start. It links the USB file to the one on the card.
- `INFO` is mandatory because the PC usually connects after `START`.
- `CAR`: in the values a space is written `_`. `gearbox` is `manual`, `automatic` or `unknown`; `proof` says how the engine is known: `code`, `lists`, `code+lists` or `none`; `limits=1` when the board has written limits for this engine. **`vin` is the chassis number:** the file stays on the PC, and the programs here show it nowhere. It is missing when the board was built with `DASH_LOG_VIN 0`.
- `rtc`: local time, no time zone. `rtc_ok=1` only if the clock can be trusted, by the same rule as for deleting logs.
- The `STAT` counters are **cumulative since start**, not per second. `twai_lost` = frames lost before receiving a `seq`: `rx_missed_count` + `rx_overrun_count` from `twai_get_status_info()`. These losses do **not** leave a gap in `seq`; they are visible only here. `usb_drop` and `sd_drop` = records dropped on each path. `usb_max`, `sd_max` = maximum buffer fill, in percent.

## 4. Check examples

    $M,0,493E0,START,fmt=1;fw=V12.4;boot=3FA2910C;reset=POWERON*E228
    $M,1,7A120,MODE,mode=NORMAL;bitrate=500000*32D6
    $F,2,1E8480,T,7E0,8,0322F40C55555555*C1FE
    $F,3,1EAB90,R,7E8,8,0562F40C0C0A5555*CACB
    $F,4,1F0000,R,7E8,8,056703XXXXXXXXXX*4E78
    $F,5,1F1000,Rr,123,8,*25A7
    $F,6,1F2000,R,7DF,0,*5D4B
    $F,7,1F3000,R,17F00010,8,2010000000000000*A84C
    $M,8,2DC6C0,STAT,rx=5;tx=1;twai_lost=0;usb_drop=0;sd_drop=0;bus_err=0;usb_max=1;sd_max=1*6CEC
    $M,9,4C4B40,INFO,fmt=1;fw=V12.4;boot=3FA2910C;mode=NORMAL;rtc=2026-12-15T10:20:30;rtc_ok=1*4DC2

The fifth line has five masked bytes, the sixth is RTR, the seventh has `dlc` 0.

## 5. Seed and key

Project rule: the seed and the key never reach the log. `analyze.py` hides them anyway, but the raw file contains what the board sends. So the firmware MUST mask them with `XX`, for each (ID, direction) pair:

1. Single frame (`0n`): if byte 2 is `27`, `67`, `29` or `69`, the bytes from the fourth inclusive to the end are masked.
2. First frame of a long message (`1n nn`): if byte 3 is one of the four, the bytes from the fifth inclusive are masked, and the pair is marked.
3. `2n` frames on a marked pair: everything is masked except the first byte. The mark is cleared at the next `0n` or `1n` frame on the same pair.

The CRC is computed after masking.

## 6. Bandwidth at 500 kbit/s

Without stuff bits (the fastest case), with 3 bits of pause between frames, a 7-digit `seq` and a 9-digit `t`:

| Frames | Bits per frame | Frames/s | Bytes per line | kB/s |
| --- | --- | --- | --- | --- |
| standard, 8 bytes | 111 | 4505 | 51 | 230 |
| extended, 8 bytes | 131 | 3817 | 56 | 214 |
| standard, 0 bytes | 47 | 10638 | 35 | **372** |

- Design figures: **372 kB/s** theoretical, **230 kB/s** for a bus full of ordinary 8-byte frames.
- Almost only diagnostics pass through the OBD connector. Assuming 500 frames/s: 25 kB/s, about 90 MB per hour. At 230 kB/s it would be 830 MB per hour.
- USB full-speed (12 Mbit/s) has room in theory. The real speed of USB Serial/JTAG with the screen on **has not been measured**. "115200" limits nothing on USB CDC.
- The card runs over SPI and can pause for long when writing. It is the most likely weak point. To be measured on the board.

## 7. The firmware buffer

The queues hold binary records; the text is produced only when writing.

    struct Rec { int64_t t; uint32_t seq; uint32_t id; uint8_t tip, dir, dlc, flags; uint8_t date[8]; };  // 32 bytes with alignment

Recommended: **one ring each for USB and card, of 16384 records = 512 KB each, in PSRAM** (1 MB of 8 MB).

| Load | How much one ring covers |
| --- | --- |
| 500 frames/s (diagnostics) | 32 s |
| 4505 frames/s | 3.6 s |
| 10638 frames/s | 1.5 s |

The TWAI driver queue, 256 frames, covers only 57 ms at 4505 frames/s and 24 ms at 10638. It is now emptied from `loop()`, which sometimes waits for LVGL. The capture MUST have a separate receiving task, with priority above LVGL, that only assigns `seq` and `t`, masks and puts into the rings.

Writing: blocks of 4-16 KB on the card, `flush` at most every 1 s. A new file at every start and at 512 MB at most. Recommended name: `CAN_yyyymmdd_hhmmss.log`.

## 8. When nobody reads the USB

**Drop and count; never wait.**

1. Reception does not write directly to USB or card and does not wait for room in the ring (waiting time 0).
2. Ring full: the **new** record is dropped and `usb_drop` or `sd_drop` is increased. The other path is not affected.
3. The USB task writes a line only if `Serial.availableForWrite()` shows room for all of it. Otherwise it yields and tries again.
4. To be checked on the board: how long `Serial.write()` blocks when the cable is connected but the port is closed, and the effect of `Serial.setTxTimeoutMs(0)`. With time 0 a line may leave only in part; the CRC catches it, but it is counted in `usb_drop`.
5. Without a PC the USB ring fills up. Recommended: after 2 s without progress, empty the ring, add it to `usb_drop` and continue with fresh data. Otherwise, on connection, tens of seconds of old data come first.
6. The board does not wait for DTR: the tools keep DTR and RTS off, so as not to reset it.
7. The capture does not change what the board sends on CAN. In `LISTEN` mode nothing is sent, not even ACK.

## 9. The writing code

The code is the one in `FORMAT.md`, with only the comments translated. The original is compiled and compared with `can_format.py` by the tests.

```c
#include <stdint.h>
#include <stdio.h>

static uint16_t can_crc16(const char *p, size_t n) {
    uint16_t c = 0xFFFF;
    while (n--) {
        c ^= (uint16_t)((uint8_t)*p++) << 8;
        for (int i = 0; i < 8; i++) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
    }
    return c;
}

/* mask: bit i = 1 -> byte i is written as XX. Returns the line length; out has at least 72 bytes. */
static int can_line(char *out, uint32_t seq, uint64_t t_us, char dir, int rtr,
                    uint32_t id, int ext, uint8_t dlc, const uint8_t *data, uint8_t mask) {
    static const char H[] = "0123456789ABCDEF";
    char t[17];
    int k = 16, n;
    if (dlc > 8) dlc = 8;
    t[16] = 0;
    do { t[--k] = H[t_us & 15]; t_us >>= 4; } while (t_us);   /* no %llX, which may be missing from newlib nano */
    n = sprintf(out, ext ? "$F,%lX,%s,%c%s,%08lX,%u," : "$F,%lX,%s,%c%s,%03lX,%u,",
                (unsigned long)seq, t + k, dir, rtr ? "r" : "", (unsigned long)id, (unsigned)dlc);
    for (int i = 0; i < dlc && !rtr; i++) {
        out[n++] = (mask >> i & 1) ? 'X' : H[data[i] >> 4];
        out[n++] = (mask >> i & 1) ? 'X' : H[data[i] & 15];
    }
    n += sprintf(out + n, "*%04X\n", (unsigned)can_crc16(out + 1, (size_t)(n - 1)));
    return n;
}
```

## 10. Lines written by the PC

`capture.py` keeps the board's bytes unchanged and adds its own lines, only between two lines:

    #PC,2026-12-15T10:20:30.123,<TYPE>,<text>

| Type | Role |
| --- | --- |
| `CAPTURE`, `STOP` | start and end |
| `PORT` | `open` / `lost: <reason>` |
| `NOTE` | the operator's note, with the time of the key press |
| `SYNC` | `t=<hex>`: last `t` read, linking the board clock to the PC clock |

Up to PC 3.2 these words were `CAPTURA`, `NOTA`, `deschis` and `pierdut`; the programs still read them.

The firmware MUST NOT write lines that start with `#PC,`.

## 11. Identical frames grouped (V12.6)

Only on the card and, from V13.6, over Wi-Fi, and only when the way there cannot keep up. On USB every frame is still written.

When the buffer of the card or of the network is at least half full, frames identical to the one written just before (same `id`, `dir`, `dlc` and same data, no masked bytes) are no longer written one by one. They are counted and a single marker is written:

    $M,<seq>,<t>,REPEAT,n=<count>;from=<first seq>*<CRC>

- `n`: how many frames are missing from the file. All are identical to the `F` record immediately before the marker.
- `from`: the `seq` of the first missing frame, **decimal**. It comes right after the previous `F` frame.
- The marker's `seq` and `t` are those of the **last** missing frame. The marker does not use up a new number, so `n = seq - from + 1`. The two `t` values also give the frame rate.
- Any other record, for example the `STAT` written every second, ends the counting.
- `STAT` has one more key, `sd_rep`: how many frames were grouped this way on the card since start. For the network: `net_rep` and `net_drop` (V13.6).
- What does not fit in the buffer, including a `REPEAT` marker with its frames, is counted in `sd_drop`, as before.

Octavia3 PC 3.0 knows the marker: the grouped frames count as received, not as missing. Version 2.0 reported `n - 1` missing records for every `REPEAT`.

## 12. The files of the card, over the cable (V13.7)

The only thing the PC writes to the board over USB. One command on a line, ended by `\n`; `tag` is two hexadecimal digits chosen by the PC, and the answer carries them back.

| Command | What it asks |
| --- | --- |
| `LIST <tag>` | the files, as the same JSON as `GET /v1/logs` in [NETWORK_EN.md](NETWORK_EN.md) |
| `READ <tag> <folder>/<name> <from>` | a file, from this byte on |
| `DONE <tag> <folder>/<name> <bytes>` | the PC has the whole file |
| `STOP` | no more lines |

Any other line is ignored. None of them reaches the car. The answer:

    $L,<tag>,<offset>,<base64>*<CRC>
    $L,<tag>,END,<bytes>*<CRC>
    $L,<tag>,NO,<word>*<CRC>

- The CRC is the one from section 1. `offset` and `bytes` are decimal; a line carries at most 177 bytes of the file.
- `<word>`: `engine` (it is running), `card`, `file`, `busy`, `size`, `taken` (the network reads the card now).
- These lines have no `seq` and are not part of the capture: Octavia3 PC takes them out and writes the rest to the file. They take only the room the capture leaves.
- After a lost or damaged line the PC sends `STOP`, then `READ` again from the last good byte.
