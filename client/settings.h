// settings.h: the in-game settings menu, and settings that change while playing.
//
// menu_key (F2 by default; Esc is the game's own menu) opens it: up and down choose a row, left and right
// (or Enter) change it, Esc or menu_key close it. A pad works too: the D-pad, A and B. A change shows at
// once and is written to vimp.ini.
//
// The voice rows pick the microphone and the speakers (Windows' list, read again each time the menu opens),
// show the microphone's level live, let you hear yourself and play a test chime: no server needed.
//
// A second page (Tab, Page Up/Down, or the pad's shoulder buttons) holds the test and debug switches: the sync,
// combat, weapon, vehicle, outfit and connection keys of vimp.ini that take effect while playing. A few that only
// count when the game starts are there too, marked "restart": changing one only writes vimp.ini.
//
// vimp.ini is also watched: when another program changes it (the launcher's Settings, or an editor), the
// rows' keys that changed are applied while playing.
//
// Included by vimp.cpp inside its anonymous namespace, after ui.h (it uses g_cfg, g_voice, voiceStart, ui::).
#pragma once

namespace population { void emptyWorld(); }  // population.h, included later
namespace settings {

struct Choice { std::string value, label; };

struct Opt {
    const char* key;
    const char* group;
    const char* label;
    const char* hint;
    std::vector<Choice> choices;
    bool toggle = false;  // choices are {"1", "0"}: drawn as a switch
    bool level = false;   // choices are numbers in order: drawn with a bar
    std::function<std::string()> get;
    std::function<void(const std::string&)> set;
    bool transient = false;                // not kept in vimp.ini (a test)
    bool button = false;                   // choices[0].label on a button; Enter or a side presses it
    bool emptyIsValue = false;             // "" is a value ("Windows default"), not "not in vimp.ini"
    std::function<float()> meter, mark;    // a live meter instead of the value, and its tick
    std::function<void(Opt&)> refresh;     // fills `choices` again when the menu opens
    int page = 0;                          // 0 settings, 1 debug and tests
    bool restart = false;                  // only read when the game starts: a change is written, not applied
    std::function<void()> apply;           // natives to call after a change, from frame() (the game's thread)
    bool due = false;                      // `apply` waits for the next frame
};

std::string num(float v) {
    char b[32];
    snprintf(b, sizeof b, "%g", v);
    return b;
}

// Numbers as choices: `label` makes each one's label ("50 m", "125%").
std::vector<Choice> numbers(std::initializer_list<float> vs, const std::function<std::string(float)>& label) {
    std::vector<Choice> out;
    for (float v : vs) out.push_back({num(v), label(v)});
    return out;
}

std::string percent(float v) { return std::to_string(static_cast<int>(std::lround(v * 100))) + "%"; }
std::string metresLabel(float v) { return std::to_string(static_cast<int>(v)) + " m"; }
std::string msLabel(float v) {
    int ms = static_cast<int>(std::lround(v));
    return ms == 0 ? "0 ms (as reported)" : (ms > 0 ? "+" : "") + std::to_string(ms) + " ms";
}

Opt toggle(const char* key, const char* group, const char* label, const char* hint, bool* flag,
           std::function<void(bool)> after = nullptr) {
    Opt o{key, group, label, hint, {{"1", "On"}, {"0", "Off"}}, true, false};
    o.get = [flag] { return std::string(*flag ? "1" : "0"); };
    o.set = [flag, after](const std::string& v) {
        *flag = v != "0";
        if (after) after(*flag);
    };
    return o;
}

Opt number(const char* key, const char* group, const char* label, const char* hint, float* value, std::vector<Choice> choices,
           std::function<void(float)> after = nullptr) {
    Opt o{key, group, label, hint, std::move(choices), false, true};
    o.get = [value] { return num(*value); };
    o.set = [value, after](const std::string& v) {
        *value = static_cast<float>(std::atof(v.c_str()));
        if (after) after(*value);
    };
    return o;
}

// An int (0/1/2 modes) as choices.
Opt modes(const char* key, const char* group, const char* label, const char* hint, int* value, std::vector<Choice> choices,
          std::function<void()> apply = nullptr) {
    Opt o{key, group, label, hint, std::move(choices), false, false};
    o.get = [value] { return std::to_string(*value); };
    o.set = [value](const std::string& v) { *value = std::atoi(v.c_str()); };
    o.apply = std::move(apply);
    o.page = 1;
    return o;
}

// A debug-page switch on a bool of g_cfg.
Opt dtoggle(const char* key, const char* group, const char* label, const char* hint, bool* flag, std::function<void()> apply = nullptr) {
    Opt o = toggle(key, group, label, hint, flag);
    o.apply = std::move(apply);
    o.page = 1;
    return o;
}

// A key only read when the game starts: its value is what vimp.ini says (or `def`), and a change only writes the file.
Opt restartRow(const char* key, const char* group, const char* label, const char* hint, const char* def, std::vector<Choice> choices,
               bool toggle = false);

std::string keyName(int vk) {
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return std::string(1, static_cast<char>(vk));
    if (vk == VK_CAPITAL) return "CAPS LOCK";
    if (vk == VK_LMENU) return "LEFT ALT";
    return "key " + std::to_string(vk);
}

// A device's name, short enough for the menu.
std::string shortName(const std::string& n, size_t max = 34) {
    std::wstring w = kit::wide(n);
    if (w.size() <= max) return n;
    return kit::narrow(w.substr(0, max - 1)) + "…";
}

// Microphone or speakers: "" is Windows' default; a device no longer there stays a choice until changed.
Opt device(const char* key, const char* label, const char* hint, bool mic) {
    Opt o{key, "Microphone and speakers", label, hint, {{"", "Windows default"}}, false, false};
    o.emptyIsValue = true;
    o.get = [mic] { return mic ? g_cfg.voiceIn : g_cfg.voiceOut; };
    o.set = [mic](const std::string& v) {
        (mic ? g_cfg.voiceIn : g_cfg.voiceOut) = v;
        g_voice.setDevices(g_cfg.voiceIn, g_cfg.voiceOut);
        if (g_voiceOn) voice::restartDevices();
    };
    o.refresh = [mic](Opt& self) {
        std::vector<voice::Device> list = voice::devices(mic);
        std::string def = "Windows default";
        for (auto& d : list)
            if (d.isDefault) def = "Default: " + d.name;
        self.choices = {{"", shortName(def)}};
        bool have = false;
        std::string cur = self.get();
        for (auto& d : list) {
            self.choices.push_back({d.id, shortName(d.name)});
            have = have || d.id == cur;
        }
        if (!cur.empty() && !have) self.choices.push_back({cur, "Not connected"});
    };
    return o;
}

void voiceRows(std::vector<Opt>& o) {
    o.push_back(device("voice_input_device", "Microphone", "Where your voice comes from. Default follows Windows.", true));
    o.push_back(device("voice_output_device", "Speakers or headphones", "Where the others' voices play. Default follows Windows.", false));
    {
        Opt m{"mic_level", "Microphone and speakers", "Microphone level", "Speak: the bar moves. The tick is where the open microphone starts.", {{"", ""}}, false, false};
        m.transient = true;
        m.get = [] { return std::string(); };
        m.set = [](const std::string&) {};
        m.meter = [] { return g_voiceOn ? kit::micMeter(g_voice.micLevel.load()) : 0.0f; };
        m.mark = [] { return g_cfg.voiceOpen ? kit::micMeter(g_cfg.vadLevel) : -1.0f; };
        o.push_back(m);
    }
    {
        Opt h{"hear_myself", "Microphone and speakers", "Hear yourself", "Your microphone in your headphones, as the others hear it. Only you; off when the menu closes.",
              {{"1", "On"}, {"0", "Off"}}, true, false};
        h.transient = true;
        h.get = [] { return std::string(g_voice.monitor.load() ? "1" : "0"); };
        h.set = [](const std::string& v) { g_voice.monitor = v != "0"; };
        o.push_back(h);
    }
    {
        Opt t{"test_sound", "Microphone and speakers", "Test the speakers", "Plays two notes where the voices play.", {{"play", "Play"}}, false, false};
        t.transient = true;
        t.button = true;
        t.get = [] { return std::string("play"); };
        t.set = [](const std::string&) { g_voice.testSound(); };
        o.push_back(t);
    }
}

std::string secondsLabel(float v) { return v == 0 ? "Never" : std::to_string(static_cast<int>(v)) + " s"; }

// Weapon keys: the letter, or none.
Opt keyRow(const char* key, const char* group, const char* label, const char* hint, int* vk) {
    Opt o{key, group, label, hint, {{"none", "None"}, {"E", "E"}, {"F", "F"}, {"G", "G"}, {"Q", "Q"}, {"X", "X"}, {"Z", "Z"}}, false, false};
    o.get = [vk] {
        if (!*vk) return std::string("none");
        if ((*vk >= '0' && *vk <= '9') || (*vk >= 'A' && *vk <= 'Z')) return std::string(1, static_cast<char>(*vk));
        return keyName(*vk);
    };
    o.set = [vk](const std::string& v) { *vk = keyByName(v); };
    o.page = 1;
    return o;
}

// The debug and tests page. Each row's key is read by vimp.cpp once at start into g_cfg, and used where it counts:
// changing g_cfg here is enough, unless `apply` says what else to do.
void debugRows(std::vector<Opt>& o) {
    const char* P = "Players and world";
    o.push_back(dtoggle("player_blips", P, "Player blips", "A blip on every other player's copy (minimap and map).",
                        &g_cfg.playerBlips, [] { pblips::apply(); }));
    o.push_back(dtoggle("players_only", P, "Players only", "None of the game's own people or traffic.", &g_cfg.playersOnly,
                        [] { if (g_cfg.playersOnly) population::emptyWorld(); }));
    o.push_back(dtoggle("empty_world", P, "Empty world", "No people, traffic or parked cars over the whole map (with players_only=1).",
                        &g_cfg.emptyWorld, [] { if (g_cfg.playersOnly) population::emptyWorld(); }));
    {
        Opt m{"interp", P, "Interpolation", "Hermite: copies move on a curve between poses. Linear: straight lines.",
              {{"hermite", "Hermite"}, {"linear", "Linear"}}, false, false};
        m.get = [] { return std::string(g_cfg.interpHermite ? "hermite" : "linear"); };
        m.set = [](const std::string& v) { g_cfg.interpHermite = v != "linear"; };
        m.page = 1;
        o.push_back(m);
    }
    o.push_back(dtoggle("adaptive_delay", P, "Adaptive delay", "Each player shown as far behind as their poses need.", &g_cfg.adaptiveDelay));

    const char* C = "Combat";
    o.push_back(modes("damage_by_me", C, "Damage by me", "Which drops of a copy's health are ours.",
                      &g_cfg.damageByMe, {{"0", "0: as before"}, {"1", "1: record or shot"}, {"2", "2: record only"}}));
    o.push_back(dtoggle("damage_sync", C, "Damage sync", "Health a copy loses to us goes to its player.", &g_cfg.damageSync));
    o.push_back(dtoggle("melee_sync", C, "Melee sync", "Another player's punches played with the game's fighting.", &g_cfg.meleeSync));
    o.push_back(dtoggle("melee_blame", C, "Melee blame", "A copy in reach that loses health while you fight: your blow.", &g_cfg.meleeBlame));
    o.push_back(modes("melee_react", C, "Melee react", "A blow taken is felt: a cry and a small push.", &g_cfg.meleeReact,
                      {{"1", "On"}, {"0", "Off"}}));
    o.back().toggle = true;
    o.push_back(modes("hurt_apply", C, "Hurt apply", "1: hits on us use the game's damage. 0: health set directly.", &g_cfg.hurtApply,
                      {{"1", "1: game damage"}, {"0", "0: set health"}}));
    o.push_back(dtoggle("copy_hit_guard", C, "Copy hit guard", "Health a copy's own blows or car take from you is given back.",
                        &g_cfg.copyHitGuard));
    o.push_back(dtoggle("shot_sync", C, "Shot sync", "Other players' shots fire a harmless bullet from their copy.", &g_cfg.shotSync));
    o.push_back(dtoggle("shot_vehicle", C, "Drive-by shots", "Shots from a car are shown too.", &g_cfg.shotVehicle));
    o.push_back(dtoggle("aim_sync", C, "Aim sync", "A copy raises its weapon while its player aims.", &g_cfg.aimSync));
    o.push_back(dtoggle("shot_task", C, "Shot task", "An aiming copy fires with the weapon task (animation, flash).", &g_cfg.shotTask));
    o.push_back(dtoggle("death_sync", C, "Death sync", "A player's death kills their copy here.", &g_cfg.deathSync));

    const char* W = "Weapons";
    o.push_back(dtoggle("weapon_give", W, "Weapon give", "The weapon another player holds is given to their copy.", &g_cfg.weaponGive));
    o.push_back(dtoggle("weapon_give_internal", W, "Weapon give, second way",
                        "When the inventory refuses a weapon, it is given another way.", &g_cfg.weaponGiveInternal));
    o.push_back(dtoggle("weapon_drop_sync", W, "Weapon drops", "Dropped weapons lie on the ground for everyone.", &g_cfg.weaponDropSync,
                        [] { if (g_cfg.weaponDropSync) drops::hello(); else drops::reset(); }));
    o.push_back(dtoggle("weapon_drop_on_death", W, "Drop on death", "When you die, the weapon you held is dropped.", &g_cfg.weaponDropOnDeath));
    o.push_back(keyRow("weapon_drop_key", W, "Drop key", "Lets the weapon in hand go.", &g_cfg.weaponDropKey));
    o.push_back(keyRow("weapon_pickup_key", W, "Pick up key", "Picks up a weapon on the ground near you.", &g_cfg.weaponPickupKey));

    const char* V = "Vehicles";
    o.push_back(dtoggle("veh_siren", V, "Sirens", "Send the siren and fit police parts on copies.", &g_cfg.vehSiren));
    o.push_back(dtoggle("veh_parts", V, "Vehicle damage", "Doors, tyres, windows, body and engine health.", &g_cfg.vehParts));
    o.push_back(dtoggle("veh_burnout", V, "Burnouts", "Burnouts shown on copies.", &g_cfg.vehBurnout));

    const char* O = "Outfits";
    o.push_back(modes("outfit_mode", O, "Outfit mode", "How copies are dressed; changing it dresses them again.", &g_cfg.outfitMode,
                      {{"0", "0: pool"}, {"1", "1: MetaPed"}, {"2", "2: pool, then MetaPed"}}, [] { osync::modeChanged(); }));
    o.push_back(restartRow("outfit_sync", O, "Outfit sync", "What you wear is sent; copies are dressed.", "1", {{"1", "On"}, {"0", "Off"}}, true));
    o.push_back(restartRow("outfit_body", O, "Outfit body", "A copy's own body goes in first.", "1",
                           {{"0", "0"}, {"1", "1"}, {"2", "2"}}));
    o.push_back(restartRow("outfit_allow", O, "Outfit allowed bodies", "Items' bodies put on the game's allowed list.", "1",
                           {{"1", "On"}, {"0", "Off"}}, true));

    const char* N = "Connection";
    {
        Opt a = number("conn_lost_after", N, "Connection lost after", "Silence from the server before the box shows.",
                       nullptr, numbers({0, 2, 3, 5, 10, 20, 30}, secondsLabel));
        a.get = [] { return num(static_cast<float>(g_cfg.connLostAfterMs / 1000)); };
        a.set = [](const std::string& v) { g_cfg.connLostAfterMs = std::clamp(std::atoi(v.c_str()), 0, 60) * 1000; };
        a.page = 1;
        o.push_back(a);
        Opt c = number("conn_lost_countdown", N, "Countdown", "How long the box counts down before we disconnect.",
                       nullptr, numbers({5, 10, 15, 30, 60, 120}, secondsLabel));
        c.get = [] { return num(static_cast<float>(g_cfg.connLostSeconds)); };
        c.set = [](const std::string& v) { g_cfg.connLostSeconds = std::clamp(std::atoi(v.c_str()), 1, 300); };
        c.page = 1;
        o.push_back(c);
    }
    o.push_back(dtoggle("conn_lost_quit", N, "Close the game", "When the countdown ends, the game closes.", &g_cfg.connLostQuit));

    const char* L = "Logs";
    o.push_back(restartRow("prompt_debug", L, "Prompt log", "In vimp.log, why each resource prompt is drawn or not.", "0",
                           {{"1", "On"}, {"0", "Off"}}, true));
    o.push_back(restartRow("freeroam", L, "Freeroam", "No police, the server's spawn point (vimp play sets it).", "0",
                           {{"1", "On"}, {"0", "Off"}}, true));
}

std::vector<Opt>& opts() {
    static std::vector<Opt> o;
    if (!o.empty()) return o;
    o.push_back(toggle("debug", "Interface", "Debug panel", "The network and sync panel, top left, and the world marks.",
                       &g_cfg.debug, [](bool on) { if (on) g_debugShown = true; }));
    o.push_back(toggle("tags", "Interface", "Name tags", "Names, health and state over other players.", &g_cfg.tags));
    o.push_back(number("tag_range", "Interface", "Name tag distance", "Players further away get no tag.", &ui::s.tagRange,
                       numbers({50, 100, 150, 250, 500}, metresLabel)));
    o.push_back(number("tag_lead_ms", "Interface", "Name tag timing",
                       "Turn the camera: if the tags trail their players, raise it; if they run ahead, lower it.",
                       &ui::s.leadMs, numbers({-100, -67, -33, 0, 17, 33, 50, 67, 100, 133}, msLabel)));
    o.push_back(toggle("players_list", "Interface", "Player list", "Top right; its key shows and hides it.", &ui::s.list,
                       [](bool on) { if (on) ui::g_listShown = true; }));
    o.push_back(toggle("notices", "Interface", "Notices", "When a player comes near or leaves, and when the link drops.",
                       &ui::s.notices));
    o.push_back(toggle("chat", "Interface", "Text chat", "Off: no chat lines and Enter does nothing.", &ui::g_chatOn));
    o.push_back(toggle("disable_phone", "Interface", "Game phone off",
                       "On: the game's phone does not open (INPUT_PHONE disabled, and the T key kept from the game).",
                       &g_phoneOff));
    o.push_back(number("ui_scale", "Interface", "Interface size", "Everything VI:MP draws, bigger or smaller.", &ui::s.scale,
                       numbers({0.75f, 0.9f, 1, 1.1f, 1.25f, 1.5f}, percent)));
    o.push_back(toggle("voice", "Voice", "Voice chat", "Off: you neither hear nor are heard.", &g_cfg.voice, [](bool on) {
        if (on && !g_voiceOn) voiceStart();
    }));
    {
        Opt m{"voice_mode", "Voice", "Talk", "", {{"ptt", "Push to talk"}, {"open", "Open microphone"}}, false, false};
        static std::string hint = "Push to talk: hold " + keyName(g_cfg.voiceKey) + ". Open: whenever the microphone hears you.";
        m.hint = hint.c_str();
        m.get = [] { return std::string(g_cfg.voiceOpen ? "open" : "ptt"); };
        m.set = [](const std::string& v) { g_cfg.voiceOpen = v == "open"; };
        o.push_back(m);
    }
    o.push_back(number("voice_volume", "Voice", "Voice volume", "How loud the others are.", &g_cfg.voiceVolume,
                       numbers({0, 0.25f, 0.5f, 0.75f, 1, 1.25f, 1.5f, 2}, percent)));
    o.push_back(number("mic_gain", "Voice", "Microphone gain", "How loud you are to the others.", &g_cfg.micGain,
                       numbers({0.5f, 0.75f, 1, 1.5f, 2, 3}, percent)));
    voiceRows(o);
    debugRows(o);
    return o;
}

// The choice a value is: the same one, else the nearest number.
int indexOf(const Opt& o, const std::string& v) {
    for (size_t i = 0; i < o.choices.size(); ++i)
        if (o.choices[i].value == v) return static_cast<int>(i);
    if (!o.level) return 0;
    double x = std::atof(v.c_str()), best = 1e30;
    int at = 0;
    for (size_t i = 0; i < o.choices.size(); ++i) {
        double d = std::fabs(std::atof(o.choices[i].value.c_str()) - x);
        if (d < best) { best = d; at = static_cast<int>(i); }
    }
    return at;
}

// ---- vimp.ini ------------------------------------------------------------------------------------------
std::string iniPath() { return g_dir + "vimp.ini"; }
FILETIME g_seen{};                       // the file's time when we last read or wrote it
std::map<std::string, std::string> g_ini;  // what vimp.ini said for each row's key then
uint64_t g_lastCheck = 0;

bool fileTime(FILETIME& t) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExA(iniPath().c_str(), GetFileExInfoStandard, &d)) return false;
    t = d.ftLastWriteTime;
    return true;
}

// The file's own value (no VIMP_* here: this is what someone wrote in it); "" when the key is not there.
std::string fromFile(const char* key) {
    char buf[256];
    GetPrivateProfileStringA("vimp", key, "", buf, sizeof buf, iniPath().c_str());
    return buf;
}

void readAll() {
    fileTime(g_seen);
    for (auto& o : opts())
        if (!o.transient) g_ini[o.key] = fromFile(o.key);
}

Opt restartRow(const char* key, const char* group, const char* label, const char* hint, const char* def, std::vector<Choice> choices,
               bool toggle) {
    Opt o{key, group, label, hint, std::move(choices), toggle, false};
    std::string k = key, d = def;
    o.get = [k, d] {
        auto it = g_ini.find(k);
        return it == g_ini.end() || it->second.empty() ? d : it->second;
    };
    o.set = [](const std::string&) {};  // written by change(); read when the game starts
    o.restart = true;
    o.page = 1;
    return o;
}

// Sets key=value in the [vimp] section, keeping every other line (comments, order, and UTF-8 names as they are:
// WritePrivateProfileString would rewrite the file in the ANSI code page).
bool setKey(const std::string& path, const char* key, const std::string& value) {
    std::string text;
    if (FILE* f = _fsopen(path.c_str(), "rb", _SH_DENYNO)) {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
        fclose(f);
    }
    std::vector<std::string> lines;
    for (size_t at = 0; at <= text.size();) {
        size_t nl = text.find('\n', at);
        std::string l = text.substr(at, nl == std::string::npos ? std::string::npos : nl - at);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        lines.push_back(l);
        if (nl == std::string::npos) break;
        at = nl + 1;
    }
    while (!lines.empty() && lines.back().empty()) lines.pop_back();
    auto trim = [](std::string s) {
        size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    auto lower = [](std::string s) {
        for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    std::string line = std::string(key) + "=" + value;
    int start = -1, end = static_cast<int>(lines.size());
    for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
        std::string t = trim(lines[i]);
        if (t.size() > 1 && t.front() == '[' && t.back() == ']') {
            if (start >= 0) { end = i; break; }
            if (lower(trim(t.substr(1, t.size() - 2))) == "vimp") start = i + 1;
        }
    }
    if (start < 0) {
        if (!lines.empty()) lines.push_back("");
        lines.push_back("[vimp]");
        lines.push_back(line);
    } else {
        int found = -1;
        for (int i = start; i < end; ++i) {
            std::string t = trim(lines[i]);
            if (t.empty() || t[0] == ';' || t[0] == '#') continue;
            size_t eq = t.find('=');
            if (eq != std::string::npos && lower(trim(t.substr(0, eq))) == lower(key)) { found = i; break; }
        }
        if (found >= 0) lines[found] = line;
        else {
            int at = end;
            while (at > start && trim(lines[at - 1]).empty()) --at;
            lines.insert(lines.begin() + at, line);
        }
    }
    std::string out;
    for (auto& l : lines) out += l + "\r\n";
    FILE* f = _fsopen(path.c_str(), "wb", _SH_DENYWR);
    if (!f) return false;
    bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

void write(const Opt& o, const std::string& v) {
    if (!setKey(iniPath(), o.key, v)) logf("settings: cannot write %s", iniPath().c_str());
    g_ini[o.key] = v;
    fileTime(g_seen);
}

std::string g_status;
uint64_t g_statusAt = 0;

// Once a second: if someone else changed vimp.ini, apply the keys that changed.
void watch(uint64_t now) {
    if (now - g_lastCheck < 1000) return;
    g_lastCheck = now;
    FILETIME t;
    if (!fileTime(t) || CompareFileTime(&t, &g_seen) == 0) return;
    g_seen = t;
    std::string changed;
    for (auto& o : opts()) {
        if (o.transient) continue;
        std::string v = fromFile(o.key);
        if (v == g_ini[o.key]) continue;
        g_ini[o.key] = v;
        if (o.restart || (v.empty() && !o.emptyIsValue) || v == o.get()) continue;
        o.set(v);
        if (o.apply) o.due = true;
        changed += std::string(changed.empty() ? "" : ", ") + o.key + "=" + v;
    }
    if (changed.empty()) return;
    logf("settings: vimp.ini changed: %s", changed.c_str());
    g_status = "Updated from vimp.ini";
    g_statusAt = now;
    ui::notice("Settings", "updated from the launcher", kit::kAqua);
}

// ---- the menu -------------------------------------------------------------------------------------------
bool g_open = false;
int g_page = 0;           // 0 settings, 1 debug and tests
int g_sels[2] = {0, 0};   // the chosen row of each page, an index into rows(page)
const char* kPageTitle[2] = {"SETTINGS", "DEBUG · TESTS"};

// The rows of a page, as indexes into opts().
std::vector<int> rows(int page) {
    std::vector<int> r;
    for (size_t i = 0; i < opts().size(); ++i)
        if (opts()[i].page == page) r.push_back(static_cast<int>(i));
    return r;
}
int g_menuKey = VK_F2;
uint64_t g_now = 0;

// The key that closed the menu: the game still gets no keys until it is released and a few frames more, or the
// game sees the end of an Esc and opens its own menu.
DWORD g_closingKey = 0;
int g_holdFrames = 0;

void close(DWORD key) {
    g_open = false;
    g_closingKey = key;
    g_voice.monitor = false;  // hearing yourself is a test: it ends with the menu
}

void change(int dir) {
    std::vector<int> r = rows(g_page);
    if (r.empty()) return;
    Opt& o = opts()[r[std::clamp(g_sels[g_page], 0, static_cast<int>(r.size()) - 1)]];
    if (o.button) {
        o.set(o.choices[0].value);
        logf("settings: %s", o.key);
        g_status = "Playing";
        g_statusAt = g_now;
        return;
    }
    if (o.meter) return;
    if (o.transient) {
        int n = static_cast<int>(o.choices.size());
        o.set(o.choices[(indexOf(o, o.get()) + dir + n) % n].value);
        return;
    }
    int n = static_cast<int>(o.choices.size());
    int i = (indexOf(o, o.get()) + dir + n) % n;
    o.set(o.choices[i].value);
    if (o.apply) o.due = true;
    write(o, o.choices[i].value);
    logf("settings: %s=%s%s", o.key, o.choices[i].value.c_str(), o.restart ? " (read when the game starts)" : "");
    g_status = o.restart ? "Saved: restart the game" : "Saved";
    g_statusAt = g_now;
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (isUp) {
        if (g_closingKey && key == g_closingKey) { g_closingKey = 0; g_holdFrames = 10; }
        return;
    }
    if (g_closingKey) return;
    if (!g_open) {
        if (static_cast<int>(key) == g_menuKey && !wasDown && !ui::g_typing) {
            g_open = true;
            ui::g_menuOpen = true;
            g_status.clear();
            for (auto& o : opts())
                if (o.refresh) o.refresh(o);
        }
        return;
    }
    int n = static_cast<int>(rows(g_page).size());
    int& sel = g_sels[g_page];
    if ((static_cast<int>(key) == g_menuKey && !wasDown) || key == VK_ESCAPE || key == VK_GAMEPAD_B) close(key);
    else if (key == VK_TAB || key == VK_NEXT || key == VK_PRIOR || key == VK_GAMEPAD_LEFT_SHOULDER || key == VK_GAMEPAD_RIGHT_SHOULDER) {
        g_page = 1 - g_page;
        g_status.clear();
    } else if (n == 0) return;
    else if (key == VK_UP || key == VK_GAMEPAD_DPAD_UP) sel = (sel + n - 1) % n;
    else if (key == VK_DOWN || key == VK_GAMEPAD_DPAD_DOWN) sel = (sel + 1) % n;
    else if (key == VK_LEFT || key == VK_GAMEPAD_DPAD_LEFT) change(-1);
    else if (key == VK_RIGHT || key == VK_GAMEPAD_DPAD_RIGHT || key == VK_RETURN || key == VK_SPACE || key == VK_GAMEPAD_A) change(1);
}

void load() {
    std::string k = iniString("menu_key", "F2");
    int fnum = (k.size() > 1 && (k[0] == 'F' || k[0] == 'f')) ? std::atoi(k.c_str() + 1) : 0;
    if (fnum >= 1 && fnum <= 24) g_menuKey = VK_F1 + fnum - 1;
    else if (k.size() == 1 && std::isalnum(static_cast<unsigned char>(k[0]))) g_menuKey = std::toupper(static_cast<unsigned char>(k[0]));
    readAll();
    keyboardHandlerRegister(onKey);
    logf("settings: menu on %s, %zu rows, watching %s", keyName(g_menuKey).c_str(), opts().size(), iniPath().c_str());
}

// Every frame, after ui::draw (which starts the kit's frame).
void frame(uint64_t now) {
    static bool loaded = false;
    if (!loaded) { load(); loaded = true; }
    g_now = now;
    watch(now);
    for (auto& o : opts())  // what a change needs done in the game, here on its thread
        if (o.due) {
            o.due = false;
            o.apply();
        }
    if (!g_open) {
        if (g_closingKey || g_holdFrames > 0) {
            blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
            // Missed the release (the window lost focus): let go once the key is up.
            if (g_closingKey && !(GetAsyncKeyState(static_cast<int>(g_closingKey)) & 0x8000) && g_closingKey < 0xC0) { g_closingKey = 0; g_holdFrames = 10; }
            if (!g_closingKey && --g_holdFrames <= 0) ui::g_menuOpen = false;
        }
        return;
    }
    blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
    kit::MenuView v;
    v.keyName = keyName(g_menuKey);
    v.title = kPageTitle[g_page];
    v.pages = std::string("TAB ") + kPageTitle[1 - g_page];
    v.sel = g_sels[g_page];
    if (!g_status.empty() && now - g_statusAt < 2500) v.status = g_status;
    for (int at : rows(g_page)) {
        Opt& o = opts()[at];
        kit::MenuRow r;
        r.group = o.group;
        r.label = o.restart ? std::string(o.label) + " (restart)" : o.label;
        r.hint = o.hint;
        std::string cur = o.get();
        int i = indexOf(o, cur);
        r.value = o.choices[i].label;
        if (o.toggle) r.toggle = cur != "0";
        if (o.level && o.choices.size() > 1) r.level = static_cast<float>(i) / static_cast<float>(o.choices.size() - 1);
        if (o.meter) r.meter = o.meter();
        if (o.mark) r.mark = o.mark();
        r.button = o.button;
        v.rows.push_back(r);
    }
    kit::menu(v);
}

}  // namespace settings
