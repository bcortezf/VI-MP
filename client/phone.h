#pragma once
// The game's phone. Under larp it opens with the pad's d-pad up, which larp's controls.ini binds to the keys UP and
// T (dpad_up = UP, T). VI's control actions are the joaat of V's control names: the controls probe saw INPUT_PHONE
// (0x4CF871D0) go down with the phone (2026-12-10 19:57, UP arrow). With disable_phone=1 (the default):
// - phone_action=INPUT_PHONE: DISABLE_CONTROL_ACTION(0-2, INPUT_PHONE) every frame, whatever opens it (a key, the
//   pad). A name, 0x<hash> or a number; -1: none.
// - phone_key=T (a comma list: letters, digits, F1-F24, UP DOWN LEFT RIGHT; none): the game never sees those keys
//   held, with the chat open or not. The layer reads the keyboard with GetAsyncKeyState (larp: gameinput.rs); every
//   module of the game and the layer that imports it is pointed at keyfilter::hook below, which answers "up" for
//   those keys and asks the real one (ViceHook's hook included, so blockGameInput still works) for every other. Our
//   chat still gets them: ViceHook reads the keyboard through its own copy of the original. UP is not in the
//   default: it is also the menus' up.
// - disable_phone=2 also puts the phone away the moment our ped takes it out (IS_PED_RUNNING_MOBILE_PHONE_TASK), with
//   CLEAR_PED_SECONDARY_TASK: the phone is a secondary task in V, which leaves the main one alone. Untested.
// - "controls" in the chat: for 15 s, every control action the game sees go down (IS_CONTROL_JUST_PRESSED or
//   IS_CONTROL_PRESSED, groups 0-2, actions 0-511, and the joaat of some of V's control names) goes to the log and the
//   chat. VI's table has no IS_DISABLED_CONTROL_* natives. If none shows while our ped moved, the log says so.
// - The log says when our ped starts and stops the phone task, with the game's scripts at that moment.
// Every native here is guarded: their arguments come from GTAVI-Native-Database, not from a test.
#include <psapi.h>

namespace keyfilter {

using KeyFn = SHORT(WINAPI*)(int);
KeyFn g_real = nullptr;           // user32's GetAsyncKeyState (through ViceHook's hook, when it has one)
std::atomic<bool> g_hide[256];    // keys the game must not see
std::atomic<bool> g_any{false};
std::atomic<long> g_kept{0};      // times we answered "up" for it while it was down
std::vector<HMODULE> g_done;      // modules already pointed at hook
int g_entries = 0;
uint64_t g_nextLook = 0;
int g_looks = 0;

SHORT WINAPI hook(int vk) {
    SHORT r = g_real(vk);
    if (r && vk > 0 && vk < 256 && g_any.load(std::memory_order_relaxed) && g_hide[vk].load(std::memory_order_relaxed)) {
        g_kept.fetch_add(1, std::memory_order_relaxed);
        return 0;
    }
    return r;
}

// Points every import of GetAsyncKeyState in m at hook. Returns the entries changed.
int patch(HMODULE m) {
    __try {
        auto base = reinterpret_cast<uint8_t*>(m);
        auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
        auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
        auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!dir.VirtualAddress) return 0;
        int n = 0;
        for (auto d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
            for (auto t = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk); t->u1.Function; ++t) {
                if (t->u1.Function != reinterpret_cast<ULONG_PTR>(g_real)) continue;
                DWORD old = 0;
                if (!VirtualProtect(&t->u1.Function, sizeof(ULONG_PTR), PAGE_READWRITE, &old)) continue;
                t->u1.Function = reinterpret_cast<ULONG_PTR>(&hook);
                VirtualProtect(&t->u1.Function, sizeof(ULONG_PTR), old, &old);
                ++n;
            }
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// Looks at the process's modules: the layer and the game, not Windows' own, not ViceHook, not us.
void look() {
    if (!g_real) g_real = reinterpret_cast<KeyFn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetAsyncKeyState"));
    if (!g_real) return;
    HMODULE self = nullptr, vh = GetModuleHandleW(L"ViceHook.dll");
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&hook), &self);
    wchar_t win[MAX_PATH] = {};
    UINT wl = GetWindowsDirectoryW(win, MAX_PATH);
    HMODULE mods[1024];
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &bytes)) return;
    for (DWORD i = 0; i < bytes / sizeof(HMODULE); ++i) {
        HMODULE m = mods[i];
        if (m == self || m == vh) continue;
        if (std::find(g_done.begin(), g_done.end(), m) != g_done.end()) continue;
        g_done.push_back(m);
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(m, path, MAX_PATH);
        if (wl && _wcsnicmp(path, win, wl) == 0) continue;
        int n = patch(m);
        if (!n) continue;
        g_entries += n;
        const wchar_t* name = wcsrchr(path, L'\\');
        logf("phone: the game no longer sees phone_key: %d import(s) of GetAsyncKeyState in %s", n,
             kit::narrow(name ? name + 1 : path).c_str());
    }
}

// Every 2 s for the first minute (a layer may load more modules), then every 30 s.
void step(const std::vector<int>& keys, bool on, uint64_t now) {
    bool want[256] = {};
    if (on)
        for (int k : keys)
            if (k > 0 && k < 256) want[k] = true;
    for (int k = 0; k < 256; ++k) g_hide[k].store(want[k], std::memory_order_relaxed);
    g_any.store(on && !keys.empty(), std::memory_order_relaxed);
    int vk = on && !keys.empty();
    if (!vk || now < g_nextLook) return;
    g_nextLook = now + (++g_looks < 30 ? 2000 : 30000);
    look();
    if (g_looks == 30 && !g_entries)
        logf("phone: no module of the game imports GetAsyncKeyState: phone_key cannot keep the key from it");
}

}  // namespace keyfilter

namespace phone {

constexpr int kActions = 512;  // actions probed per group (V has about 360)
constexpr int kGroups = 3;
uint64_t g_probeUntil = 0;
bool g_said = false, g_inTask = false, g_broken = false, g_probeMoved = false, g_putBroken = false;
int g_probeSeen = 0;
bool g_held[kGroups][kActions] = {};
uint64_t g_lastTaskCheck = 0, g_lastPut = 0;
int64_t g_lastSaidAction = -2;
int g_lastSaidKey = -1;
long g_keptSaid = 0;

uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        h += static_cast<uint8_t>(std::tolower(static_cast<unsigned char>(*s)));
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}
const char* kNames[] = {"INPUT_PHONE", "INPUT_CELLPHONE_UP", "INPUT_CELLPHONE_SELECT", "INPUT_CELLPHONE_CANCEL",
                        "INPUT_MOVE_UP_ONLY", "INPUT_MOVE_UD", "INPUT_SPRINT", "INPUT_JUMP", "INPUT_ENTER",
                        "INPUT_FRONTEND_UP", "INPUT_FRONTEND_ACCEPT", "INPUT_VEH_ACCELERATE"};
constexpr int kNameCount = sizeof kNames / sizeof kNames[0];
bool g_nameHeld[kGroups][kNameCount] = {};

bool command(const std::string& line) {
    if (line != "controls" && line != "/controls") return false;
    g_probeUntil = nowMs() + 15000;
    g_probeSeen = 0;
    g_probeMoved = false;
    std::memset(g_held, 0, sizeof g_held);
    std::memset(g_nameHeld, 0, sizeof g_nameHeld);
    logf("controls: listening for 15 s (IS_CONTROL_JUST_PRESSED and IS_CONTROL_PRESSED, groups 0-2, actions 0-%d and "
         "%d of V's names)", kActions - 1, kNameCount);
    kit::chatLine("controls", "15 s: walk a few steps, then open the phone; the numbers go to " + g_logName, kit::kSun);
    return true;
}

bool guardedControl(int group, uint32_t action, bool& just, bool& held) {
    __try {
        just = PAD::IS_CONTROL_JUST_PRESSED(group, static_cast<Hash>(action)) != 0;
        held = PAD::IS_CONTROL_PRESSED(group, static_cast<Hash>(action)) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedDisable(uint32_t action) {
    __try {
        for (int group = 0; group < 3; ++group) PAD::DISABLE_CONTROL_ACTION(group, static_cast<Hash>(action), TRUE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedPhoneTask(Ped me, bool& out) {
    __try {
        out = PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(me, FALSE) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedPutAway(Ped me) {
    __try {
        TASK::CLEAR_PED_SECONDARY_TASK(me);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedSpeed(Ped me, float& out) {
    __try {
        out = ENTITY::GET_ENTITY_SPEED(me);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void saw(const char* how, int group, const char* what) {
    ++g_probeSeen;
    logf("controls: group %d action %s %s", group, what, how);
    char b[96];
    snprintf(b, sizeof b, "group %d action %s %s", group, what, how);
    kit::chatLine("controls", b, kit::kSun);
}

void probe(Ped me, uint64_t now) {
    if (g_probeUntil && now < g_probeUntil) {
        float speed = 0;
        if (me.valid() && guardedSpeed(me, speed) && speed > 1.0f) g_probeMoved = true;
        for (int group = 0; group < kGroups && g_probeUntil; ++group) {
            for (int a = 0; a < kActions; ++a) {
                bool just = false, held = false;
                if (!guardedControl(group, a, just, held)) {
                    logf("controls: IS_CONTROL_JUST_PRESSED / IS_CONTROL_PRESSED failed (group %d action %d); stopped", group, a);
                    g_probeUntil = 0;
                    break;
                }
                char what[16];
                snprintf(what, sizeof what, "%d", a);
                if (just) saw("just pressed", group, what);
                else if (held && !g_held[group][a]) saw("pressed (held)", group, what);
                g_held[group][a] = held;
            }
            for (int i = 0; i < kNameCount && g_probeUntil; ++i) {
                bool just = false, held = false;
                if (!guardedControl(group, joaat(kNames[i]), just, held)) continue;
                char what[48];
                snprintf(what, sizeof what, "%s (0x%08X)", kNames[i], joaat(kNames[i]));
                if (just) saw("just pressed", group, what);
                else if (held && !g_nameHeld[group][i]) saw("pressed (held)", group, what);
                g_nameHeld[group][i] = held;
            }
        }
    } else if (g_probeUntil) {
        g_probeUntil = 0;
        if (g_probeSeen) logf("controls: done, %d action(s) seen", g_probeSeen);
        else if (g_probeMoved)
            logf("controls: done; NO action seen in 15 s, not even while our ped moved: these natives do not see the "
                 "game's input from here (phone_action cannot be found this way)");
        else logf("controls: done; no action seen, and our ped did not move (walk next time, to tell)");
    }
}

void step(Ped me, uint64_t now) {
    keyfilter::step(g_phoneKeys, g_phoneOff, now);
    int keysNow = g_phoneOff ? static_cast<int>(g_phoneKeys.size()) : 0;
    if (keysNow != g_lastSaidKey) {
        std::string names;
        char one[8];
        for (int k : g_phoneKeys) {
            snprintf(one, sizeof one, "%s0x%02X", names.empty() ? "" : " ", k);
            names += one;
        }
        if (keysNow) logf("phone: keys kept from the game (phone_key): %s", names.c_str());
        else if (g_lastSaidKey > 0) logf("phone: phone_key reaches the game again (disable_phone=0)");
        g_lastSaidKey = keysNow;
    }
    long kept = keyfilter::g_kept.load(std::memory_order_relaxed);
    if (kept && kept / 200 != g_keptSaid / 200) logf("phone: the game asked for a phone_key while down %ld times", kept);
    g_keptSaid = kept;
    if (g_broken) return;
    probe(me, now);
    if (g_phoneOff && g_phoneActionOn) {
        if (!guardedDisable(g_phoneAction)) {
            logf("phone: DISABLE_CONTROL_ACTION failed; phone_action is left alone");
            g_phoneActionOn = false;
        } else if (g_lastSaidAction != static_cast<int64_t>(g_phoneAction)) {
            logf("phone: action 0x%08X disabled every frame (phone_action)", g_phoneAction);
            g_lastSaidAction = g_phoneAction;
        }
    } else if (!g_phoneOff && g_lastSaidAction != -1) {
        logf("phone: not disabled (disable_phone=0)");
        g_lastSaidAction = -1;
    } else if (g_phoneOff && !g_said && g_phoneKeys.empty() && !g_phoneActionOn) {
        logf("phone: disable_phone=1 but neither phone_key nor phone_action is set: nothing disabled");
        g_said = true;
    }
    if (me.valid() && now - g_lastTaskCheck >= (g_phoneOff && g_phonePutAway ? 100u : 250u)) {
        g_lastTaskCheck = now;
        bool in = false;
        if (!guardedPhoneTask(me, in)) {
            logf("phone: IS_PED_RUNNING_MOBILE_PHONE_TASK failed; no longer watched");
            g_lastTaskCheck = ~0ull >> 1;
            return;
        }
        if (in != g_inTask) {
            g_inTask = in;
            std::string list;
            char one[24];
            for (auto& [id, h] : freeroam::g.threads) {
                snprintf(one, sizeof one, "%s%08X:%d", list.empty() ? "" : " ", h, id);
                list += one;
            }
            logf("phone: our ped %s the phone (scripts now: %s)", in ? "took out" : "put away", list.empty() ? "-" : list.c_str());
        }
        // disable_phone=2: put it away, at most every half second (the task may take a moment to end).
        if (in && g_phoneOff && g_phonePutAway && !g_putBroken && now - g_lastPut >= 500) {
            g_lastPut = now;
            if (!guardedPutAway(me)) {
                logf("phone: CLEAR_PED_SECONDARY_TASK failed; the phone is no longer put away");
                g_putBroken = true;
            } else {
                logf("phone: put away by VI:MP (CLEAR_PED_SECONDARY_TASK, disable_phone=2)");
            }
        }
    }
}

}  // namespace phone
