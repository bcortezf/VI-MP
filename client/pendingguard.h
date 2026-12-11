// The pending vehicle guard in the game (pending.h has the tables): no new car is asked for while the game's table
// of unfinished vehicles is nearly full, and a car of ours that is still listed 3 s after it appeared, or that we are
// about to delete, is taken off with the game's own remove. Also reads how full the script reference pool is.
// vimp.ini: pending_guard=1 (default), 0 off, watch (look and log, the remove is never called).
// Included by vimp.cpp inside its namespace, after animsync.h; log lines start "pending guard:" and "ref pool:".
//
// Ported from gecko-vimp (https://github.com/Geckomacabre/vimp, commit c4a47fe), crates/vimp-asi/src/pending.rs and
// its uses in game.rs, GPL-3.0-or-later, Copyright (c) the vimp contributors; both tables were found by ReVIved-MP
// (DerpyLeader). Changed: written in C++ for VI:MP's client; the object comes from the handle as ped guard gets it.
#pragma once

bool readBytes(uintptr_t a, void* out, size_t n) {
    __try {
        std::memcpy(out, reinterpret_cast<const void*>(a), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The game's "object of this script reference" (resolveEntity), checked before it is relied on here.
const GameFn kObjectFromRef = {
    0xC51680, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x46, 0x5C, 0x7E, 0xFF, 0x48, 0x85, 0xC0, 0x74, 0x1E, 0x48}, "object lookup"};

// A vehicle's object and its id (u32 at +0x9C, a vehicle's has (id & 0x3E0000) == 0x40000); false: not one now.
bool vehicleObject(Vehicle v, uintptr_t& object, uint32_t& id) {
    object = resolveEntity(&v);
    if (!object || !readU32(object + 0x9C, id)) return false;
    return (id & 0x3E0000) == 0x40000;
}

namespace newcars {

constexpr uint32_t kRemoveRva = 0x3F30D40;  // (manager, vehicle object): takes the table's lock, removes the id
// The remove's first bytes: its prologue and its read of the vehicle table's lock word (+0x3458).
constexpr uint8_t kRemoveHead[22] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55,
                                     0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x81, 0x58, 0x34, 0x00, 0x00};

int g_state = -1;  // -1 not checked, 0 off, 1 on
uintptr_t g_base = 0;
struct Fresh {
    Vehicle v;
    uint64_t at = 0;
};
std::vector<Fresh> g_fresh;
int g_taken = 0, g_waits = 0;
bool g_waiting = false;
uint32_t g_high = 0;
uint64_t g_lastTable = 0, g_lastPool = 0, g_lastWaitLog = 0;

bool table(pending::Table& t) {
    uint64_t mgr = 0;
    if (!readU64(g_base + pending::kManagerRva, mgr)) return false;
    return pending::readTable(mgr, [](uint64_t a, void* b, size_t n) { return readBytes(static_cast<uintptr_t>(a), b, n); }, t);
}

// The reference pool in words, and its share in use (-1: not readable).
float refPool(char* text, size_t size) {
    uint64_t pool = 0;
    uint8_t h[0x14];
    if (!readU64(g_base + pending::kRefPoolRva, pool) || pool < 0x10000 || !readBytes(static_cast<uintptr_t>(pool), h, sizeof h)) {
        std::snprintf(text, size, "not readable");
        return -1.f;
    }
    float use = pending::poolUse(h);
    uint32_t cap = 0, used = 0;
    std::memcpy(&cap, h + 0x0C, 4);
    std::memcpy(&used, h + 0x10, 4);
    if (use < 0) std::snprintf(text, size, "not shaped as a pool (%u of %u)", used, cap);
    else std::snprintf(text, size, "%u of %u in use (%.0f%%)", used, cap, use * 100.f);
    return use;
}

bool init() {
    if (g_state >= 0) return g_state == 1;
    g_state = 0;
    if (!g_cfg.pendingGuard) {
        logf("pending guard: off (pending_guard=0)");
        return false;
    }
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_base) {
        logf("pending guard: off: no game image");
        return false;
    }
    uint8_t head[sizeof kRemoveHead] = {};
    if (!readBytes(g_base + kRemoveRva, head, sizeof head) || std::memcmp(head, kRemoveHead, sizeof head) != 0) {
        logf("pending guard: off: the remove at +0x%X is not what the dump has (%s)", kRemoveRva, headText(g_base, kRemoveRva).c_str());
        return false;
    }
    if (!headMatches(g_base, kObjectFromRef)) {
        logf("pending guard: off: the %s at +0x%X is not what the dump has (%s)", kObjectFromRef.what, kObjectFromRef.rva,
             headText(g_base, kObjectFromRef.rva).c_str());
        return false;
    }
    g_state = 1;
    pending::Table t;
    bool read = table(t);
    char listed[64];
    std::snprintf(listed, sizeof listed, "%zu of %u listed", t.ids.size(), t.capacity);
    char pool[96];
    refPool(pool, sizeof pool);
    logf("pending guard: on (%s; table %s; new cars wait at %u)", g_cfg.pendingGuard == 2 ? "watch only" : "takes stuck cars off",
         read ? listed : "not readable yet", pending::kMaxPending);
    logf("ref pool: %s", pool);
    return true;
}

// May a new car be asked for now? false while the table holds kMaxPending or more.
bool room(const char* what) {
    if (!init()) return true;
    pending::Table t;
    if (!table(t) || t.room()) {
        if (g_waiting) logf("pending guard: room again: new cars are asked for");
        g_waiting = false;
        return true;
    }
    uint64_t now = nowMs();
    if (!g_waiting && now - g_lastWaitLog >= 5000) {
        g_lastWaitLog = now;
        logf("pending guard: %zu vehicles unfinished in the game's table: %s waits (time %d)", t.ids.size(), what, ++g_waits);
    }
    g_waiting = true;
    return false;
}

// A car of ours appeared: looked at once, kSettleMs from now.
void made(Vehicle v) {
    if (!init() || !v.valid()) return;
    g_fresh.push_back({v, nowMs()});
}

bool guardedRemove(uintptr_t mgr, uintptr_t object) {
    __try {
        reinterpret_cast<void (*)(uintptr_t, uintptr_t)>(g_base + kRemoveRva)(mgr, object);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Takes `v` off the table if it is listed.
void takeOff(Vehicle v, const char* when) {
    pending::Table t;
    uintptr_t object = 0;
    uint32_t id = 0;
    uint64_t mgr = 0;
    if (!ENTITY::DOES_ENTITY_EXIST(v) || !vehicleObject(v, object, id) || !table(t) || !t.has(id)) return;
    if (g_cfg.pendingGuard == 2) {
        logf("pending guard: a car of ours (id 0x%08X) is still listed %s (watch: left there)", id, when);
        return;
    }
    if (!readU64(g_base + pending::kManagerRva, mgr)) return;
    if (!guardedRemove(static_cast<uintptr_t>(mgr), object)) {
        g_state = 0;
        logf("pending guard: off: the game's remove failed (guarded)");
        return;
    }
    pending::Table after;
    bool gone = table(after) && !after.has(id);
    logf("pending guard: a car of ours (id 0x%08X) was still listed %s: taken off%s (%d so far, %zu listed)", id, when,
         gone ? "" : " (it is still there)", ++g_taken, after.ids.size());
}

// A car of ours is about to be deleted: a deleted vehicle would stay listed for good.
void beforeDelete(Vehicle v) {
    if (!init() || !v.valid()) return;
    for (auto it = g_fresh.begin(); it != g_fresh.end();) it = it->v == v ? g_fresh.erase(it) : it + 1;
    takeOff(v, "when deleted");
}

void step(uint64_t now) {
    if (!init()) return;
    // takeOff may not run inside the loop over g_fresh: the entries due are taken out first.
    std::vector<Vehicle> due;
    for (auto it = g_fresh.begin(); it != g_fresh.end();) {
        if (now - it->at < pending::kSettleMs) {
            ++it;
            continue;
        }
        due.push_back(it->v);
        it = g_fresh.erase(it);
    }
    for (Vehicle v : due)
        if (g_state == 1) takeOff(v, "3 s after it appeared");
    if (now - g_lastTable >= 5000) {
        g_lastTable = now;
        pending::Table t;
        if (table(t) && t.ids.size() > g_high && t.ids.size() >= 10) {
            g_high = static_cast<uint32_t>(t.ids.size());
            logf("pending guard: %u vehicles unfinished in the game's table (of %u), the most so far", g_high, t.capacity);
        }
    }
    if (now - g_lastPool >= 60000) {
        g_lastPool = now;
        char pool[96];
        if (refPool(pool, sizeof pool) > pending::kRefPoolMaxUse) logf("ref pool: %s", pool);
    }
}

}  // namespace newcars
