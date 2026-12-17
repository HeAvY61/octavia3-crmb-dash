#pragma once

#include <atomic>
#include <stddef.h>
#include <stdint.h>

#include "net_store.h"

/*
 * The place where the network data is kept: two sectors of the flash, each with two slots. Not in
 * the settings memory (NVS): there, what is erased stays readable until its page is reused, and a
 * forgotten password must not stay anywhere.
 *
 * Each change writes the whole record in a blank slot, checks it, then writes zeros over the old
 * one. A power cut at any moment leaves either the old record or the new one; begin() finishes
 * what was cut.
 *
 * An erase stops the screen for 15 to 30 ms, a write does not. So the sectors are erased only in
 * begin(), before there is a picture, or when there is no blank slot left; after begin() there are
 * at least two. A value of one byte (the switches) is added after the record, in the blank rest
 * of its slot.
 * No Arduino dependency: tests/test_wifi_link.cpp.
 */
class FlashSectors {
public:
    static constexpr size_t SECTOR = 4096;
    virtual bool read(uint8_t sector, size_t at, void *out, size_t size) = 0; // sector 0 or 1
    virtual bool write(uint8_t sector, size_t at, const void *data, size_t size) = 0; // where it is blank, or zeros
    virtual bool erase(uint8_t sector) = 0;

protected:
    ~FlashSectors() = default;
};

class SectorMemory final : public NetMemory {
public:
    // Without sectors everything is kept only until the power is cut. It may erase: before the picture.
    void begin(FlashSectors *sectors);

    struct State { // looks at each byte, tells nothing of what is there
        uint8_t left = 0; // slots with something in them besides the record, ones and zeros: must be 0
        uint8_t free = 0; // blank slots: changes that need no erase
        uint16_t erases = 0; // since the start
    };
    State state();
    State lastState() const { return last_; } // of the last change; for the other tasks

    size_t read(const char *name, void *out, size_t size) override;
    bool write(const char *name, const void *data, size_t size) override;
    void erase(const char *name) override;

private:
    static constexpr uint32_t MAGIC = 0x31544E4F; // "ONT1"
    static constexpr uint8_t ENTRIES = 4, SLOTS = 4, NONE = SLOTS;
    static constexpr size_t SLOT = FlashSectors::SECTOR / 2;
    struct Entry {
        char name[12];
        uint32_t size; // 0 = free
        uint8_t data[320];
    };
    struct Record {
        uint32_t magic, sequence;
        Entry entries[ENTRIES];
        uint32_t check;
    };
    struct Change { // of a value of one byte
        static constexpr uint32_t BLANK = 0xFFFFFFFF;
        uint8_t entry, value, notEntry, notValue;
    };
    static_assert(sizeof(Record) % 4 == 0 && sizeof(Record) < SLOT && sizeof(Change) == 4, "The changes fit after the record");

    static uint32_t checkOf(const Record &record);
    Entry *find(const char *name);
    bool save();
    bool read(uint8_t slot, size_t at, void *out, size_t size) { return sectors_->read(slot / 2, slot % 2 * SLOT + at, out, size); }
    bool write(uint8_t slot, size_t at, const void *data, size_t size) { return sectors_->write(slot / 2, slot % 2 * SLOT + at, data, size); }
    bool full(uint8_t slot, uint32_t word); // nothing else but this word
    bool blank(uint8_t slot) { return full(slot, 0xFFFFFFFF); }
    void wipe(uint8_t slot);
    bool eraseSector(uint8_t sector);
    uint8_t blankSlot();
    void readChanges();
    bool addChange(const Entry &entry);

    FlashSectors *sectors_ = nullptr;
    Record record_ = {};
    uint8_t slot_ = NONE; // the one that holds the record
    uint16_t erases_ = 0;
    std::atomic<State> last_{State{}};
    size_t changesEnd_ = SLOT; // where the next change goes; at the end there is no room
};
