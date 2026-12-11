// The game's table of unfinished new vehicles and its pool of script references: what they hold, read through a
// function that says whether the bytes were readable. No game here (pending_test.cpp checks it); the game side is
// pendingguard.h.
//
// Ported from gecko-vimp (https://github.com/Geckomacabre/vimp, commit c4a47fe), crates/vimp-asi/src/pending.rs,
// GPL-3.0-or-later, Copyright (c) the vimp contributors. That file says both tables were found by ReVIved-MP
// (DerpyLeader), whose cars and object scans filled them until the game stopped.
// Changed: written in C++; the pointer to the entity manager is read here from the address given by the caller.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

namespace pending {

// RVAs from the image's preferred base 0x140000000 (build b99f876b).
constexpr uint32_t kManagerRva = 0x99AAD30;  // pointer to the world entity manager
constexpr uint64_t kVehicleSet = 0x3290;     // in it: u32 capacity, u32 count, u32 ids[100] (an id: the object's +0x9C)
constexpr uint32_t kRefPoolRva = 0x98F84A0;  // pointer to the script reference pool: capacity u32 +0x0C, used u32 +0x10
// The table's size on this build (anything else: not the table this was written for).
constexpr uint32_t kCapacity = 100;
// New vehicles wait while this many are listed. The insert has no bounds check and the field after the table is a
// lock word: the 101st entry deadlocks the game.
constexpr uint32_t kMaxPending = 60;
// A car of ours still listed this long after it appeared has not been finished by the game.
constexpr uint64_t kSettleMs = 3000;
// The share of the reference pool above which it is worth saying.
constexpr float kRefPoolMaxUse = 0.25f;

struct Table {
    uint32_t capacity = 0;
    std::vector<uint32_t> ids;
    // Room for one more vehicle (an unknown layout: none).
    bool room() const { return capacity == kCapacity && ids.size() < kMaxPending; }
    bool has(uint32_t id) const {
        for (uint32_t i : ids)
            if (i == id) return true;
        return false;
    }
};

// The table from the manager's address; `read(addr, buf, n)` is true when the n bytes were readable. false:
// unreadable or not shaped as expected.
template <typename Read> bool readTable(uint64_t manager, Read read, Table& out) {
    uint8_t head[8];
    if (manager < 0x10000 || !read(manager + kVehicleSet, head, sizeof head)) return false;
    uint32_t capacity, count;
    std::memcpy(&capacity, head, 4);
    std::memcpy(&count, head + 4, 4);
    if (capacity != kCapacity) return false;
    // A count past the capacity has already run over the lock word: report it as full.
    uint32_t n = count < capacity ? count : capacity;
    out.capacity = capacity;
    out.ids.assign(n, 0);
    if (n && !read(manager + kVehicleSet + 8, out.ids.data(), n * 4)) return false;
    return true;
}

// The share of a pool in use, from its header bytes at +0x0C (capacity) and +0x10 (in use); -1: not a pool.
inline float poolUse(const uint8_t (&header)[0x14]) {
    uint32_t cap, used;
    std::memcpy(&cap, header + 0x0C, 4);
    std::memcpy(&used, header + 0x10, 4);
    if (!cap || used > cap) return -1.f;
    return static_cast<float>(used) / static_cast<float>(cap);
}

}  // namespace pending
