// One controller per game, for two games on one PC (pad= in vimp.ini). Each game polls the XInput slots whatever
// window has the focus, so with two games both read every pad. larp.exe imports XInputGetState and XInputSetState
// by name, so the game's own import slots are pointed at filters that show it only the chosen pad (as the first),
// or none. pad= empty or all: nothing is changed. none: no pads. 1 to 4: only that controller.
//
// Ported from gecko-vimp (https://github.com/Geckomacabre/vimp, commit c4a47fe), crates/vimp-asi/src/pads.rs,
// GPL-3.0-or-later, Copyright (c) the vimp contributors. That file says it follows ReVIved-MP's A121 (DerpyLeader).
// Changed: written in C++; an import by ordinal from xinput1_x counts too (xinput.lib links that way); the import table is read under __try and checked against the image's size; the slots are
// put back if the DLL is unloaded; the filters count the game's calls, so the log can say whether it asks at all.
#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

namespace pads {

constexpr int kAll = -2, kNone = -1;  // 0..3: only that XInput slot

inline bool parse(const std::string& text, int& choice) {
    std::string s;
    for (char c : text)
        if (c != ' ' && c != '\t') s += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (s.empty() || s == "all" || s == "any") choice = kAll;
    else if (s == "none" || s == "0" || s == "off" || s == "mnk" || s == "keyboard") choice = kNone;
    else if (s.size() == 1 && s[0] >= '1' && s[0] <= '4') choice = s[0] - '1';
    else return false;
    return true;
}

// The real slot to ask for when the game asks for `slot` (-1: answer "not connected").
inline int route(int choice, DWORD slot) {
    if (choice == kAll) return static_cast<int>(slot);
    return choice >= 0 && slot == 0 ? choice : -1;
}

// Where the import of `func` from a DLL whose name starts with `dll` (any case) sits in the PE32+ module at `base`:
// its slot in the import address table, or null. With an ordinal, an import by that number counts too.
inline uintptr_t* importSlot(const uint8_t* base, const char* dll, const char* func, uint16_t ordinal = 0) {
    __try {
        auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
        auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return nullptr;
        const DWORD size = nt->OptionalHeader.SizeOfImage;
        const DWORD at = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
        if (!at || at >= size) return nullptr;
        for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + at); d->Name && d->Name < size; ++d) {
            if (_strnicmp(reinterpret_cast<const char*>(base + d->Name), dll, strlen(dll)) != 0) continue;
            const DWORD names = d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk;
            if (!names || names >= size || d->FirstThunk >= size) continue;
            auto* n = reinterpret_cast<const uint64_t*>(base + names);
            for (size_t i = 0; n[i]; ++i) {
                const bool by = n[i] >> 63 ? ordinal && (n[i] & 0xFFFF) == ordinal
                                           : n[i] < size && strcmp(reinterpret_cast<const char*>(base + n[i] + 2), func) == 0;
                if (by)
                    return reinterpret_cast<uintptr_t*>(const_cast<uint8_t*>(base) + d->FirstThunk + i * 8);
            }
        }
        return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

using XInputFn = DWORD(WINAPI*)(DWORD, void*);
struct Hook {
    const char* name;
    uint16_t ordinal;  // in xinput1_3 and xinput1_4
    XInputFn real;
    uintptr_t* slot;  // where we wrote
};
inline Hook g_get{"XInputGetState", 2, nullptr, nullptr}, g_set{"XInputSetState", 3, nullptr, nullptr};
inline std::atomic<int> g_choice{kAll};
inline std::atomic<unsigned> g_calls{0};

inline DWORD pass(XInputFn real, DWORD slot, void* data) {
    g_calls.fetch_add(1, std::memory_order_relaxed);
    const int to = route(g_choice.load(std::memory_order_relaxed), slot);
    if (to < 0 || !real) return ERROR_DEVICE_NOT_CONNECTED;
    return real(static_cast<DWORD>(to), data);
}
inline DWORD WINAPI getState(DWORD slot, void* state) { return pass(g_get.real, slot, state); }
inline DWORD WINAPI setState(DWORD slot, void* vibration) { return pass(g_set.real, slot, vibration); }

inline bool writeSlot(uintptr_t* slot, uintptr_t value) {
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old)) return false;
    *slot = value;
    VirtualProtect(slot, sizeof(*slot), old, &old);
    return true;
}

// Puts the game's own functions back (the DLL is going away).
inline void restore() {
    for (Hook* h : {&g_get, &g_set}) {
        if (h->slot) writeSlot(h->slot, reinterpret_cast<uintptr_t>(h->real));
        h->slot = nullptr;
    }
    g_choice = kAll;
}

// Points the module's XInput imports at the filters (kAll changes nothing). Returns what was done, for the log:
// "on (...)" or "off: ...".
inline std::string install(int choice, const uint8_t* base) {
    restore();
    if (choice == kAll) return "off: pad is empty or all: every controller, nothing changed";
    g_choice = choice;
    std::string done;
    const struct { Hook* h; XInputFn filter; } hooks[] = {{&g_get, getState}, {&g_set, setState}};
    for (const auto& x : hooks) {
        uintptr_t* slot = importSlot(base, "xinput", x.h->name);
        if (!slot) slot = importSlot(base, "xinput1_", x.h->name, x.h->ordinal);
        if (!slot) continue;
        x.h->real = reinterpret_cast<XInputFn>(*slot);  // before the slot points at the filter
        if (!writeSlot(slot, reinterpret_cast<uintptr_t>(x.filter))) continue;
        x.h->slot = slot;
        done += (done.empty() ? "" : ", ") + std::string(x.h->name);
    }
    if (!g_get.slot) {
        restore();
        return "off: the game's XInputGetState import was not found; every controller still works";
    }
    const std::string what = choice == kNone ? "no controllers" : "only controller " + std::to_string(choice + 1);
    return "on (" + what + "; filtered: " + done + ")";
}

inline unsigned calls() { return g_calls.load(std::memory_order_relaxed); }

}  // namespace pads
