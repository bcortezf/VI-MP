// freeroam=1 (VIMP_FREEROAM=1, what `vimp play` asks by default): the game as a place to meet, not the story.
//
// Included inside vimp.cpp's namespace, just before tick() (it uses logf, iniString, sendMsg, vec, nowMs).
// What it does, once the world is up:
// - Asks the server where players start (INFO; the server's --spawn) and puts us there, once per start.
//   freeroam_spawn=x,y,z[,heading] in vimp.ini wins over the server's.
// - No police: wanted level capped at 0 and cleared every second (freeroam_wanted=1 leaves it alone).
// - Lists the game's script threads (hash of each) in vimp.log at start and whenever the list changes, so
//   the story's scripts can be named; freeroam_kill=hash,hash,... ends those threads whenever they run. The story
//   starts its prologue again about once a second; looked for once a second (as before 0.2.7), each new one ran up
//   to a second before it was ended, and in that time it took the player's tasks away: getting into a car was
//   cancelled 5 times in 6. Now they are looked for every frame (freeroam_kill_ms=0; 1000 is the old way).
// - freeroam_peds / freeroam_cars (0..1): how many people and cars the game puts around (default: as is).
#pragma once

namespace freeroam {

struct State {
    bool loaded = false, on = false;
    bool wanted = false;               // freeroam_wanted=1: keep the police
    float peds = -1.0f, cars = -1.0f;  // density multipliers, -1: leave the game's
    std::vector<uint32_t> kill;        // script hashes to end
    bool haveLocalSpawn = false;
    float spawn[4] = {};
    // the server's answer
    bool asked = false, answered = false, serverSpawn = false;
    uint64_t lastAsk = 0;
    int asks = 0;
    // placing us
    uint64_t readySince = 0, lastTry = 0;
    int tries = 0;
    bool placed = false;
    // scripts
    uint64_t lastScan = 0;
    std::vector<std::pair<int, uint32_t>> threads;
    int killed = 0;
    int killMs = 0;                    // freeroam_kill_ms: how often the scripts to end are looked for (0: every frame)
    uint64_t lastKillPass = 0, lastKill = 0;
    uint64_t intruderSince = 0;        // a script to end is running since then (0: none)
    uint64_t lastIntruderStart = 0, lastIntruderRan = 0;  // the last one: when it started, how long it ran
    bool release = false;              // a story script was ended: give the player back (cameras, tasks)
    bool released = false;             // done once: the story starts its script again every second or so
} g;

std::vector<float> floats(const std::string& s) {
    std::vector<float> out;
    const char* p = s.c_str();
    while (*p) {
        char* end = nullptr;
        float v = std::strtof(p, &end);
        if (end == p) break;
        out.push_back(v);
        p = end;
        while (*p == ',' || *p == ' ') ++p;
    }
    return out;
}

void load() {
    g.loaded = true;
    g.on = iniString("freeroam", "0") == "1";
    if (!g.on) return;
    g.wanted = iniString("freeroam_wanted", "0") == "1";
    auto peds = floats(iniString("freeroam_peds", ""));
    auto cars = floats(iniString("freeroam_cars", ""));
    if (!peds.empty()) g.peds = peds[0];
    if (!cars.empty()) g.cars = cars[0];
    // F024C932: the prologue (a new game starts it; the story starts it again whenever it ends).
    std::string kill = iniString("freeroam_kill", "F024C932");
    for (const char* p = kill.c_str(); *p;) {
        char* end = nullptr;
        unsigned long long h = std::strtoull(p, &end, 16);
        if (end == p) break;
        g.kill.push_back(static_cast<uint32_t>(h));
        p = end;
        while (*p == ',' || *p == ' ') ++p;
    }
    g.killMs = std::clamp(std::atoi(iniString("freeroam_kill_ms", "0").c_str()), 0, 5000);
    auto sp = floats(iniString("freeroam_spawn", ""));
    if (sp.size() >= 3) {
        g.haveLocalSpawn = true;
        for (size_t k = 0; k < 4; ++k) g.spawn[k] = k < sp.size() ? sp[k] : 0.0f;
    }
    logf("freeroam: on (police %s, peds %.2f, cars %.2f, %zu scripts to end, looked for every %d ms, spawn %s)",
         g.wanted ? "on" : "off", g.peds, g.cars, g.kill.size(), g.killMs, g.haveLocalSpawn ? "from vimp.ini" : "from the server");
}

// INFO_REPLY (type 13): u64 t, u16 version, string name, u8 players, u8 max, u8 has spawn, [4 × f32].
// Called by onDatagram for every datagram of that type.
void onInfo(const uint8_t* b, size_t n) {
    Reader r{b + 3, n - 3};
    r.get<uint64_t>();
    r.get<uint16_t>();
    uint8_t len = r.get<uint8_t>();
    if (!r.ok || r.n < len) return;
    std::string name(reinterpret_cast<const char*>(r.p), len);
    r.p += len;
    r.n -= len;
    int players = r.get<uint8_t>(), max = r.get<uint8_t>();
    bool has = r.get<uint8_t>() != 0;
    float s[4] = {};
    if (has)
        for (float& v : s) v = r.get<float>();
    if (!r.ok || g.answered) return;
    g.answered = true;
    logf("freeroam: server \"%s\" (%d/%d players)%s", name.c_str(), players, max, has ? "" : ", no spawn point");
    if (has && !g.haveLocalSpawn) {
        g.serverSpawn = true;
        std::memcpy(g.spawn, s, sizeof s);
        logf("freeroam: spawn %.1f %.1f %.1f, heading %.0f", s[0], s[1], s[2], s[3]);
    }
}

void scanScripts(uint64_t now) {
    std::vector<std::pair<int, uint32_t>> now_list;
    SCRIPT::SCRIPT_THREAD_ITERATOR_RESET();
    for (int guard = 0; guard < 512; ++guard) {
        int id = SCRIPT::SCRIPT_THREAD_ITERATOR_GET_NEXT_THREAD_ID();
        if (id == 0) break;
        now_list.emplace_back(id, static_cast<uint32_t>(SCRIPT::_GET_HASH_OF_THREAD(id)));
    }
    bool pass = g.killMs <= 0 || now - g.lastKillPass >= static_cast<uint64_t>(g.killMs);
    if (pass) g.lastKillPass = now;
    bool intruder = false;
    for (auto& [id, h] : now_list) {
        if (std::find(g.kill.begin(), g.kill.end(), h) != g.kill.end()) {
            intruder = true;
            if (!g.intruderSince) g.intruderSince = g.lastIntruderStart = now;
            if (!pass) continue;
            SCRIPT::TERMINATE_THREAD(id);
            g.lastKill = now;
            g.lastIntruderRan = now - g.intruderSince;
            // The story starts it again about once a second: log the first time, then every 100.
            if (g.killed % 100 == 0) logf("freeroam: ended script %08X (thread %d), %d times so far", h, id, g.killed + 1);
            ++g.killed;
            if (!g.released) g.release = true;
        }
    }
    // The list without the scripts we end over and over: they would flood the log.
    auto quiet = [](std::vector<std::pair<int, uint32_t>> v) {
        v.erase(std::remove_if(v.begin(), v.end(), [](auto& t) { return std::find(g.kill.begin(), g.kill.end(), t.second) != g.kill.end(); }), v.end());
        return v;
    };
    if (!intruder || pass) g.intruderSince = 0;
    if (quiet(now_list) != quiet(g.threads)) {
        std::string added, gone;
        char one[24];
        for (auto& t : now_list)
            if (std::find(g.threads.begin(), g.threads.end(), t) == g.threads.end()) {
                snprintf(one, sizeof one, " %08X:%d", t.second, t.first);
                added += one;
            }
        for (auto& t : g.threads)
            if (std::find(now_list.begin(), now_list.end(), t) == now_list.end()) {
                snprintf(one, sizeof one, " %08X:%d", t.second, t.first);
                gone += one;
            }
        logf("freeroam: %zu scripts; new:%s%s%s", now_list.size(), added.empty() ? " -" : added.c_str(),
             gone.empty() ? "" : "; gone:", gone.c_str());
        g.threads = now_list;
    }
    g.lastScan = now;
}

void place(Ped me, uint64_t now) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    float dx = at.x - g.spawn[0], dy = at.y - g.spawn[1];
    if (dx * dx + dy * dy < 3.0f * 3.0f) {
        g.placed = true;
        logf("freeroam: at the spawn point (try %d)", g.tries);
        return;
    }
    // As the autotest learned: one SET_ENTITY_COORDS right after loading may not take; try each 1.5 s,
    // alternating with the game's own teleport.
    if (now - g.lastTry < 1500) return;
    if (g.tries >= 8) {
        g.placed = true;
        logf("freeroam: could not move to the spawn point (still %.0f m away)", std::sqrt(dx * dx + dy * dy));
        return;
    }
    g.lastTry = now;
    Vector3 to = vec(g.spawn[0], g.spawn[1], g.spawn[2]);
    if (g.tries % 2 == 0) {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, to, FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(me, g.spawn[3]);
    } else {
        PLAYER::START_PLAYER_TELEPORT(PLAYER::GET_PLAYER_INDEX(), to, g.spawn[3], TRUE, TRUE, TRUE, FALSE, FALSE, FALSE);
    }
    ++g.tries;
}

// Every frame, from tick().
void step(Ped me, uint64_t now) {
    if (!g.loaded) load();
    if (!g.on) return;
    // Ask the server once, again every 2 s until it answers (10 times at most).
    if (!g.answered && g.asks < 10 && now - g.lastAsk >= 2000) {
        Writer w(6 /* INFO */);
        w.put<uint64_t>(now);
        sendMsg(w);
        g.lastAsk = now;
        ++g.asks;
    }
    if (g.peds >= 0) {
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(g.peds);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(g.peds);
    }
    if (g.cars >= 0) {
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(g.cars);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(g.cars);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(g.cars);
    }
    // The world is up: our ped exists, no loading screen, the screen faded in, for 3 s.
    bool up = me.valid() && !DLC::GET_IS_LOADING_SCREEN_ACTIVE() && CAM::IS_SCREEN_FADED_IN();
    if (!up) {
        g.readySince = 0;
        return;
    }
    if (!g.readySince) g.readySince = now;
    if (now - g.readySince < 3000) return;
    static uint64_t lastWanted = 0;
    scanScripts(now);
    if (!g.wanted && now - lastWanted >= 1000) {
        lastWanted = now;
        PLAYER::SET_MAX_WANTED_LEVEL(0);
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me);
    }
    // A story script we ended may leave its cameras on and the player held: drop them, then place us again.
    if (g.release) {
        g.release = false;
        g.released = true;
        CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(me, FALSE);
        logf("freeroam: script cameras off, player tasks cleared");
        g.placed = false;
        g.tries = 0;
    }
    if (!g.placed && (g.haveLocalSpawn || g.serverSpawn)) place(me, now);
}

// For the log of a cancelled enter (vimp.cpp enterWatch): what the story's script did around then.
std::string intruderText(uint64_t now) {
    if (!g.on || g.kill.empty()) return "none to end";
    if (!g.lastIntruderStart) return "none seen yet";
    char b[160];
    snprintf(b, sizeof b, "last started %llu ms ago, ran %llu ms%s; looked for every %d ms",
             (unsigned long long)(now - g.lastIntruderStart), (unsigned long long)g.lastIntruderRan,
             g.intruderSince ? " (one is running now)" : "", g.killMs);
    return b;
}

void setKillMs(int ms) { g.killMs = ms; }

}  // namespace freeroam
