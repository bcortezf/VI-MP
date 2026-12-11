// native_prompts.cpp: see native_prompts.h. Addresses are RVAs in game build 1.0.2.1 (1794606036); each one is
// checked against the game's bytes before anything is called.
#include "native_prompts.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace native_prompts {
namespace {

constexpr uint32_t kBuild = 1794606036u;
// VI:MP's prompt group id ("VIMP"): a value the game's own groups do not use.
constexpr uint32_t kGroup = 0x56494D50u;

// ---- the game's code we call, and what it must look like --------------------------------------------
struct Check {
    uintptr_t rva;
    const char* what;
    std::vector<uint8_t> bytes;
};
const Check kChecks[] = {
    // prompt handle -> prompt (the UiPrompt natives' own lookup)
    {0x29E8D30, "prompt lookup", {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x36, 0x38, 0xED, 0xFD, 0x48, 0x85, 0xC0, 0x74, 0x1B, 0x4C, 0x8B, 0x00, 0x48, 0x89, 0xC1, 0xBA, 0x17, 0xF0}},
    // the group descriptor's constructor, and the manager's "add a group for this frame"
    {0x223C1B0, "group descriptor", {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0x48, 0x89}},
    {0x223C3B0, "add group", {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38, 0x48, 0x89, 0xCB, 0x48, 0x81, 0xC1, 0xE0, 0x01}},
    // the game's string (16 bytes, short strings inline): make, free
    {0x1BD1F0, "string make", {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0xC5, 0xF8, 0x57, 0xC0, 0xC5, 0xF8, 0x11, 0x01, 0x48, 0x85, 0xD2}},
    {0x3C9020, "string free", {0x56, 0x48, 0x83, 0xEC, 0x20, 0x80, 0x79, 0x0F, 0x00, 0x48, 0x89, 0xCE, 0x78, 0x0D, 0x48, 0x8B, 0x0E, 0x48, 0x85, 0xC9, 0x74, 0x05, 0xE8, 0xF5}},
    // the manager's lock (taken around its lists), and its release
    // (only up to its gs:[0x58] read: larp replaces that one with a call)
    {0x4B40, "lock", {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x69, 0x1C, 0x48, 0x8B, 0x19}},
    {0x4D9DAB0, "unlock", {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x44, 0x8D, 0x48, 0xFF, 0x48, 0x89}},
    // SET_TEXT's body: prompt +0xB50 is its text, +0x124 |= 2 marks it changed, then the rebuild below
    {0x508EC0, "set text", {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x48, 0x81, 0xC1, 0x50, 0x0B, 0x00, 0x00, 0xE8, 0xEC, 0x27, 0xDD, 0x01, 0x84, 0xC0, 0x74, 0x07, 0x80, 0x8E, 0x24, 0x01, 0x00, 0x00, 0x02, 0x48, 0x89, 0xF1, 0x31, 0xD2, 0x48, 0x83, 0xC4, 0x20, 0x5E, 0xE9, 0x52, 0x1D, 0x00, 0x00}},
    {0x50AC40, "prompt rebuild", {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8D, 0x99, 0xB0, 0x0B, 0x00, 0x00, 0x48, 0x89, 0xCE, 0x48, 0x89, 0xD7, 0x48, 0x89, 0xD9, 0xE8}},
    // the game's own "set a prompt's group": prompt +0xC48
    {0x22D60E0, "prompt group", {0x89, 0x91, 0x48, 0x0C, 0x00, 0x00, 0xC3}},
    // where the game reads the manager (mov rcx, [rip -> 0x9E25800]) and the local player (mov rax, [rip -> 0xAB56E38])
    {0x504F61, "manager", {0x48, 0x8B, 0x0D, 0x98, 0x08, 0x92, 0x09}},
    {0x5389130, "local player", {0x48, 0x8B, 0x05, 0x01, 0xDD, 0x7C, 0x05, 0xC3}},
};
constexpr uintptr_t kManager = 0x9E25800, kLocalPlayer = 0xAB56E38;

// Prompt fields (NATIVO.md).
constexpr uintptr_t kText = 0xB50, kTextHash = 0xB60, kUiState = 0xBD8, kGroupId = 0xC48, kAttrs = 0xC0,
                    kVisible = 0x124, kTypes = 0xC60;
// Manager fields: the registered prompts (+0x118, count u16 +0x120), the pending ones (+0x128, +0x130), its lock.
constexpr uintptr_t kActive = 0x118, kActiveN = 0x120, kPending = 0x128, kPendingN = 0x130, kMgrLock = 0x1E0;

using Lookup = uint8_t* (*)(int);
using Build = void* (*)(void* desc, void* title, void* src, uint32_t id, int* mode, void* owner, int, float);
using AddGroup = void (*)(void* mgr, void* desc);
using StrMake = void* (*)(void* s, const char* text, int len);
using StrFree = void (*)(void* s);
using LockFn = void (*)(void* lock);
using Rebuild = void (*)(void* prompt, int);

uintptr_t g_base = 0;
bool g_ready = false, g_debug = false;
LogFn g_log = nullptr;

struct Tracked {
    std::string owner;
    uint64_t lastKey = ~0ull;  // the state last logged
    uint64_t lastLog = 0;
};
std::map<int, Tracked> g_tracked;
std::set<uint32_t> g_seenLabels;  // game prompts' labels already logged

void logf(const char* fmt, ...) {
    if (!g_log) return;
    char b[768];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    g_log(b);
}

template <class F>
F fn(uintptr_t rva) {
    return reinterpret_cast<F>(g_base + rva);
}

bool bytesMatch(uintptr_t rva, const uint8_t* want, size_t n) {
    __try {
        return memcmp(reinterpret_cast<const void*>(g_base + rva), want, n) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---- guarded calls (no C++ objects in these: __try) ------------------------------------------------
uint8_t* lookup(int prompt) {
    __try {
        return fn<Lookup>(0x29E8D30)(prompt);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool setGroup(uint8_t* p) {
    __try {
        *reinterpret_cast<uint32_t*>(p + kGroupId) = kGroup;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The group for this frame, as the game's systems add theirs (0x504AB0): a descriptor with our id, mode 2
// (kept even when no prompt is near), the local player as its owner and no title, handed to the manager.
bool addGroupRaw() {
    __try {
        void* mgr = *reinterpret_cast<void**>(g_base + kManager);
        void* owner = *reinterpret_cast<void**>(g_base + kLocalPlayer);
        if (!mgr || !owner) return false;
        alignas(16) uint8_t title[0x20] = {};
        alignas(16) uint8_t src[0x100] = {};
        alignas(16) uint8_t desc[0x140] = {};
        fn<StrMake>(0x1BD1F0)(title, nullptr, 0);
        int mode = 2;
        fn<Build>(0x223C1B0)(desc, title, src, kGroup, &mode, owner, 0, 0.0f);
        fn<AddGroup>(0x223C3B0)(mgr, desc);
        fn<StrFree>(0x3C9020)(desc + 0xE8);
        fn<StrFree>(0x3C9020)(title);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool setTextRaw(uint8_t* p, const char* utf8, int len, uint32_t hash) {
    __try {
        fn<StrFree>(0x3C9020)(p + kText);
        fn<StrMake>(0x1BD1F0)(p + kText, utf8, len);
        *reinterpret_cast<uint32_t*>(p + kTextHash) = hash;
        p[kVisible] |= 2;
        fn<Rebuild>(0x50AC40)(p, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The game's string at `s`: short ones inline (byte 15 has the top bit and the length), else a pointer and a u16 length.
bool readGameString(const uint8_t* s, char* out, size_t cap) {
    out[0] = 0;
    __try {
        uint8_t tag = s[15];
        const char* t;
        size_t n;
        if (tag & 0x80) {
            t = reinterpret_cast<const char*>(s);
            n = tag & 0x7F;
        } else {
            t = *reinterpret_cast<const char* const*>(s);
            n = *reinterpret_cast<const uint16_t*>(s + 8);
        }
        if (!t) return true;
        if (n >= cap) n = cap - 1;
        memcpy(out, t, n);
        out[n] = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = 0;
        return false;
    }
}

struct PromptState {
    uint32_t ui, group, types, textHash;
    uint64_t attrs;
    uint8_t visible;
    bool active, pending;
};

bool listHas(uint8_t* mgr, uintptr_t list, uintptr_t count, uint8_t* p) {
    uint8_t** items = *reinterpret_cast<uint8_t***>(mgr + list);
    uint16_t n = *reinterpret_cast<uint16_t*>(mgr + count);
    for (uint16_t i = 0; items && i < n; ++i)
        if (items[i] == p) return true;
    return false;
}

bool readState(uint8_t* p, PromptState& s) {
    uint8_t* mgr = nullptr;
    __try {
        s.ui = *reinterpret_cast<uint32_t*>(p + kUiState);
        s.group = *reinterpret_cast<uint32_t*>(p + kGroupId);
        s.types = *reinterpret_cast<uint32_t*>(p + kTypes);
        s.textHash = *reinterpret_cast<uint32_t*>(p + kTextHash);
        s.attrs = *reinterpret_cast<uint64_t*>(p + kAttrs);
        s.visible = p[kVisible];
        mgr = *reinterpret_cast<uint8_t**>(g_base + kManager);
        s.active = s.pending = false;
        if (mgr) {
            fn<LockFn>(0x4B40)(mgr + kMgrLock);
            s.active = listHas(mgr, kActive, kActiveN, p);
            s.pending = listHas(mgr, kPending, kPendingN, p);
            fn<LockFn>(0x4D9DAB0)(mgr + kMgrLock);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The game's registered prompts (up to `cap`), to log their labels.
int gamePrompts(uint8_t** out, int cap) {
    __try {
        uint8_t* mgr = *reinterpret_cast<uint8_t**>(g_base + kManager);
        if (!mgr) return 0;
        fn<LockFn>(0x4B40)(mgr + kMgrLock);
        uint8_t** items = *reinterpret_cast<uint8_t***>(mgr + kActive);
        int n = *reinterpret_cast<uint16_t*>(mgr + kActiveN);
        int k = 0;
        for (int i = 0; items && i < n && k < cap; ++i) out[k++] = items[i];
        fn<LockFn>(0x4D9DAB0)(mgr + kMgrLock);
        return k;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool readU32(const uint8_t* a, uint32_t& v) {
    __try {
        v = *reinterpret_cast<const uint32_t*>(a);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---- diagnostics ---------------------------------------------------------------------------------------
void logTracked(uint64_t now) {
    for (auto& [h, t] : g_tracked) {
        uint8_t* p = lookup(h);
        PromptState s{};
        char text[128] = "";
        if (!p || !readState(p, s)) continue;
        readGameString(p + kText, text, sizeof text);
        uint64_t key = (static_cast<uint64_t>(s.ui) << 32) ^ s.group ^ (static_cast<uint64_t>(s.active) << 62) ^
                       (static_cast<uint64_t>(s.pending) << 61) ^ (static_cast<uint64_t>(s.visible) << 40) ^ s.textHash;
        if (key == t.lastKey && now - t.lastLog < 10000) continue;
        t.lastKey = key;
        t.lastLog = now;
        logf("prompts: %d (%s) ui=%u%s group=0x%08X active=%d pending=%d enabled=%d visible=%d types=0x%X text=0x%08X \"%s\"", h,
             t.owner.c_str(), s.ui, s.ui == 0 ? " (drawn)" : "", s.group, s.active, s.pending, static_cast<int>(s.attrs & 1),
             s.visible & 1, s.types, s.textHash, text);
    }
}

void logGameLabels() {
    uint8_t* ps[64];
    int n = gamePrompts(ps, 64);
    for (int i = 0; i < n; ++i) {
        uint32_t hash = 0, group = 0;
        if (!readU32(ps[i] + kTextHash, hash) || !readU32(ps[i] + kGroupId, group) || !hash || group == kGroup) continue;
        if (!g_seenLabels.insert(hash).second) continue;
        char text[128];
        readGameString(ps[i] + kText, text, sizeof text);
        logf("prompts: game label 0x%08X \"%s\" (group 0x%08X)", hash, text, group);
    }
}

}  // namespace

bool init(uintptr_t gameBase, uint32_t build, LogFn log, bool debug) {
    g_log = log;
    g_debug = debug;
    g_base = gameBase;
    g_ready = false;
    if (!gameBase) return false;
    if (build != kBuild) {
        logf("prompts: game build %u is not %u: the scripts' prompts will not be shown", build, kBuild);
        return false;
    }
    for (const Check& c : kChecks) {
        if (!bytesMatch(c.rva, c.bytes.data(), c.bytes.size())) {
            logf("prompts: the game's %s (+0x%llX) is not as expected: the scripts' prompts will not be shown", c.what,
                 static_cast<unsigned long long>(c.rva));
            return false;
        }
    }
    g_ready = true;
    logf("prompts: ready (group 0x%08X%s)", kGroup, debug ? ", debug" : "");
    return true;
}

bool ready() { return g_ready; }

void track(int prompt, const std::string& owner) {
    if (!prompt) return;
    g_tracked[prompt].owner = owner;
    if (g_debug) logf("prompts: %d registered by %s%s", prompt, owner.c_str(), g_ready ? "" : " (off: not shown)");
}

void untrack(int prompt) { g_tracked.erase(prompt); }

std::vector<int> untrackOwner(const std::string& owner) {
    std::vector<int> out;
    for (auto it = g_tracked.begin(); it != g_tracked.end();) {
        if (it->second.owner == owner) {
            out.push_back(it->first);
            it = g_tracked.erase(it);
        } else {
            ++it;
        }
    }
    return out;
}

bool setText(int prompt, const char* utf8) {
    if (!g_ready || !utf8) return false;
    uint8_t* p = lookup(prompt);
    if (!p) return false;
    int len = static_cast<int>(strnlen(utf8, 1000));
    // A hash of our own for the text, so the field is never 0 (0 means "no text" to the game).
    uint32_t h = 2166136261u;
    for (int i = 0; i < len; ++i) h = (h ^ static_cast<uint8_t>(utf8[i])) * 16777619u;
    return setTextRaw(p, utf8, len, h | 1);
}

void tick() {
    if (!g_ready) return;
    uint64_t now = GetTickCount64();
    if (!g_tracked.empty()) {
        for (auto it = g_tracked.begin(); it != g_tracked.end();) {
            uint8_t* p = lookup(it->first);
            if (!p || !setGroup(p)) {
                if (g_debug) logf("prompts: %d (%s) is gone", it->first, it->second.owner.c_str());
                it = g_tracked.erase(it);
            } else {
                ++it;
            }
        }
        if (!g_tracked.empty() && !addGroupRaw()) {
            logf("prompts: adding the group failed: the scripts' prompts are off");
            g_ready = false;
            return;
        }
    }
    if (g_debug) {
        logTracked(now);
        static uint64_t lastScan = 0;
        if (now - lastScan > 500) {
            lastScan = now;
            logGameLabels();
        }
    }
}

}  // namespace native_prompts
