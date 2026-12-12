// player_blips=1 (default): every other player whose copy is here has a blip on the minimap and the pause map, the
// game's own companion blip attached to the copy (it follows the copy by itself). A copy made again (death, a new
// model, coming back into range) is another ped and gets a new blip; a copy that goes takes its blip with it
// (deletePed calls dropBlip). A player out of range (vimp_range, 300 m by default) has no copy here, so no blip.
//
// The blip carries no name: this game names a blip only after one of its own players (SET_BLIP_NAME_TO_PLAYER_NAME),
// and a copy is a ped, not a player of the game. The name tag over the copy (ui.h) says who it is.
//
// The playerblips resource does the same from Lua; it reads the client convar vimp_client_player_blips and adds
// nothing while this is on, so a player never has two blips.
//
// Taken from vimp (gecko-vimp), https://github.com/Geckomacabre/vimp, commit c4a47fe,
// crates/vimp-asi/src/game.rs (`blip_entity`, `remove_blip`: BLIP_ADD_FOR_ENTITY with the style and arguments the
// game's scripts give an entity blip, REMOVE_BLIP by address), GPL-3.0-or-later, Copyright (c) the vimp contributors.
// Changed: written in C++ for VI:MP's client, run in the client itself instead of a resource, every call guarded.
//
// Included by vimp.cpp inside its namespace, after combatsync.h. Log lines start "blips:".
#pragma once

namespace pblips {

constexpr Hash kStyleBuddy = 0x811F9939;   // joaat "blip_style_buddy"
constexpr Hash kEntityBlip = 0xEA2BE367;   // the modifier the game's scripts give with an entity blip
constexpr uint64_t kAddForEntity = 0x2591839EDC08B3D0ull, kDoesBlipExist = 0xBF7F4C4E327D05E8ull;

int g_on = -1;      // -1 not checked, 0 off, 1 on
uint64_t g_next = 0;
uint32_t g_added = 0, g_failed = 0;

bool guardedAdd(Ped ped, int& out) {
    out = 0;
    __try {
        out = vh::invoke<int>(kAddForEntity, kStyleBuddy, ped, kEntityBlip, 0, Vector3{}, TRUE);  // BLIP_ADD_FOR_ENTITY
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool guardedExists(int blip, bool& out) {
    out = false;
    __try {
        out = vh::invoke<BOOL>(kDoesBlipExist, blip) != 0;  // DOES_BLIP_EXIST
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool on() {
    if (g_on >= 0) return g_on == 1;
    g_on = 0;
    if (!g_cfg.playerBlips) {
        logf("blips: off (player_blips=0)");
        return false;
    }
    if (!nativeExists(kAddForEntity)) {
        logf("blips: off: BLIP_ADD_FOR_ENTITY is not in this game");
        return false;
    }
    g_on = 1;
    logf("blips: on (player_blips=1): every other player's copy has a blip on the minimap and the map");
    return true;
}

// player_blips changed while playing (the settings menu): checked again, and with it off every blip goes.
void apply() {
    g_on = -1;
    if (g_cfg.playerBlips) return;
    for (auto& [id, rm] : g_remotes)
        if (rm.blip) dropBlip(rm);
}

// Twice a second: a blip on every player copy that has none, and none left on a copy that is gone.
void step(uint64_t now) {
    if (now < g_next) return;
    g_next = now + 500;
    if (!on()) return;
    for (auto& [id, rm] : g_remotes) {
        if (id == kMirrorId || rm.kind != ENTITY_PLAYER) continue;
        bool alive = rm.spawned && !rm.stale && ENTITY::DOES_ENTITY_EXIST(rm.ped);
        if (rm.blip && (!alive || rm.blipPed != rm.ped)) dropBlip(rm);
        if (rm.blip) {
            bool exists = false;
            if (guardedExists(rm.blip, exists) && !exists) dropBlip(rm);  // the game took it away: made again
        }
        if (!alive || rm.blip) continue;
        int b = 0;
        if (guardedAdd(rm.ped, b) && b) {
            rm.blip = b;
            rm.blipPed = rm.ped;
            if (++g_added <= 8 || (g_added & (g_added - 1)) == 0)
                logf("blips: player %u (%s): blip %d on its copy (%u so far)", id, rm.name.c_str(), b, g_added);
        } else if (++g_failed <= 8 || (g_failed & (g_failed - 1)) == 0) {
            logf("blips: player %u (%s): the game made no blip (%u so far)", id, rm.name.c_str(), g_failed);
        }
    }
}

}  // namespace pblips
