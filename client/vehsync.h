// A vehicle's look and state the same in every game: its preset (variant, paint and fitted parts), its doors, tyres,
// windows and health, whether it burns out and its headlights go from whoever drives it to the others in
// NODE_VEHSTATE (vehstate.h), and their copies apply what differs.
// vimp.ini: veh_state=0 turns the whole node off; veh_look the preset, veh_parts the doors, tyres, windows and
// health, veh_burnout the burnout, veh_lights the headlights and high beams. Included by vimp.cpp inside its
// namespace, after pendingguard.h; log lines start "veh state:", "veh look:" and "veh lights:".
//
// Ported from ReVIved-MP (https://github.com/ReVIvedMP/ReVIved-MP, commit 60ea182), client/src/game/dedicated.rs
// (veh_look_comp, veh_preset, veh_preset_tick, VehNatives and veh_status_tick), GPL-3.0-or-later, Copyright (c) the
// ReVIvedMP contributors.
// Changed: written in C++ for VI:MP's client; preset and state go in one state node of the vehicle entity; a car
// handed over keeps the preset its maker said; a repair is told by a broken part becoming whole (not only by the
// whole car reading as new); doors are left alone on a copy while someone gets in or out; burnout and lights are
// added (the lights' reader is not from there: it was read from the game's dump).
#pragma once

namespace vsync {

// ---- the preset --------------------------------------------------------------------------------
// The game's lookup of a vehicle's appearance component by its id (component 0x1E), as the worker of
// _APPLY_VEHICLE_PRESET_BY_HASH uses it; the preset is the u32 at the component's +0x2E4.
const GameFn kLookComp = {
    0x4E68150, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1},
    "appearance lookup"};
constexpr uint32_t kPresetAt = 0x2E4;
constexpr uint64_t kApplyPreset = 0x6641A3E95C5A9BCFull;  // _APPLY_VEHICLE_PRESET_BY_HASH(vehicle, preset)

// ---- the lights' reader --------------------------------------------------------------------------
// No native reads a vehicle's lights. SET_VEHICLE_LIGHTS and SET_VEHICLE_FULLBEAM write them as variables of the
// vehicle, looked up by its id, and the game's own code reads them back with the function below (read from the dump).
const GameFn kStateStore = {
    0x4E9DBE0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1},
    "vehicle variables lookup"};
const GameFn kStateBool = {
    0x6BD00, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x89, 0xD1, 0xE8, 0xD1, 0x01, 0x00, 0x00, 0x83},
    "vehicle variable read"};
constexpr uint32_t kLightsVar = 0xC6A2C4F2, kHighBeamVar = 0xE3A0BAC9;

constexpr uint64_t kGetPaintSlot = 0x5F92584040AFFA8Full;
constexpr uint64_t kFitModItem = 0xF8D9720AB9633C40ull;
constexpr uint64_t kRemoveModItem = 0xBAF45734DD937C4Eull;
constexpr uint32_t kPaint1 = 0xFDB508CBu, kPaint2 = 0x96853611u;
constexpr uint32_t kSirenParts[] = {0x4FD248B1u, 0xE98F6CA0u, 0xECEABCD5u, 0x8B99F1D5u};

int g_on = -1, g_look = -1, g_lights = -1, g_paint = -1;  // -1 not checked, 0 off, 1 on
uintptr_t g_base = 0;

// What the server holds of each vehicle, as far as we know: said by its driver, or sent by us.
struct Known {
    vehstate::State st;
    uint16_t version = 0;  // of the node: the next one we send is newer
    bool any = false;
    uint64_t sentAt = 0, saidAt = 0;
    Vehicle read;          // ours: the handle whose first reading was logged
};
std::map<uint16_t, Known> g_known;
// A copy of someone else's vehicle, and what we did to it.
struct Copy {
    Vehicle v;
    uint64_t since = 0;
    uint32_t preset = 0;  // the preset the tries are for
    int tries = 0;
    uint64_t triedAt = 0;
    bool said = false;  // applied or refused, once
    // What we last put on it (read from it first).
    vehstate::State have;
    bool haveRead = false, burnout = false;
    uint64_t partsAfter = 0;  // not before: it was just made or dressed
    uint64_t lightsAt = 0, lightsSaidAt = 0;
    uint8_t lightsWant = 0;
    int lightsTries = 0;
    // Someone getting in or out: its doors are left alone until then.
    uint64_t busyUntil = 0, saidAt = 0;
    Entity seats[4] = {};
    bool seatsRead = false, weIn = false;
};
std::map<uint16_t, Copy> g_copies;
std::map<uint16_t, uint16_t> g_playerCar;  // remote player -> the vehicle its VEHICLE node last named (0: none)
std::map<uint16_t, uint16_t> g_playerLeft;  // and the one it last got out of
uint64_t g_lastStep = 0;

bool on() {
    if (g_on >= 0) return g_on == 1;
    g_on = 0;
    if (!g_cfg.vehState) {
        logf("veh state: off: veh_state=0");
        logf("veh look: off: veh_state=0");
        logf("veh lights: off: veh_state=0");
        g_look = g_lights = 0;
        return false;
    }
    g_on = 1;
    logf("veh state: on (node %u; parts %d, burnout %d)", vehstate::NODE_VEHSTATE, (int)g_cfg.vehParts, (int)g_cfg.vehBurnout);
    g_look = 0;
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_cfg.vehLook) logf("veh look: off: veh_look=0");
    else if (!g_base) logf("veh look: off: no game image");
    else if (!headMatches(g_base, kLookComp) || !headMatches(g_base, kObjectFromRef)) {
        const GameFn& f = !headMatches(g_base, kLookComp) ? kLookComp : kObjectFromRef;
        logf("veh look: off: the %s at +0x%X is not what the dump has (%s)", f.what, f.rva, headText(g_base, f.rva).c_str());
    } else {
        g_look = 1;
        logf("veh look: on (appearance lookup matches the dump)");
    }
    g_paint = 0;
    if (!g_cfg.vehPaint) logf("veh paint: off: veh_paint=0");
    else if (nativeExists(kGetPaintSlot) && nativeExists(kFitModItem)) {
        g_paint = 1;
        logf("veh paint: on (mod-slot natives found; Kerosene vehcustom path)");
    } else
        logf("veh paint: off: mod-slot natives not in this game");
    g_lights = 0;
    if (!g_cfg.vehLights) logf("veh lights: off: veh_lights=0");
    else if (!g_base) logf("veh lights: off: no game image");
    else {
        const GameFn* wrong = nullptr;
        for (const GameFn* f : {&kStateStore, &kStateBool, &kObjectFromRef})
            if (!wrong && !headMatches(g_base, *f)) wrong = f;
        if (wrong) {
            logf("veh lights: off: the %s at +0x%X is not what the dump has (%s)", wrong->what, wrong->rva,
                 headText(g_base, wrong->rva).c_str());
        } else {
            g_lights = 1;
            logf("veh lights: on (the lights' reader matches the dump)");
        }
    }
    return true;
}

uint64_t lookComp(uint32_t id) {
    __try {
        return reinterpret_cast<uint64_t (*)(uint32_t)>(g_base + kLookComp.rva)(id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// false: not readable (no object, no component).
bool readPreset(Vehicle v, uint32_t& preset) {
    uintptr_t object = 0;
    uint32_t id = 0;
    if (g_look != 1 || !vehicleObject(v, object, id)) return false;
    uint64_t comp = lookComp(id);
    return comp >= 0x10000 && readU32(static_cast<uintptr_t>(comp) + kPresetAt, preset);
}

// 1 read, 0 the vehicle has no variables, -1 the call faulted.
int askLights(uint32_t id, bool& lights, bool& high) {
    __try {
        uint64_t store = reinterpret_cast<uint64_t (*)(uint32_t)>(g_base + kStateStore.rva)(id);
        if (store < 0x10000) return 0;
        auto get = reinterpret_cast<bool (*)(uint64_t, uint32_t)>(g_base + kStateBool.rva);
        lights = get(store, kLightsVar);
        high = get(store, kHighBeamVar);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool readLights(Vehicle v, bool& lights, bool& high) {
    uintptr_t object = 0;
    uint32_t id = 0;
    if (g_lights != 1 || !vehicleObject(v, object, id)) return false;
    int got = askLights(id, lights, high);
    if (got < 0) {
        g_lights = 0;
        logf("veh lights: off: reading them failed (guarded)");
    }
    return got == 1;
}

bool putLights(Vehicle v, bool lights, bool high, bool setLights, bool setHigh) {
    __try {
        if (setLights) vh::invoke<void>(0x6AD351829D60F5F1ull, v, lights ? 2 : 1);  // SET_VEHICLE_LIGHTS: on, off
        if (setHigh) vh::invoke<void>(0x9408EC238C9C66B2ull, v, high ? TRUE : FALSE);  // SET_VEHICLE_FULLBEAM
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool applyPreset(Vehicle v, uint32_t preset) {
    __try {
        vh::invoke<void>(kApplyPreset, v, preset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int64_t paintSlot(Vehicle v, uint32_t slot) {
    __try {
        const uint32_t r = vh::invoke<uint32_t>(kGetPaintSlot, v, static_cast<uint64_t>(slot));
        return r == slot ? -1 : static_cast<int64_t>(r);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool readPaint(Vehicle v, uint32_t& pri, uint32_t& sec) {
    pri = sec = 0;
    if (g_paint != 1) return false;
    const int64_t a = paintSlot(v, kPaint1), b = paintSlot(v, kPaint2);
    if (a <= 0 && b <= 0) return false;
    if (a > 0) pri = static_cast<uint32_t>(a);
    if (b > 0) sec = static_cast<uint32_t>(b);
    return pri || sec;
}

bool fitMod(Vehicle v, uint32_t item) {
    __try {
        vh::invoke<void>(kFitModItem, v, static_cast<uint64_t>(item), uint64_t(0));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool applyPaint(Vehicle v, uint32_t pri, uint32_t sec) {
    if (g_paint != 1) return false;
    __try {
        if (pri) {
            const int64_t cur = paintSlot(v, kPaint1);
            if (cur > 0 && static_cast<uint32_t>(cur) != pri) vh::invoke<void>(kRemoveModItem, v, static_cast<uint64_t>(cur));
            if (cur != static_cast<int64_t>(pri)) fitMod(v, pri);
        }
        if (sec) {
            const int64_t cur = paintSlot(v, kPaint2);
            if (cur > 0 && static_cast<uint32_t>(cur) != sec) vh::invoke<void>(kRemoveModItem, v, static_cast<uint64_t>(cur));
            if (cur != static_cast<int64_t>(sec)) fitMod(v, sec);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void applySiren(Vehicle v) {
    if (!g_cfg.vehSiren) return;
    for (uint32_t part : kSirenParts) fitMod(v, part);
}

// ---- the parts ---------------------------------------------------------------------------------
// The title's own queries and setters (bit = door, wheel or window index). Guarded: one that fails turns them off.
bool g_partsBroken = false, g_burnoutBroken = false;

bool askParts(Vehicle v, uint8_t (&b)[vehstate::kParts]) {
    __try {
        for (int k = 0; k < vehstate::kBody; ++k) b[k] = 0;
        for (int i = 0; i < 6; ++i) {
            uint8_t bit = static_cast<uint8_t>(1 << i);
            if (vh::invoke<BOOL>(0xC3856EF8851E6EEBull, v, i)) b[vehstate::kDoorsOpen] |= bit;    // IS_VEHICLE_DOOR_FULLY_OPEN
            if (vh::invoke<BOOL>(0xFD52CBFD168644A9ull, v, i)) b[vehstate::kDoorsBroken] |= bit;  // IS_VEHICLE_DOOR_BROKEN
            if (vh::invoke<BOOL>(0x0522993D57192214ull, v, i, FALSE)) b[vehstate::kTyres] |= bit;  // IS_VEHICLE_TYRE_BURST
            if (!vh::invoke<BOOL>(0xC1FA4ED3F186EF59ull, v, i)) b[vehstate::kWindows] |= bit;      // IS_VEHICLE_WINDOW_INTACT
        }
        b[vehstate::kBody] = vehstate::health(vh::invoke<float>(0x81CC3E91BDEEC47Aull, v));    // GET_VEHICLE_BODY_HEALTH
        b[vehstate::kEngine] = vehstate::health(vh::invoke<float>(0xBC4DDF7E6F240053ull, v));  // GET_VEHICLE_ENGINE_HEALTH
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readParts(Vehicle v, uint8_t (&b)[vehstate::kParts]) {
    if (!g_cfg.vehParts || g_partsBroken) return false;
    if (askParts(v, b)) return true;
    g_partsBroken = true;
    logf("veh state: parts off: a vehicle query failed (guarded)");
    return false;
}

// What differs between `have` and `want` is put on `v`. Returns the calls made, -1 when one failed.
int putParts(Vehicle v, const uint8_t (&have0)[vehstate::kParts], const uint8_t (&want)[vehstate::kParts]) {
    __try {
        uint8_t have[vehstate::kParts];
        std::memcpy(have, have0, sizeof have);
        int calls = 0;
        if (vehstate::needsRepair(have, want)) {
            vh::invoke<void>(0x562E51A9867EED7Dull, v);  // SET_VEHICLE_FIXED
            ++calls;
            std::memcpy(have, vehstate::State{}.parts, sizeof have);
        }
        if (std::abs(want[vehstate::kBody] - have[vehstate::kBody]) >= 8) {
            vh::invoke<void>(0x0D73985FAA33551Bull, v, want[vehstate::kBody] / 250.f);  // SET_VEHICLE_BODY_HEALTH
            ++calls;
        }
        if (std::abs(want[vehstate::kEngine] - have[vehstate::kEngine]) >= 8) {
            vh::invoke<void>(0x74B9AB107423A466ull, v, want[vehstate::kEngine] / 250.f);  // SET_VEHICLE_ENGINE_HEALTH
            ++calls;
        }
        for (int i = 0; i < 6; ++i) {
            uint8_t bit = static_cast<uint8_t>(1 << i);
            bool broken = (want[vehstate::kDoorsBroken] & bit) != 0;
            if (broken && !(have[vehstate::kDoorsBroken] & bit)) {
                vh::invoke<void>(0x5E39287F699930DFull, v, i, TRUE);  // SET_VEHICLE_DOOR_BROKEN
                ++calls;
            } else if (!broken && ((want[vehstate::kDoorsOpen] ^ have[vehstate::kDoorsOpen]) & bit)) {
                if (want[vehstate::kDoorsOpen] & bit) vh::invoke<void>(0x5B98DBEDAAF31C6Dull, v, i, FALSE, FALSE);  // SET_VEHICLE_DOOR_OPEN
                else vh::invoke<void>(0xE02F15F695C3DB46ull, v, i, FALSE);  // SET_VEHICLE_DOOR_SHUT
                ++calls;
            }
            if ((want[vehstate::kTyres] & bit) && !(have[vehstate::kTyres] & bit)) {
                vh::invoke<void>(0x7EBEF0D1E7E88C8Dull, v, i, FALSE, 1000.f);  // SET_VEHICLE_TYRE_BURST
                ++calls;
            }
            if ((want[vehstate::kWindows] & bit) && !(have[vehstate::kWindows] & bit)) {
                vh::invoke<void>(0xEA0D220E8BA0EA5Dull, v, i);  // REMOVE_VEHICLE_WINDOW
                ++calls;
            }
        }
        return calls;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool askBurnout(Vehicle v, bool& on) {
    __try {
        on = vh::invoke<BOOL>(0x03F9F3B7C0AFD657ull, v) != 0;  // IS_VEHICLE_IN_BURNOUT
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool putBurnout(Vehicle v, bool on) {
    __try {
        vh::invoke<void>(0x59D3075D3CDA5945ull, v, on ? TRUE : FALSE);  // SET_VEHICLE_BURNOUT
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void burnoutFailed() {
    g_burnoutBroken = true;
    logf("veh state: burnout off: IS_VEHICLE_IN_BURNOUT or SET_VEHICLE_BURNOUT failed (guarded)");
}

std::string partsText(const vehstate::State& s) {
    char b[200];
    const char* lights = !(s.flags & vehstate::kLightsKnown) ? "not read"
                         : (s.flags & vehstate::kHighBeams)  ? "high beams"
                         : (s.flags & vehstate::kLights)     ? "on"
                                                             : "off";
    std::snprintf(b, sizeof b, "doors open 0x%02X broken 0x%02X, tyres 0x%02X, windows gone 0x%02X, body %u engine %u, lights %s%s",
                  s.parts[0], s.parts[1], s.parts[2], s.parts[3], s.parts[4], s.parts[5], lights,
                  (s.flags & vehstate::kBurnout) ? ", burnout" : "");
    return b;
}

// ---- the node ------------------------------------------------------------------------------------
// A vehicle entity under this id is announced: what we knew of the id was another's (its nodes follow).
void forget(uint16_t net) {
    g_known.erase(net);
    g_copies.erase(net);
}

// We joined again: other entities.
void reset() {
    g_known.clear();
    g_copies.clear();
    g_playerCar.clear();
    g_playerLeft.clear();
}

void onNode(uint16_t net, uint16_t version, const std::vector<uint8_t>& d) {
    vehstate::State st;
    if (!vehstate::read(d, st)) return;
    Known& k = g_known[net];
    if (st.preset && (!k.any || st.preset != k.st.preset)) logf("veh look: vehicle %u preset 0x%08X (its driver's)", net, st.preset);
    k.st = st;
    k.version = version;
    k.any = true;
}

void send(uint16_t net, Known& k, const vehstate::State& st) {
    k.st = st;
    k.any = true;
    k.sentAt = nowMs();
    Item it;
    it.kind = ITEM_NODE;
    it.net = net;
    it.node = vehstate::NODE_VEHSTATE;
    // Versions of their own, per vehicle: newer than what its last driver sent, whatever our other counter says.
    it.version = ++k.version;
    it.data = vehstate::data(st);
    g_relSend.push(it);
}

// The vehicles whose pose we report: the one we are in, and those of ours within 30 m (the one just left). Sent
// when it changes, and every 15 s while it is not intact.
void ours(Ped me, uint64_t now) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    for (auto& [local, mv] : g_myVehicles) {
        if (!mv.net || !ENTITY::DOES_ENTITY_EXIST(mv.veh)) continue;
        Vector3 c = ENTITY::GET_ENTITY_COORDS(mv.veh, FALSE);
        float dx = c.x - at.x, dy = c.y - at.y, dz = c.z - at.z;
        if (dx * dx + dy * dy + dz * dz > 30.f * 30.f && !PED::IS_PED_IN_VEHICLE(me, mv.veh, FALSE, FALSE, FALSE)) continue;
        Known& k = g_known[mv.net];
        vehstate::State st = k.st;  // what a part that is off or unreadable keeps
        uint32_t preset = 0;
        // A car handed to us keeps the preset it came with: our copy of it may not have taken it.
        if (readPreset(mv.veh, preset) && preset && !(mv.handed && st.preset)) st.preset = preset;
        uint8_t parts[vehstate::kParts];
        if (readParts(mv.veh, parts)) std::memcpy(st.parts, parts, sizeof st.parts);
        bool burning = false;
        if (g_cfg.vehBurnout && !g_burnoutBroken) {
            if (!askBurnout(mv.veh, burning)) burnoutFailed();
        }
        st.flags = burning ? vehstate::kBurnout : 0;
        bool lit = false, high = false;
        if (readLights(mv.veh, lit, high))
            st.flags |= vehstate::kLightsKnown | (lit ? vehstate::kLights : 0) | (high ? vehstate::kHighBeams : 0);
        if (g_paint == 1) {
            uint32_t pri = 0, sec = 0;
            if (readPaint(mv.veh, pri, sec)) {
                st.paintPri = pri;
                st.paintSec = sec;
            }
        }
        if (g_cfg.vehSiren) st.flags = static_cast<uint8_t>(st.flags | vehstate::kSiren);
        if (!(k.read == mv.veh)) {
            k.read = mv.veh;
            logf("veh state: ours (vehicle %u) first reading: %s, preset 0x%08X", mv.net, partsText(st).c_str(), st.preset);
        }
        bool changed = vehstate::differs(st, k.st);  // k.st starts intact, with no preset
        bool again = !vehstate::intact(k.st) && k.sentAt && now - k.sentAt >= 15000;
        if (!changed && !again) continue;
        if (st.preset != k.st.preset) logf("veh look: ours (vehicle %u) preset 0x%08X sent", mv.net, st.preset);
        if (changed && now - k.saidAt >= 1000) {
            k.saidAt = now;
            logf("veh state: ours (vehicle %u) sent: %s", mv.net, partsText(st).c_str());
        }
        send(mv.net, k, changed ? st : k.st);
    }
}

// The preset on a copy: from 1.5 s after it was made, at most 3 tries 2 s apart.
void dress(uint16_t net, Copy& c, uint32_t want, uint64_t now) {
    if (!want || now - c.since < 1500) return;
    if (c.preset != want) {
        c.preset = want;
        c.tries = 0;
        c.said = false;
    }
    if (c.said || (c.tries && now - c.triedAt < 2000)) return;
    uint32_t have = 0;
    if (!readPreset(c.v, have)) return;
    if (have == want) {
        if (c.tries) logf("veh look: vehicle %u: preset 0x%08X applied (try %d)", net, want, c.tries);
        c.said = true;
        return;
    }
    if (c.tries >= 3) {
        c.said = true;
        logf("veh look: vehicle %u: preset 0x%08X refused after 3 tries (it has 0x%08X; another model made here?)", net, want, have);
        return;
    }
    ++c.tries;
    c.triedAt = now;
    // A preset may put parts back: they are read and put on again after it.
    c.haveRead = false;
    c.partsAfter = now + 500;
    logf("veh look: vehicle %u has preset 0x%08X: applying 0x%08X (try %d)", net, have, want, c.tries);
    if (!applyPreset(c.v, want)) {
        g_look = 0;
        logf("veh look: off: _APPLY_VEHICLE_PRESET_BY_HASH failed (guarded)");
    }
}

// Who gets in or out, for each copy: its doors are the animation's until 3 s after.
void watchBoarding(Ped me, uint64_t now) {
    auto busy = [now](uint16_t net) {
        auto f = g_copies.find(net);
        if (f != g_copies.end()) f->second.busyUntil = now + 3000;
    };
    for (auto& [pid, pr] : g_remotes) {
        if (pr.kind != ENTITY_PLAYER) continue;
        uint16_t& last = g_playerCar[pid];
        if (last != pr.vehNet) {
            if (last) g_playerLeft[pid] = last;
            busy(last);
            busy(pr.vehNet);
            last = pr.vehNet;
        }
        if (pr.board.phase == anim::P_BOARDING) busy(pr.board.veh);
        if (pr.board.phase == anim::P_LEAVING) busy(g_playerLeft[pid]);
        if (pr.haveMotion && now - pr.motionAt < 3000 && (pr.motion.bits & anim::MB_ENTERING)) busy(pr.motion.enterNet);
    }
    Vehicle ourTry;
    int seat = -3;
    if (!guardedEntering(me, ourTry, seat)) ourTry = Vehicle{};
    for (auto& [net, c] : g_copies) {
        if (!ENTITY::DOES_ENTITY_EXIST(c.v)) continue;
        bool weIn = PED::IS_PED_IN_VEHICLE(me, c.v, FALSE, FALSE, FALSE) != FALSE;
        bool moved = c.seatsRead && weIn != c.weIn;
        c.weIn = weIn;
        for (int s = -1; s < 3; ++s) {
            Entity sits = pedInSeat(c.v, s);
            if (c.seatsRead && !(sits == c.seats[s + 1])) moved = true;
            c.seats[s + 1] = sits;
        }
        c.seatsRead = true;
        if (moved || (ourTry.valid() && ourTry == c.v)) c.busyUntil = now + 3000;
    }
}

// The parts and the burnout on a copy: only what differs from what we last put on it.
void repairAndBreak(uint16_t net, Copy& c, const vehstate::State& want, uint64_t now) {
    if (now - c.since < 1500 || now < c.partsAfter) return;
    if (g_cfg.vehParts && !g_partsBroken) {
        if (!c.haveRead) {
            if (!readParts(c.v, c.have.parts)) return;
            c.haveRead = true;
        }
        uint8_t to[vehstate::kParts];
        std::memcpy(to, want.parts, sizeof to);
        bool busy = now < c.busyUntil;
        if (busy) {  // a repair shuts the doors too: it waits as they do
            to[vehstate::kDoorsOpen] = c.have.parts[vehstate::kDoorsOpen];
            if (vehstate::needsRepair(c.have.parts, to)) std::memcpy(to, c.have.parts, sizeof to);
        }
        if (std::memcmp(to, c.have.parts, sizeof to) != 0) {
            int calls = putParts(c.v, c.have.parts, to);
            if (calls < 0) {
                g_partsBroken = true;
                logf("veh state: parts off: a vehicle setter failed (guarded)");
                return;
            }
            std::memcpy(c.have.parts, to, sizeof to);
            if (calls && now - c.saidAt >= 1000) {
                c.saidAt = now;
                logf("veh state: vehicle %u applied (%d calls): %s%s", net, calls, partsText(want).c_str(),
                     busy ? " (doors left: someone gets in or out)" : "");
            }
        }
    }
    if (g_cfg.vehBurnout && !g_burnoutBroken) {
        // A car no one drives (the server keeps it) burns nothing out, whatever its last driver said.
        auto info = g_vehInfo.find(net);
        bool on = (want.flags & vehstate::kBurnout) && !(info != g_vehInfo.end() && info->second.owner == 0);
        if (on != c.burnout) {
            if (!putBurnout(c.v, on)) return burnoutFailed();
            c.burnout = on;
            logf("veh state: vehicle %u burnout %s", net, on ? "on" : "off");
        }
    }
}

// The headlights and high beams on a copy: what differs from the copy's own reading, at most once a second and 3
// times for the same (if something keeps putting them back, it wins).
void lightUp(uint16_t net, Copy& c, uint8_t flags, uint64_t now) {
    if (!(flags & vehstate::kLightsKnown) || now - c.since < 1500 || now - c.lightsAt < 1000) return;
    bool lit = false, high = false;
    if (!readLights(c.v, lit, high)) return;
    const uint8_t want = flags & (vehstate::kLights | vehstate::kHighBeams);
    const uint8_t have = (lit ? vehstate::kLights : 0) | (high ? vehstate::kHighBeams : 0);
    if (want != c.lightsWant) {
        c.lightsWant = want;
        c.lightsTries = 0;
    }
    if (want == have) {
        if (now - c.lightsAt >= 10000) c.lightsTries = 0;  // it held: a later change of ours gets its tries
        return;
    }
    if (c.lightsTries > 3) return;
    c.lightsAt = now;
    if (++c.lightsTries > 3) {
        logf("veh lights: vehicle %u keeps lights %d high %d against its driver's %d %d: left as it is", net, (int)lit, (int)high,
             (int)!!(want & vehstate::kLights), (int)!!(want & vehstate::kHighBeams));
        return;
    }
    if (!putLights(c.v, want & vehstate::kLights, want & vehstate::kHighBeams, (want ^ have) & vehstate::kLights,
                   (want ^ have) & vehstate::kHighBeams)) {
        g_lights = 0;
        logf("veh lights: off: SET_VEHICLE_LIGHTS or SET_VEHICLE_FULLBEAM failed (guarded)");
        return;
    }
    if (now - c.lightsSaidAt >= 1000) {
        c.lightsSaidAt = now;
        logf("veh lights: vehicle %u had lights %d high %d: putting %d %d (try %d)", net, (int)lit, (int)high,
             (int)!!(want & vehstate::kLights), (int)!!(want & vehstate::kHighBeams), c.lightsTries);
    }
}

void copies(Ped me, uint64_t now) {
    for (auto& [net, rm] : g_remotes) {
        if (rm.kind != ENTITY_VEHICLE || !rm.spawned || net >= 0xFF00 || !ENTITY::DOES_ENTITY_EXIST(rm.ped)) continue;
        Copy& c = g_copies[net];
        if (!(c.v == rm.ped)) {
            c = Copy{};
            c.v = rm.ped;
            c.since = now;
        }
    }
    // A copy that became ours (handed over) stops burning out with us at its wheel.
    for (auto& [net, c] : g_copies) {
        if (!c.burnout) continue;
        auto f = g_remotes.find(net);
        if (f != g_remotes.end() && f->second.spawned && f->second.ped == c.v) continue;
        if (ENTITY::DOES_ENTITY_EXIST(c.v)) putBurnout(c.v, false);
        c.burnout = false;
        logf("veh state: vehicle %u burnout off (no longer a copy)", net);
    }
    watchBoarding(me, now);
    for (auto& [net, c] : g_copies) {
        auto f = g_remotes.find(net);
        if (f == g_remotes.end() || !f->second.spawned || !(f->second.ped == c.v) || !ENTITY::DOES_ENTITY_EXIST(c.v)) continue;
        auto k = g_known.find(net);
        if (k == g_known.end() || !k->second.any) continue;
        if (g_look == 1) dress(net, c, k->second.st.preset, now);
        const vehstate::State& st = k->second.st;
        if (g_paint == 1 && now - c.since >= 1500 && (st.paintPri || st.paintSec)) {
            uint32_t pri = 0, sec = 0;
            if (!readPaint(c.v, pri, sec) || pri != st.paintPri || sec != st.paintSec) applyPaint(c.v, st.paintPri, st.paintSec);
        }
        if ((st.flags & vehstate::kSiren) && g_cfg.vehSiren && now - c.since >= 1500) applySiren(c.v);
        repairAndBreak(net, c, k->second.st, now);
        lightUp(net, c, k->second.st.flags, now);
    }
}

// Four times a second.
void step(Ped me, uint64_t now) {
    if (g_myId < 0 || !me.valid() || now - g_lastStep < 250 || !on()) return;
    g_lastStep = now;
    ours(me, now);
    copies(me, now);
}

}  // namespace vsync
