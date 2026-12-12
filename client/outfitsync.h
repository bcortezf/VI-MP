// What a player wears, the same in every game: we read our own ped's clothes (the game's outfit capture) once a
// second and send the list when it changes (NODE_OUTFIT, outfit.h); a copy of another player is dressed in theirs,
// one copy at a time, with the game's outfit commands and its own outfit request, then read back and dressed again
// while items are missing (outfit.h decides). A copy whose model is not its player's is not dressed.
// vimp.ini: outfit_sync=1 (default); 0: nothing read, sent or put on. outfit_body=1 (default): the copy's own body goes
// into the outfit first and only items that have a slot are put in (2: also only those the game says fit the body).
// outfit_allow=1 (default): before a copy is dressed, the body key of each of its items is added to the game's list of
// allowed bodies, which the title fills only for its two lead characters (ReVIved's A115: without it the game drops
// those items, and a copy wore 13 to 17 of its player's 33). Included by vimp.cpp inside its namespace, after
// weaponsync.h; log lines start "outfit:".
//
// Ported from ReVIved-MP (https://github.com/ReVIvedMP/ReVIved-MP, commit 60ea182), client/src/game/dedicated.rs
// (`read_outfit`, `Actor::stream_items`, `Actor::dress`, `release_outfit`, notes A77, A115 and A126),
// GPL-3.0-or-later, Copyright (c) the ReVIvedMP contributors; and from viper (https://github.com/viper-community/viper,
// commit e13baa4), crates/viper-rt/src/engine.rs (`outfit_items`, `outfit_request`) with the addresses, offsets and
// native hashes of crates/viper-layout/src/game.rs, GPL-3.0-or-later, Copyright (c) the viper contributors.
// Changed: written in C++ for VI:MP's client; natives are called by hash through ViceHook, the game's functions only
// after their first bytes match the dump, every call and read guarded; the list is not written into the outfit
// directly and the outfit's asset references are not used (see outfit.h); the copy must pass the ped guard and have
// its clothes part before it is captured or dressed (ReVIved's A126 crash). `outfit_allow` from the same file (A115),
// with longer first bytes checked (they also pin the list the add writes and its count).
// The body step (outfit_body) is ported from vimp (gecko-vimp, https://github.com/Geckomacabre/vimp, commit c4a47fe),
// crates/vimp-asi/src/look.rs (`Dresser`, Step::Create), GPL-3.0-or-later, Copyright (c) the vimp contributors.
// Changed: the fit test that gecko took out (it answers only for items already loaded) is kept as outfit_body=2 and is
// skipped when it would leave nothing.
// outfit_mode (vimp.ini): 0 pool (default), 1 metaped inventory dress (Kerosene), 2 auto — pool then metaped if partial.
#pragma once
#include "outfit_metaped.h"

namespace osync {

// ---- the game's functions (addresses in game_scarlett_master.exe, checked 2026-12-11) ------------------------
// bool Outfit_Request(u32 outfit, i32 owner, Functor32* done, Functor32* failed): streams the outfit's items in. The
// script command wraps it in a script callback (it needs a script task); the game's own apply path passes zeros.
const GameFn kRequest = {
    0x27993D0, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0x89, 0xCE, 0x48, 0x8D}, "outfit request"};
const GameFn kLockEnter = {
    0x4B40, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x69, 0x1C, 0x48}, "lock enter"};
const GameFn kLockLeave = {
    0x4D9DAB0, {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF}, "lock leave"};
// OutfitEntry* Outfit_Lookup(u32 outfit), under the outfit pool's lock.
const GameFn kLookup = {
    0x2772490, {0x0F, 0xB7, 0xC1, 0x3B, 0x05, 0x3B, 0x10, 0x13, 0x05, 0x73, 0x21, 0xC1, 0xE0, 0x07, 0x48, 0x8D}, "outfit lookup"};
// `lea rcx, [rip+X]; call Lock_Enter` in an outfit function: X is the outfit pool's lock (+0x7895AB8).
constexpr uint32_t kLockRead = 0x27724C7, kLock = 0x7895AB8;
constexpr uint8_t kLockReadHead[7] = {0x48, 0x8D, 0x0D, 0xEA, 0x35, 0x12, 0x05};
constexpr uint32_t kItemCount = 76, kItems = 80, kMaxItems = 255;
constexpr int32_t kOwnerScript = 6;

// The outfit natives (viper-layout's command table: each handler's hash and the dump's handler head match).
constexpr uint64_t kCreate = 0xF3C87E2F9F2FF6B1ull;     // () -> u32 outfit (low half 0xFFFF: none free)
constexpr uint64_t kRelease = 0x8D7FC24751107432ull;    // (u32 outfit)
constexpr uint64_t kCapture = 0xB50C7619AE6B8700ull;    // (ped, u32 outfit) -> bool: everything the ped wears now
constexpr uint64_t kAddItem = 0x702229C7017811F7ull;    // (u32 outfit, u64 hash | variant << 32) -> bool
constexpr uint64_t kRequestId = 0xAFA09F8BEEEE7FB7ull;  // (u32 outfit) -> 12 bytes in 2 cells
constexpr uint64_t kIsLoaded = 0xFCB8DFE9665755DBull;   // (12-byte request in 2 cells) -> bool
constexpr uint64_t kApply = 0x33E80177B03DA5B6ull;      // (ped, 12-byte request in 2 cells, bool false) -> bool
constexpr int kClothesPart = 5;                         // kPedParts[5] in animsync.h: the ped's clothing component
// The body step (outfit_body; gecko's look.rs, as the game's shower script dresses a ped).
constexpr uint64_t kBody = 0xC4A66B60B1AB2291ull;  // (ped, u32 outfit) -> bool: the ped's own body, no clothes, into it
constexpr uint64_t kSlot = 0xDD880D8F2B9452E2ull;  // (u32 item) -> u32: the item's slot (0: none)
constexpr uint64_t kFits = 0x8822848B713C385Eull;  // (ped, u32 item) -> bool: fits the ped's body (loaded items only)

// outfit_allow (ReVIved's A115). An item with an owner-specific variant has an "owner body" property: the lookup gives
// its entry (the body key at +8), and both the add-item command and the outfit request drop the item unless that key
// is on the game's list (count +0x78A94DC, array +0x78A94E0), which the title fills for its two lead characters only.
// void* ItemBody_Find(u32 hash, u32 variant, u32 0), 17 bytes checked.
constexpr uint32_t kItemBody = 0x3E49960;
constexpr uint8_t kItemBodyHead[17] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x89, 0xD6, 0x89, 0xCA, 0x44, 0x89, 0xC3, 0x44, 0x89, 0xC1};
// void Bodies_Add(u64 key): the title's own add (no duplicates); its first 24 bytes read the array and the count.
constexpr uint32_t kBodiesAdd = 0x2776A40, kBodiesCount = 0x78A94DC;
constexpr uint8_t kBodiesAddHead[24] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48,
                                        0x8B, 0x05, 0x8E, 0x2A, 0x13, 0x05, 0x8B, 0x15, 0x84, 0x2A, 0x13, 0x05};

int g_on = -1;  // -1 not checked, 0 off, 1 on
bool g_allow = false;
std::unordered_set<uint64_t> g_allowSeen;  // items whose body was looked up already
int g_bodiesAdded = 0;
int g_body = 0;  // the body step: 0 off, 1 body and slots, 2 also the fit test
uintptr_t g_base = 0;
wsync::RateLog g_rate;

// Ours: what we last read and sent.
outfit::List g_mine;
uint32_t g_mineFold = 0, g_sentFold = 0;
bool g_haveMine = false;
uint64_t g_lastRead = 0;
int g_readFails = 0;

// Each copy: its player's list, and the dressing.
struct Copy {
    outfit::Assembler parts;
    outfit::List list;      // its player's, whole
    uint32_t fold = 0;      // of `list` (0: none yet)
    Ped ped;                // the copy it is for
    uint64_t pedSince = 0;  // when we first saw that ped
    uint32_t dressedFold = 0;  // the list it was last dressed from (done or given up)
    uint64_t modelSaid = 0;    // the copy's model we said is not its player's
    // The dressing under way (only one copy at a time has one).
    bool busy = false;
    outfit::Dress job;
    uint32_t jobFold = 0;
    uint32_t handle = 0;
    bool holding = false;
    uint64_t req[2] = {0, 0};
    int refused = 0;
    outfit::List put;  // the items put into the outfit (all of the list without the body step)
    int left = 0;      // items left off by the body step
    bool metapedPath = false;  // dress through ometa::dressPed instead of the outfit pool
    bool metapedTried = false; // auto mode: already tried metaped after a partial pool dress
};
std::map<uint16_t, Copy> g_copies;
uint16_t g_active = 0;  // the copy being dressed (0: none)
bool g_activeSet = false;
uint16_t g_nextFrom = 0;
int g_dressed = 0, g_partial = 0, g_failed = 0;

bool on() {
    if (g_on >= 0) return g_on == 1;
    g_on = 0;
    if (!g_cfg.outfitSync) {
        logf("outfit: off: outfit_sync=0");
        return false;
    }
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_base) {
        logf("outfit: off: no game image");
        return false;
    }
    for (const GameFn* f : {&kRequest, &kLockEnter, &kLockLeave, &kLookup, &kObjectFromRef, &kPedParts[kClothesPart]})
        if (!headMatches(g_base, *f)) {
            logf("outfit: off: the %s at +0x%X is not what the dump has (%s)", f->what, f->rva, headText(g_base, f->rva).c_str());
            return false;
        }
    uint8_t head[7] = {};
    if (!readBytes(g_base + kLockRead, head, 7) || std::memcmp(head, kLockReadHead, 7) != 0) {
        logf("outfit: off: the read of the outfit lock at +0x%X is not what the dump has (%s)", kLockRead, headText(g_base, kLockRead).c_str());
        return false;
    }
    for (uint64_t n : {kCreate, kRelease, kCapture, kAddItem, kRequestId, kIsLoaded, kApply})
        if (!nativeExists(n)) {
            logf("outfit: off: native 0x%016llX is not in this game", (unsigned long long)n);
            return false;
        }
    g_on = 1;
    logf("outfit: on (node %u; 5 functions match the dump, 7 natives found; ours read once a second, copies dressed one at "
         "a time: up to %d passes, %d attempts, kept %llu s)",
         outfit::NODE_OUTFIT, outfit::Dress::kPasses, outfit::Dress::kAttempts, (unsigned long long)(outfit::Dress::kKeep / 1000));
    g_body = g_cfg.outfitBody;
    for (uint64_t n : {kBody, kSlot, kFits}) {
        if (!g_body || (n == kFits && g_body < 2) || nativeExists(n)) continue;
        logf("outfit: native 0x%016llX is not in this game: %s", (unsigned long long)n,
             n == kFits ? "no fit test (outfit_body=1)" : "body step off, every item put in");
        g_body = n == kFits ? 1 : 0;
    }
    g_allow = false;
    if (!g_cfg.outfitAllow) {
        logf("outfit: allowed bodies off (outfit_allow=0)");
    } else {
        uint8_t a[17] = {}, b[24] = {};
        if (!readBytes(g_base + kItemBody, a, sizeof a) || std::memcmp(a, kItemBodyHead, sizeof a) != 0)
            logf("outfit: allowed bodies off: the item body lookup at +0x%X is not what the dump has (%s)", kItemBody, headText(g_base, kItemBody).c_str());
        else if (!readBytes(g_base + kBodiesAdd, b, sizeof b) || std::memcmp(b, kBodiesAddHead, sizeof b) != 0)
            logf("outfit: allowed bodies off: the body list add at +0x%X is not what the dump has (%s)", kBodiesAdd, headText(g_base, kBodiesAdd).c_str());
        else {
            g_allow = true;
            uint32_t n = 0;
            readU32(g_base + kBodiesCount, n);
            logf("outfit: allowed bodies on (2 functions match the dump; %u bodies in the game's list now)", n);
        }
    }
    if (!g_body) logf("outfit: body step off%s", g_cfg.outfitBody ? "" : " (outfit_body=0)");
    else logf("outfit: body step on: the copy's body first, then only items with a slot%s", g_body == 2 ? " that fit it" : "");
    if (g_cfg.outfitMode == 1 || g_cfg.outfitMode == 2) (void)ometa::ready();
    logf("outfit: mode %s (outfit_mode=%d)", g_cfg.outfitMode == 1 ? "metaped" : g_cfg.outfitMode == 2 ? "auto" : "pool", g_cfg.outfitMode);
    return true;
}

// ---- guarded natives and calls ----------------------------------------------------------------------------
struct Cells { uint64_t a, b; };

bool nCreate(uint32_t& h) {
    __try { h = vh::invoke<uint32_t>(kCreate); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return (h & 0xFFFF) != 0xFFFF;
}
void nRelease(uint32_t h) {
    __try { vh::invoke<void>(kRelease, h); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
bool nCapture(Ped p, uint32_t h) {
    __try { return vh::invoke<bool>(kCapture, p, h); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool nAddItem(uint32_t h, uint64_t key) {
    __try { return vh::invoke<bool>(kAddItem, h, key); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool nRequestId(uint32_t h, uint64_t out[2]) {
    Cells c{};
    __try { c = vh::invoke<Cells>(kRequestId, h); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    out[0] = c.a;
    out[1] = c.b & 0xFFFFFFFFull;
    return true;
}
bool nIsLoaded(const uint64_t r[2]) {
    __try { return vh::invoke<bool>(kIsLoaded, r[0], r[1]); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool nBody(Ped p, uint32_t h) {
    __try { return vh::invoke<bool>(kBody, p, h); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
uint32_t nSlot(uint32_t item) {
    __try { return vh::invoke<uint32_t>(kSlot, item); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool nFits(Ped p, uint32_t item) {
    __try { return vh::invoke<bool>(kFits, p, item); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool nApply(Ped p, const uint64_t r[2]) {
    __try { return vh::invoke<bool>(kApply, p, r[0], r[1], false); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool request(uint32_t h) {
    alignas(16) uint64_t done[4] = {0, 0, 0, 0}, failed[4] = {0, 0, 0, 0};
    __try {
        using Fn = bool (*)(uint32_t, int32_t, const uint64_t*, const uint64_t*);
        return reinterpret_cast<Fn>(g_base + kRequest.rva)(h, kOwnerScript, done, failed);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool lockCall(uint32_t rva) {
    __try {
        reinterpret_cast<void (*)(uintptr_t)>(g_base + rva)(g_base + kLock);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
uint64_t lookup(uint32_t h) {
    __try { return reinterpret_cast<uint64_t (*)(uint32_t)>(g_base + kLookup.rva)(h); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// The items of outfit `h` (false: stale handle, or not readable). Read under the outfit pool's lock; every read is
// guarded on its own, so the lock is always left.
bool items(uint32_t h, outfit::List& out) {
    out.clear();
    if (!lockCall(kLockEnter.rva)) return false;
    uint64_t e = lookup(h), p = 0;
    uint32_t n = 0;
    bool ok = e && readU32(static_cast<uintptr_t>(e) + kItemCount, n) && readU64(static_cast<uintptr_t>(e) + kItems, p);
    if (ok && n && plausiblePtr(p)) {
        n = std::min(n, kMaxItems);
        for (uint32_t i = 0; i < n && ok; ++i) {
            outfit::Item it;
            ok = readU32(static_cast<uintptr_t>(p) + 8 * i, it.hash) && readU32(static_cast<uintptr_t>(p) + 8 * i + 4, it.variant);
            if (ok) out.push_back(it);
        }
    }
    lockCall(kLockLeave.rva);
    return ok;
}

// The ped has its clothing component (the capture reads it unchecked: ReVIved's A126).
bool hasClothes(Ped p) {
    uint32_t id = pedId(p);
    return id && (id & 0x3E0000) == 0x60000 && pedPart(g_base, kClothesPart, id) != 0;
}

// What `p` wears now: captured into an outfit of its own, read, released. false: not read.
bool wears(Ped p, outfit::List& out) {
    if (!hasClothes(p)) return false;
    uint32_t h = 0;
    if (!nCreate(h)) return false;
    bool ok = nCapture(p, h) && items(h, out);
    nRelease(h);
    return ok;
}

std::string text(const outfit::List& l, size_t max = 12) {
    std::string s;
    char b[32];
    for (size_t i = 0; i < l.size() && i < max; ++i) {
        std::snprintf(b, sizeof b, "%s%08X:%u", i ? " " : "", l[i].hash, l[i].variant);
        s += b;
    }
    if (l.size() > max) s += " ...";
    return s;
}

// ---- ours --------------------------------------------------------------------------------------------------
void sendMine() {
    auto parts = outfit::pack(g_mine);
    for (size_t i = 0; i < parts.size(); ++i)
        pushNode(static_cast<uint16_t>(g_myId), static_cast<uint8_t>(outfit::NODE_OUTFIT + i), parts[i]);
    g_sentFold = g_mineFold;
}

void readMine(Ped me, uint64_t now) {
    if (now - g_lastRead < 1000) return;
    g_lastRead = now;
    outfit::List l;
    if (!wears(me, l)) {
        if (++g_readFails == 1 || g_readFails % 60 == 0)
            logf("outfit: our own clothes could not be read (%d times so far)", g_readFails);
        return;
    }
    if (l.size() > static_cast<size_t>(outfit::kMax)) l.resize(outfit::kMax);
    uint32_t f = outfit::fold(l);
    if (!g_haveMine || f != g_mineFold) {
        if (g_rate.ok(now, "outfit:"))
            logf("outfit: we wear %zu items now: %s", l.size(), text(l).c_str());
        g_mine = l;
        g_mineFold = f;
        g_haveMine = true;
    }
    if (g_myId >= 0 && g_sentFold != g_mineFold) {
        sendMine();
        if (g_rate.ok(now, "outfit:")) logf("outfit: sent our %zu items (%zu nodes)", g_mine.size(), outfit::pack(g_mine).size());
    }
}

// ---- copies ------------------------------------------------------------------------------------------------
void onNode(uint16_t net, uint8_t node, const std::vector<uint8_t>& d) {
    if (g_on == 0) return;
    Copy& c = g_copies[net];
    outfit::List l;
    if (!c.parts.feed(node, d, l)) return;
    c.list = l;
    c.fold = outfit::fold(l);
    auto f = g_remotes.find(net);
    if (g_rate.ok(nowMs(), "outfit:"))
        logf("outfit: player %u (%s) wears %zu items: %s", net, f != g_remotes.end() ? f->second.name.c_str() : "?", l.size(),
             text(l).c_str());
}

void releaseJob(Copy& c) {
    if (c.holding) nRelease(c.handle);
    c.holding = false;
    c.handle = 0;
}

void cancel(uint16_t id, Copy& c, const char* why, uint64_t now) {
    if (!c.busy) return;
    releaseJob(c);
    c.busy = false;
    if (g_activeSet && g_active == id) g_activeSet = false;
    if (g_rate.ok(now, "outfit:")) logf("outfit: player %u: dressing stopped (%s)", id, why);
}

void forgetAll() {
    for (auto& [id, c] : g_copies) releaseJob(c);
    g_copies.clear();
    g_activeSet = false;
}

// A session ends (a new one starts): copies and what the server has of ours start over.
// outfit_mode changed while playing (the settings menu): MetaPed is looked up if the new mode uses it, and every
// copy not being dressed now is dressed again the new way.
void modeChanged() {
    if (g_cfg.outfitMode == 1 || g_cfg.outfitMode == 2) (void)ometa::ready();
    int n = 0;
    for (auto& [id, c] : g_copies)
        if (!c.busy) { c.dressedFold = 0; c.metapedTried = false; ++n; }
    logf("outfit: mode %s (outfit_mode=%d, from the settings menu): %d copies dressed again",
         g_cfg.outfitMode == 1 ? "metaped" : g_cfg.outfitMode == 2 ? "auto" : "pool", g_cfg.outfitMode, n);
}

void reset() {
    forgetAll();
    g_allowSeen.clear();  // the game keeps its list; its add skips what it has
    g_sentFold = 0;
}

// The list a copy should wear (the mirror wears ours), or null.
const outfit::List* wanted(uint16_t id, Copy& c, uint32_t& fold) {
    if (id == kMirrorId) {
        if (!g_haveMine) return nullptr;
        fold = g_mineFold;
        return &g_mine;
    }
    if (!c.fold) return nullptr;
    fold = c.fold;
    return &c.list;
}

uint64_t itemBody(uint32_t hash, uint32_t variant) {
    __try {
        return reinterpret_cast<uint64_t (*)(uint32_t, uint32_t, uint32_t)>(g_base + kItemBody)(hash, variant, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
bool addBody(uint64_t key) {
    __try {
        reinterpret_cast<void (*)(uint64_t)>(g_base + kBodiesAdd)(key);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// outfit_allow: the body key of each item of `l` not looked up before goes on the game's list, under the outfit
// pool's lock. Logged per player when it looked at new items.
void allow(uint16_t id, const Remote& rm, const outfit::List& l, uint64_t now) {
    if (!g_allow) return;
    std::vector<outfit::Item> fresh;
    for (const outfit::Item& it : l)
        if (g_allowSeen.insert(it.key()).second) fresh.push_back(it);
    if (fresh.empty()) return;
    int carry = 0, added = 0, failed = 0;
    uint32_t n = 0;
    if (!lockCall(kLockEnter.rva)) return;
    for (const outfit::Item& it : fresh) {
        uint64_t e = itemBody(it.hash, it.variant), key = 0;
        if (e < 0x10000 || e > 0x7FFFFFFFFFFFull || !readU64(static_cast<uintptr_t>(e) + 8, key) || !key) continue;
        ++carry;
        uint32_t before = 0, after = 0;
        readU32(g_base + kBodiesCount, before);
        if (!addBody(key)) {
            ++failed;
            continue;
        }
        readU32(g_base + kBodiesCount, after);
        if (after != before) ++added;
    }
    readU32(g_base + kBodiesCount, n);
    lockCall(kLockLeave.rva);
    g_bodiesAdded += added;
    if (added || failed || g_rate.ok(now, "outfit:"))
        logf("outfit: player %u (%s): %zu new items, %d carry a body: %d bodies added to the game's list%s (%u in it, %d added "
             "so far)", id, rm.name.c_str(), fresh.size(), carry, added, failed ? (", " + std::to_string(failed) + " adds failed").c_str() : "",
             n, g_bodiesAdded);
}

// The items of `l` to put into the copy's outfit. Without the body step, all; with it, those that have a slot and, at
// outfit_body=2, fit the body (a fresh copy has none of its items loaded, so the game says none fits: then the fit test
// is skipped, as gecko found applying an empty look strips the ped).
void choose(Ped p, const outfit::List& l, outfit::List& put, int& left) {
    put.clear();
    left = 0;
    if (!g_body) {
        put = l;
        return;
    }
    for (const outfit::Item& it : l) {
        if (nSlot(it.hash)) put.push_back(it);
        else ++left;
    }
    if (g_body < 2) return;
    outfit::List fit;
    for (const outfit::Item& it : put)
        if (nFits(p, it.hash)) fit.push_back(it);
    if (fit.empty()) return;
    left += static_cast<int>(put.size() - fit.size());
    put.swap(fit);
}

// One step of the copy being dressed.
void work(uint16_t id, Remote& rm, Copy& c, uint64_t now) {
    if (!pedOrdersOk(rm.ped) || !hasClothes(rm.ped)) {
        cancel(id, c, "its ped cannot take orders or has no clothes part now", now);
        c.pedSince = now;  // settles again first
        return;
    }
    uint32_t fold = 0;
    const outfit::List* l = wanted(id, c, fold);
    if (!l) return;
    switch (c.job.next(now)) {
    case outfit::NOTHING:
        break;
    case outfit::BUILD: {
        c.refused = 0;
        c.left = 0;
        c.put.clear();
        const char* why = "the outfit could not be made or requested";
        if (c.metapedPath && ometa::g_on == 1) {
            choose(rm.ped, *l, c.put, c.left);
            if (c.put.empty() && !l->empty()) {
                c.job.built(false, now, "none of its items has a slot");
                break;
            }
            allow(id, rm, c.put, now);
            const char* mwhy = nullptr;
            const bool ok = ometa::dressPed(rm.ped, c.put, &mwhy);
            c.job.built(ok, now, mwhy ? mwhy : why);
            if (ok) {
                c.job.phase = outfit::Dress::APPLIED;
                c.job.at = now;
                c.job.pass = 1;
                c.job.checked = false;
            }
            if (g_rate.ok(now, "outfit:"))
                logf("outfit: player %u (%s): metaped dress from %zu items, pass %d%s", id, rm.name.c_str(), l->size(), c.job.pass + 1,
                     ok ? "" : (mwhy ? std::string(": ") + mwhy : "").c_str());
            break;
        }
        uint32_t h = 0;
        bool ok = nCreate(h);
        if (ok) {
            c.handle = h;
            c.holding = true;
            if (g_body && !nBody(rm.ped, h)) {
                ok = false;  // a copy made a moment ago may not have its body yet (gecko)
                why = "the game could not read the copy's body";
            }
            if (ok) {
                choose(rm.ped, *l, c.put, c.left);
                if (c.put.empty() && !l->empty()) {
                    ok = false;  // applied empty, it would strip the copy (gecko)
                    why = "none of its items has a slot";
                }
            }
            if (ok) {
                allow(id, rm, c.put, now);
                for (const outfit::Item& it : c.put)
                    if (!nAddItem(h, it.key())) ++c.refused;
                ok = request(h);
            }
            if (!ok) releaseJob(c);
        }
        c.job.built(ok, now, why);
        if (g_rate.ok(now, "outfit:")) {
            std::string more;
            if (!ok) more = std::string(": ") + why;
            else {
                if (c.refused) more += ", " + std::to_string(c.refused) + " refused by the game";
                if (c.left) more += ", " + std::to_string(c.left) + " left off by the body step";
            }
            logf("outfit: player %u (%s): dressing from %zu items, pass %d attempt %d%s", id, rm.name.c_str(), l->size(), c.job.pass + 1,
                 c.job.attempts + 1, more.c_str());
        }
        break;
    }
    case outfit::POLL: {
        bool loaded = nRequestId(c.handle, c.req) && nIsLoaded(c.req);
        c.job.polled(loaded);
        break;
    }
    case outfit::APPLY: {
        bool ok = nApply(rm.ped, c.req);
        c.job.applied(ok, now);
        if (!ok && g_rate.ok(now, "outfit:")) logf("outfit: player %u (%s): the game refused to apply the outfit", id, rm.name.c_str());
        break;
    }
    case outfit::VERIFY: {
        outfit::List worn;
        int miss = wears(rm.ped, worn) ? outfit::missingStrict(*l, worn) : -1;
        if (miss < 0 && wears(rm.ped, worn)) miss = outfit::missing(c.put, worn);
        c.job.verified(miss);
        rm.sync.outfitWant = static_cast<uint32_t>(l->size());
        rm.sync.outfitHave = miss >= 0 ? static_cast<uint32_t>(l->size() - miss) : 0;
        rm.sync.outfitMiss = miss >= 0 ? static_cast<uint32_t>(miss) : 0;
        if (g_rate.ok(now, "outfit:")) {
            if (miss < 0) logf("outfit: player %u (%s): pass %d applied; what it wears could not be read back", id, rm.name.c_str(), c.job.pass);
            else logf("outfit: player %u (%s): pass %d: it wears %zu of %zu items (%d missing, %zu worn in all)%s", id, rm.name.c_str(),
                      c.job.pass, c.put.size() - miss, c.put.size(), miss, worn.size(), c.job.again ? ": again" : "");
        }
        break;
    }
    case outfit::RELEASE:
        releaseJob(c);
        c.job.released(now);
        break;
    case outfit::DONE: {
        const outfit::Dress& j = c.job;
        const bool autoRetry = j.last > 0 && g_cfg.outfitMode == 2 && !c.metapedTried && ometa::g_on == 1 && !c.metapedPath;
        c.busy = false;
        c.dressedFold = autoRetry ? c.dressedFold : c.jobFold;
        g_activeSet = false;
        if (j.pass == 0) {
            ++g_failed;
            logf("outfit: player %u (%s): not dressed after %d attempts (%s)", id, rm.name.c_str(), j.attempts, j.why);
        } else if (j.last < 0) {
            ++g_dressed;
            logf("outfit: player %u (%s): dressed in %zu items (not read back)", id, rm.name.c_str(), c.put.size());
        } else {
            ++(j.last == 0 ? g_dressed : g_partial);
            logf("outfit: player %u (%s): dressed, %zu of %zu items after %d pass%s (%d refused by the game, %d of %zu left off)", id,
                 rm.name.c_str(), c.put.size() - j.last, c.put.size(), j.pass, j.pass == 1 ? "" : "es", c.refused, c.left, l->size());
        }
        if (autoRetry) {
            c.metapedTried = true;
            c.metapedPath = true;
            c.busy = true;
            c.job = outfit::Dress(now);
            c.jobFold = c.fold;
            g_active = id;
            g_activeSet = true;
            logf("outfit: player %u (%s): auto mode retry with metaped (%d missing)", id, rm.name.c_str(), j.last);
            work(id, rm, c, now);
        }
        break;
    }
    }
}

void step(Ped me, uint64_t now) {
    if (!on()) return;
    if (me.valid()) readMine(me, now);
    // Copies that are gone, or whose ped is another now.
    for (auto it = g_copies.begin(); it != g_copies.end();) {
        auto r = g_remotes.find(it->first);
        if (r == g_remotes.end()) {
            cancel(it->first, it->second, "its player left", now);
            it = g_copies.erase(it);
            continue;
        }
        Copy& c = it->second;
        Remote& rm = r->second;
        if (!rm.spawned || c.ped != rm.ped) {
            cancel(it->first, c, "its ped is another now", now);
            c.ped = rm.spawned ? rm.ped : Ped{};
            c.pedSince = now;
            c.dressedFold = 0;
            c.modelSaid = 0;
        }
        ++it;
    }
    if (g_remotes.count(kMirrorId) && !g_copies.count(kMirrorId)) g_copies[kMirrorId];
    // The copy being dressed.
    if (g_activeSet) {
        auto c = g_copies.find(g_active);
        auto r = g_remotes.find(g_active);
        if (c == g_copies.end() || r == g_remotes.end() || !c->second.busy) g_activeSet = false;
        else {
            uint32_t fold = 0;
            const outfit::List* l = wanted(g_active, c->second, fold);
            if (!l || fold != c->second.jobFold) cancel(g_active, c->second, "its player's list changed", now);
            else work(g_active, r->second, c->second, now);
        }
        if (g_activeSet) return;
    }
    // The next copy that needs dressing, after the last one started (so no copy waits on another forever).
    if (!me.valid()) return;
    auto start = g_copies.upper_bound(g_nextFrom);
    for (size_t n = 0, total = g_copies.size(); n < total; ++n) {
        if (start == g_copies.end()) start = g_copies.begin();
        uint16_t id = start->first;
        Copy& c = start->second;
        ++start;
        auto r = g_remotes.find(id);
        if (r == g_remotes.end() || r->second.kind != ENTITY_PLAYER || !r->second.spawned || !c.ped.valid()) continue;
        Remote& rm = r->second;
        uint32_t fold = 0;
        const outfit::List* l = wanted(id, c, fold);
        if (!l || fold == c.dressedFold || now - c.pedSince < 1000) continue;  // nothing new, or the copy just appeared
        if (!rm.model || rm.spawnedModel != rm.model) {
            if (c.modelSaid != rm.spawnedModel + 1) {
                c.modelSaid = rm.spawnedModel + 1;
                logf("outfit: player %u (%s): its copy is model 0x%016llX, its player 0x%016llX: not dressed", id, rm.name.c_str(),
                     (unsigned long long)rm.spawnedModel, (unsigned long long)rm.model);
            }
            continue;
        }
        if (!pedOrdersOk(rm.ped) || !hasClothes(rm.ped)) continue;
        c.busy = true;
        c.job = outfit::Dress(now);
        c.jobFold = fold;
        c.metapedPath = g_cfg.outfitMode == 1 && ometa::g_on == 1;
        c.metapedTried = c.metapedPath;
        g_active = id;
        g_activeSet = true;
        g_nextFrom = id;
        work(id, rm, c, now);
        return;
    }
}

}  // namespace osync
