// "tasks" in the chat: for 30 s ("tasks 60": 60 s), what our ped and the nearest remote player's copy are doing,
// as changes only, so the actions that are not replicated yet (punches, kicks, getting in and out of cars) can be
// read side by side. Read-only natives only; nothing in the game is changed.
//
// The log (all lines start with "tasks:"):
//   tasks: start, 30 s; remote #2 (Ana) at 4.1 m
//   tasks: +0.000 s me at start: 33 46 267
//   tasks: +0.400 s me +215 +238 -33 -46
//   tasks: +0.400 s remote #2 +215 -33
//   tasks: +1.100 s me state: melee 0->1, weapon 0xA2719263->0x00000000
//   tasks: IS_PED_RUNNING_MELEE_TASK failed; not read again
//   tasks: end after 30 s: 74 sweeps; me 41 task changes, 12 state changes; remote #2 18 and 3
//
// The full sweep (GET_IS_TASK_ACTIVE 0-599) is spread over 4 frames, 150 indices a frame for each ped, and starts
// again 100 ms after the last one began (at the earliest). The states are read every 100 ms.
#pragma once

namespace actionprobe {

constexpr int kTasks = 600;
constexpr int kPerFrame = 150;
constexpr uint64_t kEveryMs = 100;

struct Who {
    const char* label = "me";
    uint16_t id = 0;  // remote id, 0 for us
    bool on[kTasks] = {};
    bool now[kTasks] = {};
    bool have = false;  // a whole sweep done before
    bool broken = false;
    int taskChanges = 0, stateChanges = 0;
    std::vector<std::pair<std::string, std::string>> fields;
};

struct State {
    uint64_t until = 0, began = 0, sweepAt = 0, stateAt = 0;
    int next = 0;  // next index of the running sweep, kTasks when none
    int sweeps = 0;
    int seconds = 30;
    Who me, rem;
    bool hasRem = false;
    bool off[32] = {};  // a state native that failed once
} g;

bool guardedTask(Entity p, int i, bool& out) {
    __try {
        out = TASK::GET_IS_TASK_ACTIVE(p, i) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedRead1(uint64_t hash, Entity p, int& out) {
    __try {
        out = vh::invoke<int>(hash, p);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedRead2(uint64_t hash, Entity p, int arg, int& out) {
    __try {
        out = vh::invoke<int>(hash, p, arg);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedWeapon(Entity p, uint32_t& out) {
    __try {
        // This build's GET_CURRENT_PED_WEAPON takes (ped, out, int, BOOL), as currentWeapon() in vimp.cpp calls it.
        alignas(16) uint64_t h[4] = {0, 0, 0, 0};
        vh::invoke<int>(0x465FE2ABC5781BB4ull, p, reinterpret_cast<Any>(h), 0, TRUE);
        out = static_cast<uint32_t>(h[0]);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedInCar(Entity p, bool& out) {
    __try {
        out = PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedMeleeTarget(Entity p, bool& out) {
    __try {
        Entity t = vh::invoke<Entity>(0xED6802C6E75C1611ull, p);  // GET_MELEE_TARGET_FOR_PED
        out = t.valid();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

struct Flag { const char* name; const char* native; uint64_t hash; int args; };  // args 2: (ped, 0)
const Flag kFlags[] = {
    {"melee", "IS_PED_IN_MELEE_COMBAT", 0xE152AEA6B1DF64D3ull, 1},
    {"melee_task", "IS_PED_RUNNING_MELEE_TASK", 0x72CA8A3B6BECD283ull, 1},
    {"ragdoll", "IS_PED_RAGDOLL", 0xA7E3A4AAB81B1688ull, 1},
    {"stunned", "IS_PED_BEING_STUNNED", 0x4BEC7117B045331Cull, 2},
    {"jumping", "IS_PED_JUMPING", 0xFF5F4068312543A6ull, 1},
    {"climbing", "IS_PED_CLIMBING", 0xB74019DCAC1734B0ull, 1},
    {"diving", "IS_PED_DIVING", 0x901064EEAAD847DBull, 1},
    {"shooting", "IS_PED_SHOOTING", 0x32F80E5ECB9E97D7ull, 1},
    {"reloading", "IS_PED_RELOADING", 0x739BA6AEDB4EFF39ull, 1},
    {"getting_in", "IS_PED_GETTING_INTO_A_VEHICLE", 0xA8DDB87144F9D4D4ull, 1},
    {"ducking", "IS_PED_DUCKING", 0x4A3A181499F79EF6ull, 1},
    {"crouch_move", "GET_PED_CROUCH_MOVEMENT", 0x294D59B6750719B8ull, 2},
    {"action_mode", "IS_PED_USING_ACTION_MODE", 0x2F7A08BAFF18CB97ull, 1},
};
constexpr int kFlagCount = sizeof kFlags / sizeof kFlags[0];
constexpr int kOffWeapon = kFlagCount, kOffTarget = kFlagCount + 1, kOffInCar = kFlagCount + 2;

double since(uint64_t now) { return (now - g.began) / 1000.0; }

Ped pedOf(const Who& w) {
    if (!w.id) return PLAYER::PLAYER_PED_ID();
    auto it = g_remotes.find(w.id);
    if (it == g_remotes.end() || !it->second.spawned || it->second.kind == ENTITY_VEHICLE) return Ped{};
    return it->second.ped;
}

void failed(int k, const char* native) {
    if (g.off[k]) return;
    g.off[k] = true;
    logf("tasks: %s failed; not read again", native);
}

void readState(Who& w, Ped p, uint64_t now) {
    std::vector<std::pair<std::string, std::string>> f;
    for (int k = 0; k < kFlagCount; ++k) {
        if (g.off[k]) continue;
        int v = 0;
        bool ok = kFlags[k].args == 2 ? guardedRead2(kFlags[k].hash, p, 0, v) : guardedRead1(kFlags[k].hash, p, v);
        if (!ok) {
            failed(k, kFlags[k].native);
            continue;
        }
        f.emplace_back(kFlags[k].name, v ? "1" : "0");
    }
    if (!g.off[kOffInCar]) {
        bool v = false;
        if (guardedInCar(p, v)) f.emplace_back("in_car", v ? "1" : "0");
        else failed(kOffInCar, "IS_PED_IN_ANY_VEHICLE");
    }
    if (!g.off[kOffWeapon]) {
        uint32_t h = 0;
        if (guardedWeapon(p, h)) {
            char b[16];
            snprintf(b, sizeof b, "0x%08X", h);
            f.emplace_back("weapon", b);
        } else failed(kOffWeapon, "GET_CURRENT_PED_WEAPON");
    }
    if (!g.off[kOffTarget]) {
        bool t = false;
        if (guardedMeleeTarget(p, t)) f.emplace_back("melee_target", t ? "1" : "0");
        else failed(kOffTarget, "GET_MELEE_TARGET_FOR_PED");
    }
    if (w.fields.empty()) {
        std::string all;
        for (auto& [n, v] : f) all += (all.empty() ? "" : ", ") + n + " " + v;
        logf("tasks: +%.3f s %s state at start: %s", since(now), w.label, all.c_str());
    } else {
        std::string diff;
        for (auto& [n, v] : f)
            for (auto& [n0, v0] : w.fields)
                if (n0 == n && v0 != v) diff += (diff.empty() ? "" : ", ") + n + " " + v0 + "->" + v;
        if (!diff.empty()) {
            ++w.stateChanges;
            logf("tasks: +%.3f s %s state: %s", since(now), w.label, diff.c_str());
        }
    }
    w.fields = std::move(f);
}

void sweepPart(Who& w, Ped p, int from, int to) {
    if (w.broken) return;
    for (int i = from; i < to; ++i) {
        bool v = false;
        if (!guardedTask(p, i, v)) {
            w.broken = true;
            logf("tasks: GET_IS_TASK_ACTIVE(%s, %d) failed; %s's tasks no longer read", w.label, i, w.label);
            return;
        }
        w.now[i] = v;
    }
}

void sweepDone(Who& w, uint64_t now) {
    if (w.broken) return;
    std::string s;
    if (!w.have) {
        for (int i = 0; i < kTasks; ++i)
            if (w.now[i]) s += " " + std::to_string(i);
        logf("tasks: +%.3f s %s at start:%s", since(now), w.label, s.empty() ? " (none)" : s.c_str());
    } else {
        for (int i = 0; i < kTasks; ++i)
            if (w.now[i] && !w.on[i]) s += " +" + std::to_string(i);
        for (int i = 0; i < kTasks; ++i)
            if (!w.now[i] && w.on[i]) s += " -" + std::to_string(i);
        if (!s.empty()) {
            ++w.taskChanges;
            logf("tasks: +%.3f s %s%s", since(now), w.label, s.c_str());
        }
    }
    std::memcpy(w.on, w.now, sizeof w.on);
    w.have = true;
}

void finish(uint64_t now) {
    char rem[64] = "no remote";
    if (g.hasRem) snprintf(rem, sizeof rem, "%s %d and %d", g.rem.label, g.rem.taskChanges, g.rem.stateChanges);
    logf("tasks: end after %.0f s: %d sweeps; me %d task changes, %d state changes; %s", since(now), g.sweeps,
         g.me.taskChanges, g.me.stateChanges, rem);
    kit::chatLine("tasks", "done (log: tasks)", kit::kSun);
    g.until = 0;
}

void step(Ped me, uint64_t now) {
    if (!g.until) return;
    if (now >= g.until || !me.valid()) {
        finish(now);
        return;
    }
    Ped rp;
    if (g.hasRem) {
        rp = pedOf(g.rem);
        if (!rp.valid() || !ENTITY::DOES_ENTITY_EXIST(rp)) {
            logf("tasks: +%.3f s %s is gone; only ours from here", since(now), g.rem.label);
            g.hasRem = false;
        }
    }
    if (now >= g.stateAt) {
        g.stateAt = now + kEveryMs;
        readState(g.me, me, now);
        if (g.hasRem) readState(g.rem, rp, now);
    }
    if (g.next >= kTasks && now >= g.sweepAt) {
        g.next = 0;
        g.sweepAt = now + kEveryMs;
    }
    if (g.next < kTasks) {
        int to = std::min(kTasks, g.next + kPerFrame);
        sweepPart(g.me, me, g.next, to);
        if (g.hasRem) sweepPart(g.rem, rp, g.next, to);
        g.next = to;
        if (g.next >= kTasks) {
            ++g.sweeps;
            sweepDone(g.me, now);
            if (g.hasRem) sweepDone(g.rem, now);
        }
    }
}

char g_remLabel[48];

// "tasks" or "tasks N" (5-300 s), with or without a slash.
bool command(const std::string& line) {
    std::string l = line;
    if (!l.empty() && l[0] == '/') l.erase(0, 1);
    if (l != "tasks" && l.rfind("tasks ", 0) != 0) return false;
    int s = l.size() > 6 ? std::atoi(l.c_str() + 6) : 30;
    if (s < 5 || s > 300) s = 30;
    logf("tasks: asked in the chat (%s)", line.c_str());
    Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid()) {
        logf("tasks: PLAYER_PED_ID invalid: nothing done");
        kit::chatLine("tasks", "no ped of ours yet: nothing done", kit::kSun);
        return true;
    }
    uint64_t now = nowMs();
    g.me = Who{};
    g.rem = Who{};
    std::memset(g.off, 0, sizeof g.off);
    g.seconds = s;
    g.began = now;
    g.until = now + static_cast<uint64_t>(s) * 1000;
    g.sweepAt = g.stateAt = now;
    g.next = kTasks;
    g.sweeps = 0;
    g.hasRem = false;
    // The nearest remote player's copy (a person, not a car), kept for the whole window.
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    float best = 1e9f;
    for (auto& [id, rm] : g_remotes) {
        if (!rm.spawned || rm.kind == ENTITY_VEHICLE || !rm.ped.valid()) continue;
        Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        float d = std::sqrt((c.x - at.x) * (c.x - at.x) + (c.y - at.y) * (c.y - at.y) + (c.z - at.z) * (c.z - at.z));
        if (d < best) {
            best = d;
            g.rem.id = id;
        }
    }
    if (g.rem.id) {
        g.hasRem = true;
        snprintf(g_remLabel, sizeof g_remLabel, "remote #%u", g.rem.id);
        g.rem.label = g_remLabel;
        logf("tasks: start, %d s; %s (%s) at %.1f m", s, g_remLabel, g_remotes[g.rem.id].name.c_str(), best);
    } else {
        logf("tasks: start, %d s; no remote player near, only ours", s);
    }
    char b[96];
    snprintf(b, sizeof b, "%d s: punch, kick, get in and out of a car (log: tasks)", s);
    kit::chatLine("tasks", b, kit::kSun);
    return true;
}

}  // namespace actionprobe
