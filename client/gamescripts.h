// The game's own scripts (story, phone, ambient life), the FiveM way. FiveM does not hold a key down to keep the
// phone away: in its sessions the single-player scripts never run at all. GTA VI keeps its threads in a list we can
// walk with natives, so we can see which are running and end the ones a multiplayer world does not want.
//
// Included inside vimp.cpp's namespace, after population.h.
// - Once the world is up, then every 60 s: walk the threads and write each script we have not seen yet in the log,
//   "game scripts: thread <id> <hash> [<name>]". The hash is the game's (joaat of the script's name); names are only
//   ours, guessed (GTA V's names: VI's may differ).
// - kill_scripts=<hash>,<hash>,... in vimp.ini (or VIMP_KILL_SCRIPTS): every 2 s each thread running one of those
//   scripts is ended (TERMINATE_THREAD); "game scripts: ended thread <id> <hash>" the first times. Default: none.
// - "scripts" in the chat: the list now, in the chat and the log. "scripts kill <hash>": end that script now and
//   for the rest of the session (only in this game).
// Our own thread (the one ViceHook runs us in) is never ended. Every native here is guarded.
#pragma once

#include <set>

namespace gamescripts {

constexpr uint64_t kResetIter = 0x232797B2C6C7D147ull;  // SCRIPT_THREAD_ITERATOR_RESET
constexpr uint64_t kNextIter = 0x817C8283C31C04E9ull;   // SCRIPT_THREAD_ITERATOR_GET_NEXT_THREAD_ID
constexpr uint64_t kHashOf = 0xCA4D7C2F8DB34762ull;     // _GET_HASH_OF_THREAD
constexpr uint64_t kTerminate = 0xBF15E5AD7812AD51ull;  // TERMINATE_THREAD
constexpr uint64_t kThisThread = 0x9410969FAAADA3CBull; // GET_ID_OF_THIS_THREAD
constexpr int kMaxThreads = 1024;

uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        char c = *s >= 'A' && *s <= 'Z' ? *s + 32 : *s;
        h += static_cast<uint8_t>(c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

// Names to try against the hashes. A match is a hint, not proof.
const char* const kGuesses[] = {
    "main", "main_persistent", "startup", "standard_global_init", "standard_global_reg", "initial", "ingamehud",
    "cellphone_controller", "cellphone_flashhand", "dialler", "phone", "phone_controller", "phone_main", "smartphone",
    "appcontacts", "appinternet", "appcamera", "appmedia", "appemail", "apptextmessage", "appsettings", "apptrackify",
    "appmpemail", "appjipmp", "social_controller", "selector", "player_controller", "player_timetable_scene",
    "flow_controller", "mission_triggerer_a", "mission_triggerer_b", "mission_triggerer_c", "mission_triggerer_d",
    "mission_stat_watcher", "randomchar_controller", "ambient_controller", "ambient_tonya", "blip_controller",
    "respawn_controller", "save_anywhere", "savegame_bed", "shop_controller", "stats_controller", "taxiservice",
    "vehicle_gen_controller", "family_scene_m", "event_controller", "comms_controller", "context_controller",
    "code_controller", "building_controller", "cheat_controller", "achievement_controller", "pickup_controller",
    "restrictedareas", "replay_controller", "dialogue_handler", "emergencycalllauncher", "emergencycall",
    "freemode", "am_mp_property_int", "net_main", "prologue1", "jason", "lucia",
};

struct State {
    bool started = false;
    std::set<uint32_t> seen;      // script hashes already written in the log
    std::set<uint32_t> kill;      // kill_scripts and "scripts kill"
    std::map<uint32_t, int> ended;  // how many times each was ended (for the log)
    uint64_t upSince = 0, lastList = 0, lastKill = 0;
    int self = -1;                // our own thread
    bool broken = false;          // a native failed: stop touching threads for the session
    bool askList = false;
} g;

const char* guess(uint32_t h) {
    static std::map<uint32_t, const char*> names;
    if (names.empty())
        for (const char* n : kGuesses) names[joaat(n)] = n;
    auto it = names.find(h);
    return it == names.end() ? nullptr : it->second;
}

// Every running thread: (id, script hash). False if a native threw.
bool walk(std::vector<std::pair<int, uint32_t>>& out) {
    out.clear();
    __try {
        vh::invoke<void>(kResetIter);
        for (int i = 0; i < kMaxThreads; ++i) {
            int id = vh::invoke<int>(kNextIter);
            if (id == 0) break;
            uint32_t h = static_cast<uint32_t>(vh::invoke<int>(kHashOf, id));
            out.emplace_back(id, h);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool terminate(int id) {
    __try {
        vh::invoke<void>(kTerminate, id);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

int thisThread() {
    __try { return vh::invoke<int>(kThisThread); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

std::string label(uint32_t h) {
    char b[96];
    const char* n = guess(h);
    std::snprintf(b, sizeof b, "0x%08X%s%s%s", h, n ? " (" : "", n ? n : "", n ? "?)" : "");
    return b;
}

void addKills(const std::string& list) {
    size_t at = 0;
    while (at < list.size()) {
        size_t end = list.find_first_of(", ;", at);
        std::string one = list.substr(at, end == std::string::npos ? std::string::npos : end - at);
        if (!one.empty()) {
            char* stop = nullptr;
            unsigned long long v = std::strtoull(one.c_str(), &stop, 0);
            if (stop && *stop == 0 && v && v <= 0xFFFFFFFFull) g.kill.insert(static_cast<uint32_t>(v));
            else if (stop && *stop) g.kill.insert(joaat(one.c_str()));  // a name: its hash
        }
        if (end == std::string::npos) break;
        at = end + 1;
    }
}

// "scripts" and "scripts kill <hash or name>" in the chat.
bool command(const std::string& line) {
    std::string l = line[0] == '/' ? line.substr(1) : line;
    if (l == "scripts") { g.askList = true; return true; }
    if (l.rfind("scripts kill ", 0) == 0) {
        size_t before = g.kill.size();
        addKills(l.substr(13));
        kit::chatLine("scripts", g.kill.size() > before ? "ending it now and whenever it comes back" : "not a hash or a name",
                      kit::kSun);
        g.lastKill = 0;
        return true;
    }
    return false;
}

void list(bool toChat) {
    std::vector<std::pair<int, uint32_t>> all;
    if (!walk(all)) {
        g.broken = true;
        logf("game scripts: walking the threads failed (guarded); not tried again");
        return;
    }
    int fresh = 0;
    for (auto& [id, h] : all) {
        bool isNew = g.seen.insert(h).second;
        if (isNew) ++fresh;
        if (isNew || toChat)
            logf("game scripts: thread %d %s%s", id, label(h).c_str(), id == g.self ? " [ours]" : "");
        if (toChat) kit::chatLine("scripts", std::to_string(id) + "  " + label(h) + (id == g.self ? "  ours" : ""), kit::kSun);
    }
    logf("game scripts: %zu running, %d not seen before", all.size(), fresh);
    if (toChat) kit::chatLine("scripts", std::to_string(all.size()) + " running (list in " + g_logName + ")", kit::kSun);
}

void killStep() {
    std::vector<std::pair<int, uint32_t>> all;
    if (!walk(all)) {
        g.broken = true;
        logf("game scripts: walking the threads failed (guarded); not tried again");
        return;
    }
    for (auto& [id, h] : all) {
        if (id == g.self || !g.kill.count(h)) continue;
        bool ok = terminate(id);
        int n = ++g.ended[h];
        if (!ok) {
            g.broken = true;
            logf("game scripts: TERMINATE_THREAD %d %s failed (guarded); not tried again", id, label(h).c_str());
            return;
        }
        if (n <= 3 || n % 50 == 0) logf("game scripts: ended thread %d %s (%d times)", id, label(h).c_str(), n);
    }
}

// Every frame, from tick().
void step(Ped me, uint64_t now) {
    if (!g.started) {
        g.started = true;
        addKills(iniString("kill_scripts", ""));
        if (const char* e = std::getenv("VIMP_KILL_SCRIPTS")) addKills(e);
        g.self = thisThread();
        logf("game scripts: our thread %d; ending %zu script(s) when they run", g.self, g.kill.size());
    }
    if (g.broken) return;
    bool up = me.valid() && !DLC::GET_IS_LOADING_SCREEN_ACTIVE() && CAM::IS_SCREEN_FADED_IN();
    if (!up) { g.upSince = 0; return; }
    if (!g.upSince) g.upSince = now;
    if (now - g.upSince < 3000) return;
    if (g.askList) { g.askList = false; list(true); g.lastList = now; }
    else if (!g.lastList || now - g.lastList >= 60000) { list(false); g.lastList = now; }
    if (!g.kill.empty() && !g.broken && (!g.lastKill || now - g.lastKill >= 2000)) {
        killStep();
        g.lastKill = now;
    }
}

}  // namespace gamescripts
