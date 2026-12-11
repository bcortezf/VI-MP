// A vehicle's look the same in every game: its preset (variant, paint and fitted parts) goes from whoever drives it
// to the others in NODE_VEHSTATE (vehstate.h), and their copies apply it.
// vimp.ini: veh_state=0 turns the whole node off, veh_look=0 the preset. Included by vimp.cpp inside its namespace,
// after pendingguard.h; log lines start "veh state:" and "veh look:".
//
// Ported from ReVIved-MP (https://github.com/ReVIvedMP/ReVIved-MP, commit 60ea182), client/src/game/dedicated.rs
// (veh_look_comp, veh_preset, veh_preset_tick), GPL-3.0-or-later, Copyright (c) the ReVIvedMP contributors.
// Changed: written in C++ for VI:MP's client; the preset goes in a state node of the vehicle entity; a car handed
// over keeps the preset its maker said.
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

int g_on = -1, g_look = -1;  // -1 not checked, 0 off, 1 on
uintptr_t g_base = 0;

// What the server holds of each vehicle, as far as we know: said by its driver, or sent by us.
struct Known {
    vehstate::State st;
    uint16_t version = 0;  // of the node: the next one we send is newer
    bool any = false;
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
};
std::map<uint16_t, Copy> g_copies;
uint64_t g_lastStep = 0;

bool on() {
    if (g_on >= 0) return g_on == 1;
    g_on = 0;
    if (!g_cfg.vehState) {
        logf("veh state: off: veh_state=0");
        logf("veh look: off: veh_state=0");
        g_look = 0;
        return false;
    }
    g_on = 1;
    logf("veh state: on (node %u)", vehstate::NODE_VEHSTATE);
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

bool applyPreset(Vehicle v, uint32_t preset) {
    __try {
        vh::invoke<void>(kApplyPreset, v, preset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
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
    Item it;
    it.kind = ITEM_NODE;
    it.net = net;
    it.node = vehstate::NODE_VEHSTATE;
    // Versions of their own, per vehicle: newer than what its last driver sent, whatever our other counter says.
    it.version = ++k.version;
    it.data = vehstate::data(st);
    g_relSend.push(it);
}

// The vehicles whose pose we report: the one we are in, and those of ours within 30 m (the one just left).
void ours(Ped me, uint64_t now) {
    (void)now;
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    for (auto& [local, mv] : g_myVehicles) {
        if (!mv.net || !ENTITY::DOES_ENTITY_EXIST(mv.veh)) continue;
        Vector3 c = ENTITY::GET_ENTITY_COORDS(mv.veh, FALSE);
        float dx = c.x - at.x, dy = c.y - at.y, dz = c.z - at.z;
        if (dx * dx + dy * dy + dz * dz > 30.f * 30.f && !PED::IS_PED_IN_VEHICLE(me, mv.veh, FALSE, FALSE, FALSE)) continue;
        Known& k = g_known[mv.net];
        vehstate::State st = k.st;
        uint32_t preset = 0;
        // A car handed to us keeps the preset it came with: our copy of it may not have taken it.
        if (readPreset(mv.veh, preset) && preset && !(mv.handed && st.preset)) st.preset = preset;
        if (st == k.st) continue;
        if (st.preset != k.st.preset) logf("veh look: ours (vehicle %u) preset 0x%08X sent", mv.net, st.preset);
        send(mv.net, k, st);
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
    logf("veh look: vehicle %u has preset 0x%08X: applying 0x%08X (try %d)", net, have, want, c.tries);
    if (!applyPreset(c.v, want)) {
        g_look = 0;
        logf("veh look: off: _APPLY_VEHICLE_PRESET_BY_HASH failed (guarded)");
    }
}

void copies(uint64_t now) {
    for (auto& [net, rm] : g_remotes) {
        if (rm.kind != ENTITY_VEHICLE || !rm.spawned || net >= 0xFF00 || !ENTITY::DOES_ENTITY_EXIST(rm.ped)) continue;
        Copy& c = g_copies[net];
        if (!(c.v == rm.ped)) {
            c = Copy{};
            c.v = rm.ped;
            c.since = now;
        }
        auto k = g_known.find(net);
        if (k == g_known.end() || !k->second.any) continue;
        if (g_look == 1) dress(net, c, k->second.st.preset, now);
    }
}

// Four times a second.
void step(Ped me, uint64_t now) {
    if (g_myId < 0 || !me.valid() || now - g_lastStep < 250 || !on()) return;
    g_lastStep = now;
    ours(me, now);
    copies(now);
}

}  // namespace vsync
