// players_only=1 (VIMP_PLAYERS_ONLY, on by default): a world with players only, so sync work sees players and
// nothing else. Each game has its own people and traffic: what one player sees parked or driving by is not in
// the other's game, and a car one of them takes is still parked in the other's (two cars in one spot).
//
// Included inside vimp.cpp's namespace, after freeroam.h (it reads freeroam's settings so it does not undo them).
// What it does:
// - Every frame: people, scenario people, ambient people, traffic, random and parked car densities at 0
//   (freeroam_peds / freeroam_cars, when freeroam=1 sets them, win).
// - Once: no random trains, boats or police cars.
// - Once the world is up, then every 60 s: CLEAR_AREA around us (the game's own people and cars; mission entities,
//   which our copies of players and their cars and the cars we drive are, stay).
// - The measure: "population: N people, M vehicles" in vimp.log from the game's entity pools (used slots,
//   players and copies included), before the first clear, 10 s after it, and every 60 s.
#pragma once

namespace population {

struct State {
    bool started = false;
    uint64_t upSince = 0, lastClear = 0, lastCount = 0;
    int clears = 0;
    bool afterLogged = false;
} g;

void count(const char* when) {
    int peds = 0, vehs = 0, read = 0;
    poolModels(3, 0, peds, read);  // maxSlots 0: just the pool's used count
    poolModels(2, 0, vehs, read);
    logf("population: %d people, %d vehicles (%s)", peds, vehs, when);
}

void clearAround(Ped me) {
    // The car we sit in is ours to keep.
    if (PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) {
        Vehicle v = vh::invoke<Entity>(0xE5D157829F6B52FEull, me, FALSE);  // GET_VEHICLE_PED_IS_USING
        if (v.valid()) ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v, TRUE, TRUE);
    }
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    float p[3] = {at.x, at.y, at.z};
    bool ok = clearArea(p, 400.0f);
    ++g.clears;
    if (!ok || g.clears <= 2) logf("population: cleared 400 m around us%s", ok ? "" : " (CLEAR_AREA failed, guarded)");
}

// Every frame, from tick().
void step(Ped me, uint64_t now) {
    if (!g_cfg.playersOnly) return;
    bool ourPeds = !(freeroam::g.on && freeroam::g.peds >= 0);
    bool ourCars = !(freeroam::g.on && freeroam::g.cars >= 0);
    if (ourPeds) {
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(0.0f);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(0.0f);
        vh::invoke<void>(0x1DF591DA54F2AAC0ull, 0.0f);  // _SET_AMBIENT_PED_DENSITY_MULTIPLIER_THIS_FRAME
    }
    if (ourCars) {
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.0f);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.0f);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.0f);
    }
    if (!g.started) {
        g.started = true;
        vh::invoke<void>(0x817D5675EEA93911ull, FALSE);  // SET_RANDOM_TRAINS
        vh::invoke<void>(0xB1C924780BB2BB92ull, FALSE);  // SET_RANDOM_BOATS
        vh::invoke<void>(0xFDB2AC92EFD1974Dull, FALSE);  // SET_CREATE_RANDOM_COPS
        logf("population: players only (people %s, cars %s; players_only=0 for the game's own)",
             ourPeds ? "off" : "as freeroam_peds says", ourCars ? "off" : "as freeroam_cars says");
    }
    // The world is up: our ped exists, no loading screen, the screen faded in, for 3 s.
    bool up = me.valid() && !DLC::GET_IS_LOADING_SCREEN_ACTIVE() && CAM::IS_SCREEN_FADED_IN();
    if (!up) {
        g.upSince = 0;
        return;
    }
    if (!g.upSince) g.upSince = now;
    if (now - g.upSince < 3000) return;
    if (!g.lastClear || now - g.lastClear >= 60000) {
        count(g.lastClear ? "before clearing again" : "world up, before clearing");
        clearAround(me);
        g.lastClear = g.lastCount = now;
        g.afterLogged = false;
    }
    if (!g.afterLogged && now - g.lastClear >= 10000) {
        g.afterLogged = true;
        count("10 s after clearing");
    }
}

}  // namespace population
