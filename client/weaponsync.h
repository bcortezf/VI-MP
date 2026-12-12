// The weapon in a copy's hand: the weapon its player holds (NODE_WEAPON) is given into the copy's inventory with
// the game's own function, drawn once it is there, and put away when the player holds none (arm.h decides).
// Our own weapon goes out as its item hash: what GET_CURRENT_PED_WEAPON says, mapped back to the item when it is
// not one (the weapon's info hash, as the HUD reads it).
// vimp.ini: weapon_give=1 (default); 0: the copy is only told SET_CURRENT_PED_WEAPON, as before. Included by
// vimp.cpp inside its namespace, after vehsync.h; log lines start "weapon:".
// weapon_give_internal=1 (default): a second way of giving, as a backup (`giveInternal`): when the inventory refuses
// the weapon with rounds, with -1 and with 0, or it never shows up in 5 s, the two inner steps of the game's own
// give-weapon script function are called (parse the request, give it) under the inventory's lock.
//
// Ported from ReVIved-MP (https://github.com/ReVIvedMP/ReVIved-MP, commit 60ea182), client/src/game/dedicated.rs
// (`arm`, `put_away`, `held_item`, `item_of_info`, notes A78 and A98), GPL-3.0-or-later, Copyright (c) the
// ReVIvedMP contributors; and from viper (https://github.com/viper-community/viper, commit e13baa4),
// crates/viper-rt/src/engine.rs (weapon_exists, inventory, find_item, for_each_item, add_weapon_item,
// weapons_enabled, enable_weapons, draw_item) with the addresses and offsets of crates/viper-layout/src/game.rs,
// GPL-3.0-or-later, Copyright (c) the viper contributors.
// Changed: written in C++ for VI:MP's client; every function is checked against the dump (its first 16 bytes) before
// it is called and every call and read is guarded; the copy is reached by its script reference (resolveEntity, the
// id at +0x9C); the info-to-item map looks only at the ped's own inventory.
//
// `giveInternal` is ported from elaaabozak's VI-MP (https://github.com/elaaabozak/VI-MP, commit 6a80b04,
// plugin/vimp_admin.inc, `GiveWeaponGuarded` and `GiveWeapon`), GPL-3.0-or-later, Copyright (c) elaaabozak and the
// VI-MP contributors, which takes it from nanoeray's ScriptHookVI trainer (https://github.com/nanoeray/ScriptHookVI),
// MIT, Copyright (c) 2026 nanoeray and ScriptHookVI contributors (third_party/licenses/ScriptHookVI-LICENSE.txt): the
// four addresses, the request blocks and their offsets. Changed: the four functions' first 16 bytes are checked
// against our dump (where theirs checked 19 and 12 bytes of two of them), the blocks are zeroed on every call, the
// weapon is the item hash our WEAPON node carries (joaat of its WEAPONSPEC_* name, the same value), and it is given to
// a copy, not to our own ped.
#pragma once

namespace wsync {

// ---- the game's functions (addresses in game_scarlett_master.exe, checked 2026-12-11) ------------------------
const GameFn kItemDefFind = {
    0xB1ED80, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xD6, 0x48, 0x89, 0xCF, 0xE8, 0x80, 0xFB, 0xE1, 0xFF}, "item definition lookup"};
// `mov rax, [rip+X]` in an item function: X is the item definition registry (+0xABB75A0).
constexpr uint32_t kRegistryRead = 0x3339ED9, kRegistry = 0xABB75A0;
constexpr uint8_t kRegistryReadHead[7] = {0x48, 0x8B, 0x05, 0xC0, 0xD6, 0x87, 0x07};
constexpr uint32_t kRecType = 0x10, kTypeWeapon = 0xE68A4A98u;
const GameFn kInventoryGet = {
    0x50AB0D0, {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x09, 0x48, 0x8B}, "inventory lookup"};
const GameFn kAddWeapon = {
    0x2EE4C60, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0xD8}, "inventory add weapon"};
const GameFn kFindItem = {
    0x1AEEB20, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0xD0, 0x00, 0x00, 0x00, 0x48, 0x89, 0xD6}, "inventory find item"};
const GameFn kWeaponMgr = {
    0x4F3A1D0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1}, "weapon manager lookup"};
const GameFn kSetWeaponsEnabled = {
    0x4AA44C0, {0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x01, 0x48, 0x8B, 0x49, 0x08, 0x48, 0x89, 0x44, 0x24}, "weapons-enabled setter"};
const GameFn kEquipComp = {
    0x50E1520, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1}, "equip lookup"};
const GameFn kEquipRequest = {
    0x532B80, {0x48, 0x83, 0xEC, 0x68, 0xC4, 0xC1, 0x7C, 0x10, 0x01, 0x48, 0x8D, 0x44, 0x24, 0x30, 0xC5, 0xFC}, "equip request"};
const GameFn kEquipWeapon = {
    0x4AA3160, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x48, 0x48, 0x85, 0xC9}, "equip inventory weapon"};
const GameFn kWeaponInfoFind = {
    0x81790, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x85, 0xC9, 0x0F}, "weapon info lookup"};

// Inventory layout (viper-layout game::inventory).
constexpr uint32_t kQuery = 0x190, kContainer = 0x10, kGroupCount = 0x60, kGroups = 0x68, kGroupSize = 400;
constexpr uint32_t kItemKey = 0x20, kItemDef = 0x38, kDefHash = 0x08;
constexpr uint32_t kGiveSize = 0x88, kGiveHash = 0x64, kGiveReason = 0x70, kGiveAmmo = 0x74, kGiveSlot = 0x78;
constexpr uint32_t kSlotNone = 0xA1212100u, kReasonPickup = 0xBC93F7C8u, kCallbackSize = 0x70, kEquipReqSize = 0x30;
constexpr uint32_t kEquipTarget = 0x10;
// Weapon manager: weapons allowed (bit 0x20 at +0x1454) and the equip mode byte (+0x49).
constexpr uint32_t kMgrEnabled = 0x1454, kMgrEquipMode = 0x49;
constexpr uint8_t kMgrEnabledBit = 0x20;
// The second way of giving (elaaabozak's VI-MP / nanoeray's trainer; the dump has these bytes, checked 2026-12-12):
// the inventory's lock (enter, leave, the lock at kGiveLock) and the two steps of the give-weapon script function.
const GameFn kGiveLockEnter = {
    0x4B40, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x69, 0x1C, 0x48}, "give lock enter"};
const GameFn kGiveLockLeave = {
    0x4D9DAB0, {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF}, "give lock leave"};
const GameFn kGiveParse = {
    0x192DA80, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x28}, "give-weapon parse"};
const GameFn kGiveCall = {
    0x192D2A0, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xA8, 0x01, 0x00, 0x00, 0x48, 0x89, 0xCB, 0x48}, "give-weapon give"};
constexpr uint32_t kGiveLock = 0xAAD44E0;  // in .data
// The request blocks: the weapon at +0x10 of the options, the mode (1) at +0x18 and the rounds at +0x1C; the parsed
// request's tag at +0x78 (the slot "none", as kSlotNone); its first byte and 0x5B bytes from +0x28 make the give.
constexpr uint32_t kOptWeapon = 0x10, kOptMode = 0x18, kOptAmmo = 0x1C, kOutTag = 0x78, kReqCopy = 0x28, kReqCopyLen = 0x5B;
constexpr uint64_t kOutTagValue = 0xA1212100ull;

// _HIDE_PED_WEAPONS(ped, 2, true): what puts a drawn weapon away (ReVIved's c93-86 note).
constexpr uint64_t kHidePedWeapons = 0x21C39C1303337791ull;

int g_on = -1;  // -1 not checked, 0 off, 1 on
uintptr_t g_base = 0;
bool g_hide = false;
int g_internal = -1;  // the second way of giving: -1 not checked, 0 off (weapon_give_internal=0 or not this build), 1 on
int g_internalGiven = 0, g_internalFailed = 0;
int g_given = 0, g_drawn = 0, g_away = 0, g_unknown = 0, g_gaveUp = 0, g_redrawn = 0, g_retried = 0, g_lostHand = 0, g_lostItem = 0;

// At most 30 event lines a minute; the rest are counted and said once the minute is over.
struct RateLog {
    uint64_t start = 0;
    int n = 0, dropped = 0;
    bool ok(uint64_t now, const char* prefix) {
        if (now - start >= 60000) {
            if (dropped) logf("%s %d more lines not written in the last minute", prefix, dropped);
            start = now;
            n = 0;
            dropped = 0;
        }
        if (n >= 30) {
            ++dropped;
            return false;
        }
        ++n;
        return true;
    }
} g_rate;

bool on() {
    if (g_on >= 0) return g_on == 1;
    g_on = 0;
    if (!g_cfg.weaponGive) {
        logf("weapon: off: weapon_give=0 (a copy is only told SET_CURRENT_PED_WEAPON)");
        return false;
    }
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_base) {
        logf("weapon: off: no game image");
        return false;
    }
    for (const GameFn* f : {&kItemDefFind, &kInventoryGet, &kAddWeapon, &kFindItem, &kWeaponMgr, &kSetWeaponsEnabled,
                            &kEquipComp, &kEquipRequest, &kEquipWeapon, &kWeaponInfoFind, &kObjectFromRef})
        if (!headMatches(g_base, *f)) {
            logf("weapon: off: the %s at +0x%X is not what the dump has (%s)", f->what, f->rva, headText(g_base, f->rva).c_str());
            return false;
        }
    uint8_t head[7] = {};
    if (!readBytes(g_base + kRegistryRead, head, 7) || std::memcmp(head, kRegistryReadHead, 7) != 0) {
        logf("weapon: off: the read of the item registry at +0x%X is not what the dump has (%s)", kRegistryRead,
             headText(g_base, kRegistryRead).c_str());
        return false;
    }
    g_hide = nativeExists(kHidePedWeapons) != FALSE;
    g_on = 1;
    logf("weapon: on (11 functions match the dump; a copy is given its player's weapon (%u rounds), draws it and puts "
         "it away; _HIDE_PED_WEAPONS %s)", arm::kAmmo, g_hide ? "found" : "not in this game: put away by SET_CURRENT_PED_WEAPON only");
    return true;
}

// The second way of giving: on with weapon_give_internal=1 and the four functions as the dump has them.
bool internalOn() {
    if (g_internal >= 0) return g_internal == 1;
    g_internal = 0;
    if (!g_cfg.weaponGiveInternal) {
        logf("weapon: the second way of giving is off (weapon_give_internal=0)");
        return false;
    }
    if (!g_base) return false;
    for (const GameFn* f : {&kGiveLockEnter, &kGiveLockLeave, &kGiveParse, &kGiveCall})
        if (!headMatches(g_base, *f)) {
            logf("weapon: the second way of giving is off: the %s at +0x%X is not what the dump has (%s)", f->what, f->rva,
                 headText(g_base, f->rva).c_str());
            return false;
        }
    g_internal = 1;
    logf("weapon: the second way of giving is on (weapon_give_internal=1; its 4 functions match the dump): used when the "
         "inventory refuses a weapon or it does not show up");
    return true;
}

// Gives `item` with `ammo` to `p` by the game's give-weapon steps (elaaabozak's VI-MP, from nanoeray's trainer). Returns
// the game's request id (> 0), or: -11 the request was refused, -12 the parsed request says no, -13 the give returned
// none, -20 a fault, -100 off or not this build.
int giveInternal(const Ped& p, uint32_t item, int32_t ammo) {
    if (!internalOn()) return -100;
    struct alignas(32) Block { uint8_t raw[0x140]; };
    static Block opts, out, req, res, who;
    std::memset(&opts, 0, sizeof opts);
    std::memset(&out, 0, sizeof out);
    std::memset(&req, 0, sizeof req);
    std::memset(&res, 0, sizeof res);
    std::memset(&who, 0, sizeof who);
    static_assert(sizeof(Ped) == 16, "a script reference is 16 bytes");
    std::memcpy(who.raw, &p, 16);
    std::memcpy(opts.raw + kOptWeapon, &item, 4);
    int32_t mode = 1;
    std::memcpy(opts.raw + kOptMode, &mode, 4);
    std::memcpy(opts.raw + kOptAmmo, &ammo, 4);
    std::memcpy(out.raw + kOutTag, &kOutTagValue, 8);
    auto lockEnter = reinterpret_cast<void (*)(void*)>(g_base + kGiveLockEnter.rva);
    auto lockLeave = reinterpret_cast<void (*)(void*)>(g_base + kGiveLockLeave.rva);
    auto parse = reinterpret_cast<bool (*)(void*, void*, void*)>(g_base + kGiveParse.rva);
    auto give = reinterpret_cast<void (*)(void*, void*, int*, void*)>(g_base + kGiveCall.rva);
    void* lock = reinterpret_cast<void*>(g_base + kGiveLock);
    int result = -1, other = -1;
    __try {
        lockEnter(lock);
        if (!parse(who.raw, opts.raw, out.raw)) {
            result = -11;
        } else if (out.raw[0] == 1) {
            result = -12;
        } else {
            req.raw[0] = out.raw[0];
            std::memcpy(req.raw + kReqCopy, out.raw + kReqCopy, kReqCopyLen);
            int32_t none = -1;
            std::memcpy(res.raw, &none, 4);
            give(res.raw, who.raw, &other, req.raw);
            std::memcpy(&result, res.raw, 4);
            if (result <= 0) result = -13;
        }
        lockLeave(lock);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        result = -20;
    }
    return result;
}

// giveInternal with the rounds, then -1 and 0 while the request is refused (an item with no ammo). >0: given.
int giveInternalAny(const Ped& p, uint32_t item, int* asked) {
    int r = -100;
    for (int i = 0; i < 3; ++i) {
        r = giveInternal(p, item, static_cast<int32_t>(arm::kGiveAmmo[i]));
        if (asked) *asked = i;
        if (r != -11) break;
    }
    if (r > 0) ++g_internalGiven;
    else if (r != -100) ++g_internalFailed;
    return r;
}

const char* internalWhy(int r) {
    switch (r) {
    case -11: return "the request was refused";
    case -12: return "the parsed request said no";
    case -13: return "the give returned no request";
    case -20: return "it faulted";
    case -100: return "off";
    default: return "?";
    }
}

// ---- guarded calls ----------------------------------------------------------------------------------------
uint64_t call1(uint32_t rva, uint64_t a) {
    __try {
        return reinterpret_cast<uint64_t (*)(uint64_t)>(g_base + rva)(a);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Whether this game defines `hash` as a weapon item (whether or not its data is loaded).
bool weaponExists(uint32_t hash) {
    if (g_on != 1 || !hash) return false;
    uint64_t registry = 0, rec = 0;
    if (!readU64(g_base + kRegistry, registry) || !plausiblePtr(registry)) return false;
    __try {
        rec = reinterpret_cast<uint64_t (*)(uint64_t, uint32_t)>(g_base + kItemDefFind.rva)(registry, hash);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    uint32_t type = 0;
    return rec && readU32(static_cast<uintptr_t>(rec) + kRecType, type) && type == kTypeWeapon;
}

// The ped's inventory (0: none), its weapon manager.
uint64_t inventoryOf(uint32_t id) { return id ? call1(kInventoryGet.rva, id) : 0; }
uint64_t managerOf(uint32_t id) { return id ? call1(kWeaponMgr.rva, id) : 0; }

// Calls f(item, definition hash) for each item of the inventory's map until it returns false. false: no readable map.
template <typename F> bool eachItem(uint64_t inv, F f) {
    uint64_t c = 0, groups = 0;
    uint32_t n = 0;
    if (!readU64(static_cast<uintptr_t>(inv) + kContainer, c) || !plausiblePtr(c)) return false;
    if (!readU32(static_cast<uintptr_t>(c) + kGroupCount, n) || !readU64(static_cast<uintptr_t>(c) + kGroups, groups)) return false;
    if (n < 1 || n > 4096 || !plausiblePtr(groups)) return false;
    for (uint32_t gi = 0; gi < n; ++gi) {
        uintptr_t grp = static_cast<uintptr_t>(groups) + gi * kGroupSize;
        uint8_t ctrl[16];
        if (!readBytes(grp, ctrl, 16)) return true;
        for (int j = 0; j < 16; ++j) {
            if (ctrl[j] >= 0x80) continue;
            uint64_t item = 0, def = 0;
            uint32_t h = 0;
            if (!readU64(grp + 16 + j * 24 + 16, item) || !plausiblePtr(item)) continue;
            if (!readU64(static_cast<uintptr_t>(item) + kItemDef, def) || !plausiblePtr(def)) continue;
            if (!readU32(static_cast<uintptr_t>(def) + kDefHash, h)) continue;
            if (!f(item, h)) return true;
        }
    }
    return true;
}

uint64_t askFindItem(uint64_t inv, uint32_t hash) {
    int32_t slot = -1, mode = -1;
    __try {
        using Fn = uint64_t (*)(uint64_t, const uint32_t*, int32_t*, int32_t*);
        return reinterpret_cast<Fn>(g_base + kFindItem.rva)(inv + kQuery, &hash, &slot, &mode);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// The inventory item for a weapon (0: none).
uint64_t findItem(uint64_t inv, uint32_t hash) {
    uint64_t found = 0;
    if (eachItem(inv, [&](uint64_t item, uint32_t h) {
            if (h != hash) return true;
            found = item;
            return false;
        }))
        return found;
    return askFindItem(inv, hash);  // no readable map: ask the game
}

// Queues a weapon item with `ammo` into the inventory, as pickups do. false: refused (or faulted).
bool addWeaponItem(uint64_t inv, uint32_t hash, uint32_t ammo) {
    alignas(16) uint8_t req[kGiveSize] = {};
    alignas(16) uint8_t cb[kCallbackSize] = {};
    std::memcpy(req + kGiveHash, &hash, 4);
    std::memcpy(req + kGiveReason, &kReasonPickup, 4);
    int32_t rounds = static_cast<int32_t>(ammo);
    std::memcpy(req + kGiveAmmo, &rounds, 4);
    std::memcpy(req + kGiveSlot, &kSlotNone, 4);
    uint32_t txn = 0;
    __try {
        using Fn = void (*)(uint64_t, uint32_t*, const uint8_t*, const uint8_t*);
        reinterpret_cast<Fn>(g_base + kAddWeapon.rva)(inv + kQuery, &txn, req, cb);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return txn != 0;
}

// -1: no weapon manager, 0 weapons not allowed, 1 allowed.
int weaponsEnabled(uint32_t id) {
    uint64_t wm = managerOf(id);
    uint8_t b = 0;
    if (!wm || !readByte(static_cast<uintptr_t>(wm) + kMgrEnabled, b)) return -1;
    return (b & kMgrEnabledBit) ? 1 : 0;
}

bool enableWeapons(const Ped& p) {
    __try {
        reinterpret_cast<void (*)(const Ped*, uint64_t)>(g_base + kSetWeaponsEnabled.rva)(&p, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint8_t askEquip(uint64_t target, uint64_t key, uint8_t* req) {
    __try {
        using Fn = uint8_t (*)(uint64_t, uint64_t, uint32_t, uint8_t*);
        return reinterpret_cast<Fn>(g_base + kEquipRequest.rva)(target, key, 0, req);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool askEquipWeapon(uint64_t ped, const uint32_t* key4) {
    __try {
        using Fn = void (*)(uint64_t, const uint32_t*, int32_t, int32_t, uint8_t, uint8_t, int32_t);
        reinterpret_cast<Fn>(g_base + kEquipWeapon.rva)(ped, key4, 0, 0, 0, 1, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Puts an inventory item in the ped's right hand: the equip component's request first, then the script equip
// function. 1: the request took it, 2: the equip function was called, 0: neither.
int drawItem(uint64_t pedObject, uint32_t id, uint64_t item) {
    uint64_t equip = call1(kEquipComp.rva, id), wm = managerOf(id);
    if (equip && wm) {
        alignas(16) uint8_t req[kEquipReqSize] = {};
        uint8_t mode = 0;
        readByte(static_cast<uintptr_t>(wm) + kMgrEquipMode, mode);
        uint32_t first = (mode & 0x10) ? 1u : 2u, second = 3;
        std::memcpy(req, &first, 4);
        std::memcpy(req + 4, &second, 4);
        req[0x0D] = 1;
        req[0x0E] = 1;
        if (askEquip(equip + kEquipTarget, item + kItemKey, req)) return 1;
    }
    uint64_t k0 = 0, k1 = 0;
    if (!pedObject || !readU64(static_cast<uintptr_t>(item) + kItemKey, k0) || !readU64(static_cast<uintptr_t>(item) + kItemKey + 8, k1))
        return 0;
    uint32_t key4[4] = {static_cast<uint32_t>(k0 >> 32), static_cast<uint32_t>(k0), static_cast<uint32_t>(k1 >> 32), static_cast<uint32_t>(k1)};
    return askEquipWeapon(pedObject, key4) ? 2 : 0;
}

uint64_t weaponInfo(uint32_t hash) { return call1(kWeaponInfoFind.rva, hash); }

// An info hash (what GET_CURRENT_PED_WEAPON or the HUD may give) back to the weapon item the ped carries (0: none).
uint32_t itemOfInfo(uint64_t inv, uint32_t info) {
    uint32_t found = 0;
    eachItem(inv, [&](uint64_t, uint32_t h) {
        if (!weaponExists(h)) return true;
        uint64_t wi = weaponInfo(h), data = 0;
        uint32_t v = 0;
        if (plausiblePtr(wi) && readU32(static_cast<uintptr_t>(wi) + 0x20, v) && v == info) found = h;
        else if (plausiblePtr(wi) && readU64(static_cast<uintptr_t>(wi) + 0x10, data) && plausiblePtr(data) &&
                 readU32(static_cast<uintptr_t>(data) + 0x20, v) && v == info)
            found = h;
        return found == 0;
    });
    return found;
}

// What `p` holds, as an item hash (0: nothing). `mapped` says whether it was mapped from an info hash.
uint32_t heldItem(Ped p, bool* mapped = nullptr) {
    uint32_t held = arm::normalize(currentWeapon(p));
    if (mapped) *mapped = false;
    if (!held || g_on != 1 || weaponExists(held)) return held;
    uint32_t item = itemOfInfo(inventoryOf(pedId(p)), held);
    if (!item) return held;
    if (mapped) *mapped = true;
    return item;
}

// Our own weapon for the WEAPON node: its item hash, 0 for none. `raw` is GET_CURRENT_PED_WEAPON's.
uint64_t sendable(Ped me, uint64_t raw) {
    if (!on()) return raw;
    uint32_t held = arm::normalize(raw);
    if (!held) return 0;
    if (weaponExists(held)) return held;
    // What each such value mapped to (0: nothing yet, looked for again every 2 s), and when; said once.
    static std::map<uint32_t, std::pair<uint32_t, uint64_t>> seen;
    uint64_t now = nowMs();
    auto f = seen.find(held);
    if (f != seen.end() && (f->second.first || now - f->second.second < 2000)) return f->second.first ? f->second.first : held;
    uint32_t item = itemOfInfo(inventoryOf(pedId(me)), held);
    if (f == seen.end() || (item && !f->second.first)) {
        if (item) logf("weapon: we hold 0x%08X, not an item hash: sent as the item it belongs to, 0x%08X", held, item);
        else logf("weapon: we hold 0x%08X, not an item hash, and no weapon we carry has it as its info: sent as it is", held);
    }
    seen[held] = {item, now};
    return item ? item : held;
}

void putAway(Ped p) {
    guardedSetWeapon(p, arm::kUnarmed);
    if (!g_hide) return;
    __try {
        vh::invoke<void>(kHidePedWeapons, p, 2, TRUE);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// A copy, each frame its ped can take orders (drive(), after the ped guard). false: weapon_give is off.
bool apply(uint16_t id, Remote& rm, uint64_t now) {
    if (!on()) return false;
    if (rm.armPed != rm.ped) {  // a new ped: it holds nothing yet
        rm.armPed = rm.ped;
        rm.arm = arm::State{};
    }
    if (rm.vehNet) return true;  // in a vehicle: armed once out of it
    uint32_t want = arm::normalize(rm.weapon);
    if (rm.arm.checkDue(now)) {
        bool mapped = false;
        uint32_t held = heldItem(rm.ped, &mapped);
        uint32_t shown = rm.arm.shown;
        if (rm.arm.check(held, now)) {
            uint64_t inv = inventoryOf(pedId(rm.ped)), item = inv ? findItem(inv, shown) : 0;
            int how = item ? drawItem(resolveEntity(&rm.ped), pedId(rm.ped), item) : 0;
            guardedSetWeapon(rm.ped, shown);
            ++g_redrawn;
            if (g_rate.ok(now, "weapon:"))
                logf("weapon: player %u (%s) holds 0x%08X%s after the draw, not 0x%08X: drawn again (%s)", id, rm.name.c_str(), held,
                     mapped ? " (mapped)" : "", shown, how == 1 ? "equip request" : how == 2 ? "equip function" : "no item");
        } else if (!rm.arm.checkDue(now) && rm.arm.redraws > 0 && held != shown && g_rate.ok(now, "weapon:")) {
            logf("weapon: player %u (%s) still holds 0x%08X, not 0x%08X, after %d draws: left so (WRONG weapon in its copy's hand)", id, rm.name.c_str(), held, shown,
                 rm.arm.redraws + 1);
        } else if (held == shown && g_rate.ok(now, "weapon:")) {
            logf("weapon: player %u (%s) holds 0x%08X: ok", id, rm.name.c_str(), held);
        }
    }
    // An armed copy's hand, every 5 s: the game may have put its weapon away, or taken it.
    if (!rm.dead && rm.arm.verifyDue(now)) {
        bool mapped = false;
        uint32_t held = heldItem(rm.ped, &mapped), shown = rm.arm.shown;
        if (rm.arm.verify(held, now)) {
            uint64_t inv = inventoryOf(pedId(rm.ped)), item = inv ? findItem(inv, shown) : 0;
            if (!item) {
                rm.arm.lost();
                ++g_lostItem;
                if (g_rate.ok(now, "weapon:"))
                    logf("weapon: player %u (%s): 0x%08X is gone from its copy's inventory (the copy holds 0x%08X): given again", id,
                         rm.name.c_str(), shown, held);
            } else {
                int how = drawItem(resolveEntity(&rm.ped), pedId(rm.ped), item);
                guardedSetWeapon(rm.ped, shown);
                ++g_lostHand;
                if (g_rate.ok(now, "weapon:"))
                    logf("weapon: player %u (%s): its copy held 0x%08X%s, not 0x%08X, though it was drawn: drawn again (%s; %d so far)", id,
                         rm.name.c_str(), held, mapped ? " (mapped)" : "", shown, how == 1 ? "equip request" : how == 2 ? "equip function" : "SET_CURRENT_PED_WEAPON only",
                         g_lostHand);
            }
        }
    }
    // Given up on: the second way of giving, once for this weapon; if it took, looked for again in 1 s.
    if (rm.arm.backupDue() && internalOn()) {
        int asked = 0, r = giveInternalAny(rm.ped, rm.arm.shown, &asked);
        rm.arm.backupGiven(r > 0);
        if (g_rate.ok(now, "weapon:"))
            logf("weapon: player %u (%s): 0x%08X never showed up: given the second way (game's give-weapon steps, rounds %d): %s%s%d "
                 "(%d given, %d failed so far)", id, rm.name.c_str(), rm.arm.shown, static_cast<int32_t>(arm::kGiveAmmo[asked]),
                 r > 0 ? "took it, request " : internalWhy(r), r > 0 ? "" : ", code ", r, g_internalGiven, g_internalFailed);
    }
    if (rm.arm.retry(want, now)) {
        ++g_retried;
        if (g_rate.ok(now, "weapon:"))
            logf("weapon: player %u (%s): 0x%08X given up on before: trying again (try %d)", id, rm.name.c_str(), want, rm.arm.retries + 1);
    }
    if (!rm.arm.busy(want)) return true;
    uint32_t pid = pedId(rm.ped);
    uint64_t inv = 0;
    arm::Facts f;
    if (want) {
        f.exists = weaponExists(want);
        inv = f.exists ? inventoryOf(pid) : 0;
        f.inventory = inv != 0;
        f.hasItem = inv && findItem(inv, want) != 0;
    }
    arm::Action a = rm.arm.step(want, now, f);
    switch (a) {
    case arm::PUT_AWAY:
        putAway(rm.ped);
        ++g_away;
        if (g_rate.ok(now, "weapon:")) logf("weapon: player %u (%s) holds nothing: put away", id, rm.name.c_str());
        break;
    case arm::GIVE: {
        // With its rounds; an item that has no ammo (a flashlight, binoculars, a bat) is refused so: then with none.
        static const char* const kAsked[3] = {"with its rounds", "with no ammo (-1), refused with rounds", "with 0 rounds, refused with rounds and with -1"};
        int took = -1;
        for (int i = 0; i < 3 && took < 0; ++i)
            if (addWeaponItem(inv, want, arm::kGiveAmmo[i])) took = i;
        ++g_given;
        // Refused every way: the second way of giving at once (once for this weapon).
        if (took < 0 && internalOn()) {
            int asked = 0, r = giveInternalAny(rm.ped, want, &asked);
            rm.arm.backupGiven(r > 0);
            if (g_rate.ok(now, "weapon:"))
                logf("weapon: player %u (%s): 0x%08X refused by the inventory: given the second way (rounds %d): %s%s%d", id, rm.name.c_str(),
                     want, static_cast<int32_t>(arm::kGiveAmmo[asked]), r > 0 ? "took it, request " : internalWhy(r), r > 0 ? "" : ", code ", r);
        }
        if (g_rate.ok(now, "weapon:"))
            logf("weapon: player %u (%s) holds 0x%08X: given to its copy (%s%s)", id, rm.name.c_str(), want,
                 took >= 0 ? "the inventory took it " : "the inventory refused it with rounds, with -1 and with 0: waiting 5 s anyway",
                 took >= 0 ? kAsked[took] : "");
        break;
    }
    case arm::DRAW: {
        if (weaponsEnabled(pid) == 0) enableWeapons(rm.ped);
        guardedSetWeapon(rm.ped, want);
        uint64_t item = findItem(inv, want);
        int how = item ? drawItem(resolveEntity(&rm.ped), pid, item) : 0;
        ++g_drawn;
        if (g_rate.ok(now, "weapon:"))
            logf("weapon: player %u (%s): 0x%08X drawn (%s)", id, rm.name.c_str(), want,
                 how == 1 ? "equip request" : how == 2 ? "equip function" : "SET_CURRENT_PED_WEAPON only");
        break;
    }
    case arm::UNKNOWN:
        ++g_unknown;
        if (g_rate.ok(now, "weapon:"))
            logf("weapon: player %u (%s) holds 0x%08X, which this game does not define as a weapon: left alone until it changes",
                 id, rm.name.c_str(), want);
        break;
    case arm::GAVE_UP:
        ++g_gaveUp;
        if (g_rate.ok(now, "weapon:"))
            logf("weapon: player %u (%s): 0x%08X never showed up in its copy's inventory in 5 s: its copy holds NOTHING; tried again in %d s",
                 id, rm.name.c_str(), want, static_cast<int>((rm.arm.retries < arm::kQuickRetries ? arm::kRetryEvery : arm::kSlowRetry) / 1000));
        break;
    default:
        break;
    }
    return true;
}

}  // namespace wsync
