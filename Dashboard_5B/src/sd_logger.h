#pragma once

#include <stddef.h>
#include <stdint.h>

#include "log_format.h"
#include "screen_shot.h"

/*
 * CSV log on the board's microSD card (MOSI 11, SCK 12, MISO 13).
 *
 * CS is on EXIO4 (CH422G, I2C). The board has a single SPI device, so CS
 * is pulled low once in setup(), before the tasks start: after that, I2C
 * is left to the touch panel, the RTC and the buzzer. Before pulling it
 * low, setup() holds it high for a short time: the edge ends a command
 * left unfinished in the card if the board was reset during a write.
 *
 * GPIO12, the clock of the card, can not also drive the light of the screen: src/ui/globals.h
 * checks it. Change DASH_SD_LOG only here: a #define in the .ino does not reach sd_logger.cpp.
 *
 * In the Arduino IDE, Core Debug Level stays "None": on every transfer the SD
 * library drives a nonexistent CS pin, and the core would write an error each time.
 *
 * The card must be formatted as FAT32: the library does not
 * read exFAT, the factory format of cards of 64 GB or larger.
 *
 * The files of one startup share the same base name: the rows in
 * "X.csv", the events in "X_EV.csv". Each appears only when it
 * has something to hold. The data reaches the card every 5 s or
 * every 4 KB, so a power cut loses at most the last few seconds.
 *
 * The raw CAN capture (src/can_capture.h) is a separate file, CAN_*.log in the
 * same folder, written only in listening mode or with the "Captura" (capture)
 * switch on. A new file starts at 256 MB, always with an INFO record. The capture
 * stops below 200 MB of free space, so the normal log still has room. The cleanup
 * never deletes these files: they are removed by hand, on the PC.
 *
 * Pictures of the screen (src/screen_shot.h) go to /SHOT, one at a time,
 * written in small parts between the other files. They are not deleted by
 * themselves either: with 50 pictures on the card a new one is refused.
 *
 * The Card page counts these three kinds of files and deletes one kind when the
 * user asks for it. Only names this program can write, only in /LOG and /SHOT, and
 * never a file that is being written. Everything else on the card is left alone.
 *
 * Cleanup: once per mount, after the first trusted time received through
 * setClock(), the sessions (both files) that started more than 7 days ago
 * are deleted, if the PC has already copied them (src/sd/copied_list.h). The last 10 sessions with a date and with rows stay, however
 * old (those with events only do not count); of those without a date
 * (LOGnnnnn) the last 20 stay. The current session, files dated in the
 * future and those whose name is not exactly a log name are not deleted.
 */
#ifndef DASH_SD_LOG
#define DASH_SD_LOG 1
#endif

enum class SdLogStatus : uint8_t {
    Disabled, // disabled at build time or begin() failed
    NoCard,   // card absent or cannot be mounted; retried rarely
    Ready,    // card mounted, no file yet (there is no real data)
    Writing,  // writing
    Full,     // not enough space
    Error     // write failed; being remounted
};

enum class SdCaptureStatus : uint8_t {
    Off,
    Waiting, // on, but nothing is written yet: no card or no record
    Writing,
    Full     // too little free space; the records are dropped and counted
};

enum class SdShotStatus : uint8_t {
    None, // nothing asked yet
    Busy, // the pixels must not change until this ends
    Saved,
    NoCard,
    Full,
    Limit, // MAX_SHOTS pictures on the card already
    Error
};

enum class SdFiles : uint8_t { Logs, Captures, Shots, Count };

struct SdFileTotals {
    uint32_t files = 0, kilobytes = 0;         // all of this kind
    uint32_t freeFiles = 0, freeKilobytes = 0; // without those being written: can be deleted
    uint32_t newFiles = 0, newKilobytes = 0;   // of these, not on the PC yet
};

enum class SdFilesStatus : uint8_t {
    Unknown,  // not counted yet
    Counting,
    Deleting,
    Ready,
    NoCard,
    Error
};

namespace sdlog {
class LogReader; // src/sd/log_reader.h
}

enum class SdDeleteResult : uint8_t {
    None,
    Done,
    Changed, // the files are not those the user confirmed; nothing was deleted
    Partial  // some could not be deleted, or the card failed
};

class SdLogger {
public:
    // Starts the writer task. Does not wait for the card. CS must already be low.
    // boot: the random number from the START record, for captures without a date.
    bool begin(uint32_t boot);
    // Non-blocking, safe from loop() and from the LVGL task; not
    // from interrupts. If the queue is full, the line is lost and
    // counted; the interface and CAN never wait for the card.
    bool row(const LogRow &row);
    // The type has at most 15 characters, the text 191; the rest is cut off.
    bool event(const LogTime &time, const char *type, const char *text);
    // The same, and every events file opened later begins with it too: who the car is (V13.9).
    bool firstEvent(const LogTime &time, const char *type, const char *text);
    // The current time, from loop(), about once per second. trusted = false
    // or now.rtcValid = false: nothing is deleted (without any error). A
    // time before the build date is not trusted either. Non-blocking; false
    // if it did not fit in the queue (not counted as a lost line).
    bool setClock(const LogTime &now, bool trusted);

    SdLogStatus status() const;
    // Name of the current file; "-" if there is none. Stable text
    // for display: its memory is reused only after eight more files.
    const char *fileName() const;
    uint32_t linesWritten() const; // that reached the card
    uint32_t linesDropped() const; // lost for good
    uint32_t freeMegabytes() const;

    // The raw capture file. It follows canCapture.cardOn().
    SdCaptureStatus captureStatus() const;
    const char *captureFile() const; // like fileName(); the last file, also after the stop
    uint32_t captureKilobytes() const; // in this file

    // Saves a picture. Returns at once; the card task reads `pixels` while the status
    // is Busy. false: another one is being written, or there is no card task.
    // page: the page title; only its letters go into the file name.
    bool saveShot(const uint16_t *pixels, uint16_t width, uint16_t height, const char *page, const LogTime &time);
    SdShotStatus shotStatus() const;
    const char *shotFile() const; // the last one; stable like fileName()

    // Files on the card. Both return at once; false while another request is running.
    // The totals are valid when the status is Ready.
    bool countFiles();
    // confirmed: the totals the user has seen. If they are no longer true, nothing is
    // deleted (Changed).
    bool deleteFiles(SdFiles kind, const SdFileTotals &confirmed);
    SdFilesStatus filesStatus() const;
    SdFileTotals fileTotals(SdFiles kind) const;
    SdDeleteResult deleteResult() const;
    uint32_t deletedFiles() const; // in the current or last deletion
    uint32_t totalMegabytes() const;

    // For the network: files of the card, read by the card task. wake() after each request.
    sdlog::LogReader &reader();
    void wake();
};

extern SdLogger sdLogger;
