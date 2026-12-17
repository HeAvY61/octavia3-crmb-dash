#include "net_memory.h"

#include <memory>
#include <new>
#include <stdio.h>
#include <string.h>

uint32_t SectorMemory::checkOf(const Record &record) {
    uint32_t hash = 2166136261u; // FNV-1a
    const auto *bytes = reinterpret_cast<const uint8_t *>(&record);
    for (size_t i = 0; i < offsetof(Record, check); ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

void SectorMemory::begin(FlashSectors *sectors) {
    sectors_ = sectors;
    erases_ = 0;
    slot_ = NONE;
    changesEnd_ = SLOT;
    memset(&record_, 0, sizeof(record_));
    std::unique_ptr<Record> found(new (std::nothrow) Record);
    if (sectors == nullptr || found == nullptr) return;
    for (uint8_t i = 0; i < SLOTS; ++i) {
        const bool good = read(i, 0, found.get(), sizeof(Record)) && found->magic == MAGIC && found->check == checkOf(*found);
        if (!good || (slot_ != NONE && static_cast<int32_t>(found->sequence - record_.sequence) <= 0)) continue;
        memcpy(&record_, found.get(), sizeof(Record));
        slot_ = i;
    }
    memset(found.get(), 0, sizeof(Record));
    if (slot_ != NONE) readChanges();
    // What is not the record goes: an older one, when the power was cut, or what was there before.
    for (uint8_t sector = 0; sector < 2; ++sector) {
        const uint8_t first = sector * 2, second = first + 1;
        if (slot_ != first && slot_ != second) {
            if (!blank(first) || !blank(second)) eraseSector(sector);
        } else if (const uint8_t other = slot_ ^ 1; !blank(other)) wipe(other);
    }
    last_ = state();
}

void SectorMemory::readChanges() {
    Change changes[64];
    for (size_t at = sizeof(Record); at < SLOT; at += sizeof(changes)) {
        const size_t left = SLOT - at, size = left < sizeof(changes) ? left : sizeof(changes);
        if (!read(slot_, at, changes, size)) return;
        for (size_t i = 0; i < size / sizeof(Change); ++i) {
            const Change &change = changes[i];
            uint32_t word;
            memcpy(&word, &change, sizeof(word));
            if (word == Change::BLANK) {
                changesEnd_ = at + i * sizeof(Change);
                return;
            }
            const bool whole = (change.entry ^ change.notEntry) == 0xFF && (change.value ^ change.notValue) == 0xFF;
            if (whole && change.entry < ENTRIES && record_.entries[change.entry].size == 1) record_.entries[change.entry].data[0] = change.value;
        }
    }
}

bool SectorMemory::addChange(const Entry &entry) {
    if (sectors_ == nullptr || slot_ == NONE || changesEnd_ + sizeof(Change) > SLOT) return false;
    const auto index = static_cast<uint8_t>(&entry - record_.entries);
    const Change change = {index, entry.data[0], static_cast<uint8_t>(~index), static_cast<uint8_t>(~entry.data[0])};
    Change back = {};
    const size_t at = changesEnd_;
    changesEnd_ += sizeof(Change); // also when it fails: the place is no longer blank
    return write(slot_, at, &change, sizeof(change)) && read(slot_, at, &back, sizeof(back)) &&
           memcmp(&change, &back, sizeof(back)) == 0;
}

bool SectorMemory::full(uint8_t slot, uint32_t word) {
    uint32_t words[64];
    for (size_t at = 0; at < SLOT; at += sizeof(words)) {
        if (!read(slot, at, words, sizeof(words))) return false;
        for (const uint32_t now : words)
            if (now != word) return false;
    }
    return true;
}

bool SectorMemory::eraseSector(uint8_t sector) {
    ++erases_;
    return sectors_->erase(sector);
}

SectorMemory::State SectorMemory::state() {
    State now;
    now.erases = erases_;
    if (sectors_ == nullptr) return now;
    for (uint8_t i = 0; i < SLOTS; ++i) {
        if (i == slot_) continue;
        if (blank(i)) ++now.free;
        else if (!full(i, 0)) ++now.left;
    }
    return now;
}

// A bit of the flash can always be written to 0; only an erase makes it 1 again.
void SectorMemory::wipe(uint8_t slot) {
    if (full(slot, 0)) return;
    const uint32_t zeros[64] = {};
    for (size_t at = 0; at < SLOT; at += sizeof(zeros)) write(slot, at, zeros, sizeof(zeros));
    if (!full(slot, 0) && slot / 2 != slot_ / 2) eraseSector(slot / 2); // it must not stay readable
}

uint8_t SectorMemory::blankSlot() {
    for (uint8_t i = 0; i < SLOTS; ++i)
        if (i != slot_ && blank(i)) return i;
    const uint8_t sector = slot_ == NONE ? 0 : slot_ / 2 ^ 1;
    return eraseSector(sector) ? sector * 2 : NONE;
}

SectorMemory::Entry *SectorMemory::find(const char *name) {
    for (Entry &entry : record_.entries)
        if (entry.size > 0 && strncmp(entry.name, name, sizeof(entry.name)) == 0) return &entry;
    return nullptr;
}

size_t SectorMemory::read(const char *name, void *out, size_t size) {
    const Entry *entry = find(name);
    if (entry == nullptr || entry->size != size || size > sizeof(entry->data)) return 0;
    memcpy(out, entry->data, size);
    return size;
}

bool SectorMemory::write(const char *name, const void *data, size_t size) {
    Entry *entry = find(name);
    for (Entry &other : record_.entries)
        if (entry == nullptr && other.size == 0) entry = &other;
    if (entry == nullptr || size == 0 || size > sizeof(entry->data) || strlen(name) >= sizeof(entry->name)) return false;
    if (size == 1 && entry->size == 1) {
        entry->data[0] = *static_cast<const uint8_t *>(data);
        return addChange(*entry) || save();
    }
    memset(entry, 0, sizeof(*entry));
    snprintf(entry->name, sizeof(entry->name), "%s", name);
    entry->size = static_cast<uint32_t>(size);
    memcpy(entry->data, data, size);
    return save();
}

void SectorMemory::erase(const char *name) {
    Entry *entry = find(name);
    if (entry == nullptr) return;
    memset(entry, 0, sizeof(*entry));
    save();
}

bool SectorMemory::save() {
    if (sectors_ == nullptr) return false;
    record_.magic = MAGIC;
    ++record_.sequence;
    record_.check = checkOf(record_);
    std::unique_ptr<Record> back(new (std::nothrow) Record);
    const uint8_t next = back == nullptr ? NONE : blankSlot(), old = slot_;
    if (next == NONE) return false;
    const bool stored = write(next, 0, &record_, sizeof(record_)) && read(next, 0, back.get(), sizeof(Record)) &&
                        memcmp(back.get(), &record_, sizeof(Record)) == 0;
    memset(back.get(), 0, sizeof(Record));
    if (!stored) {
        wipe(next);
        last_ = state();
        return false;
    }
    slot_ = next;
    changesEnd_ = sizeof(Record);
    if (old != NONE) wipe(old);
    last_ = state();
    return true;
}
