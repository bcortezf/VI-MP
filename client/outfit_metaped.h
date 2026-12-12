// MetaPed inventory dress for remote copies (Kerosene metaped.cpp, MIT, ACDevkit/Kerosene — adapted for VI:MP).
// Used when outfit_mode=metaped or auto after a partial pool dress. Not a network module.
#pragma once

namespace ometa {

constexpr uint64_t kResolveRva = 0x0526E340, kMetaRva = 0x00FE83B0;
constexpr uint64_t kNewInvRva = 0x01AD8D40, kAttachRva = 0x01AD8A60, kFillRva = 0x02772770, kBuildRva = 0x027993D0,
                   kBuiltRva = 0x0384FD20, kCopy20Rva = 0x02FA9450, kFailedRva = 0x02799220, kCopy4Rva = 0x013B41F0,
                   kNopRva = 0x00004380, kPedPoolRva = 0x0ABB6918;

const GameFn kResolveFn = {0x0526E340, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8}, "metaped resolve"};
const GameFn kNewInvFn = {0x01AD8D40, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE}, "metaped new inv"};
const GameFn kAttachFn = {0x01AD8A60, {0x41, 0xB0, 0x02, 0xE9, 0xA8, 0x03, 0x00, 0x00}, "metaped attach"};
const GameFn kFillFn = {0x02772770, {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xA8},
                          "metaped fill"};
const GameFn kBuildFn = {0x027993D0, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0x89, 0xCE},
                         "metaped build"};
const GameFn kBuiltFn = {0x0384FD20,
                         {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x44, 0x8B, 0x01, 0x49, 0x81, 0xF8, 0xFF, 0xFF, 0x01, 0x00},
                         "metaped built"};
const GameFn kCopy20Fn = {0x02FA9450, {0x48, 0x85, 0xC9, 0x74, 0x0E, 0x8B, 0x02, 0x89, 0x01}, "metaped copy20"};
const GameFn kFailedFn = {0x02799220, {0x8B, 0x09, 0xE9, 0x99, 0x92, 0xFD, 0xFF}, "metaped failed"};
const GameFn kCopy4Fn = {0x013B41F0, {0x48, 0x85, 0xC9, 0x74, 0x04, 0x8B, 0x02, 0x89, 0x01, 0xC3}, "metaped copy4"};

constexpr uint32_t kEcsOff = 0x9C;

struct Delegate {
    const void* ctx;
    uint64_t invoke, copy, destroy;
};
#pragma pack(push, 4)
struct BuiltCtx {
    uint32_t pedHandle, inv;
    uint8_t flag, pad[3];
    uint32_t ref[2];
};
#pragma pack(pop)

int g_on = -1;
uintptr_t g_base = 0;

using ResolveFn = uint64_t(__fastcall*)(const void*);
using MetaFn = uint64_t(__fastcall*)(uint32_t);
using NewInvFn = uint64_t(__fastcall*)(uint32_t*, uint8_t*, uint8_t);
using AttachFn = uint8_t(__fastcall*)(uint64_t, uint32_t);
using FillFn = uint64_t(__fastcall*)(uint32_t, uint64_t, const uint32_t*, uint64_t, uint64_t, uint32_t);
using BuildFn = uint8_t(__fastcall*)(uint32_t, uint8_t, const Delegate*, const Delegate*);

bool ready() {
    if (g_on >= 0) return g_on == 1;
    g_on = 0;
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_base) {
        logf("outfit metaped: off: no game image");
        return false;
    }
    for (const GameFn* f : {&kResolveFn, &kNewInvFn, &kAttachFn, &kFillFn, &kBuildFn, &kBuiltFn, &kCopy20Fn, &kFailedFn, &kCopy4Fn})
        if (!headMatches(g_base, *f)) {
            logf("outfit metaped: off: the %s at +0x%X is not what the dump has", f->what, f->rva);
            return false;
    }
    g_on = 1;
    logf("outfit metaped: on (the game's look-inventory dress path matches the dump)");
    return true;
}

uint64_t resolvePed(Ped p) {
    alignas(16) uint64_t ref[2] = {p.a, p.b};
    __try {
        return reinterpret_cast<ResolveFn>(g_base + kResolveRva)(ref);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int dressAt(uint64_t ped, const uint32_t* refs, uint32_t count, int* step) {
    __try {
        *step = 0;
        const uint64_t pool = *reinterpret_cast<const uint64_t*>(g_base + kPedPoolRva);
        if (!pool) return 0;
        const uint64_t base = *reinterpret_cast<const uint64_t*>(pool);
        const uint32_t size = *reinterpret_cast<const uint32_t*>(pool + 8);
        const uint64_t flags = *reinterpret_cast<const uint64_t*>(pool + 0x28);
        if (!base || !size || !flags || ped < base) return 0;
        const uint32_t idx = uint32_t((ped - base) / size) & 0x1FFFF;
        const uint32_t handle = (*reinterpret_cast<const uint32_t*>(flags + uint64_t(idx) * 4) & 0xFFFE0000u) | idx;
        *step = 1;
        uint32_t inv = 0xFFFFFFFFu;
        uint8_t created = 0;
        reinterpret_cast<NewInvFn>(g_base + kNewInvRva)(&inv, &created, 2);
        if ((inv & 0xFFFF) == 0xFFFF) return 0;
        *step = 2;
        if (!reinterpret_cast<AttachFn>(g_base + kAttachRva)(ped, inv)) return 0;
        *step = 3;
        if (!count)
            reinterpret_cast<FillFn>(g_base + kFillRva)(inv, ped, nullptr, 0, 0, 0);
        for (uint32_t i = 0; i < count; ++i) reinterpret_cast<FillFn>(g_base + kFillRva)(inv, ped, refs + 2 * i, 0, 0, 0);
        *step = 4;
        BuiltCtx built{handle, inv, 0, {0, 0, 0}, {0u, 0u}};
        const uint32_t failedCtx = inv;
        const Delegate onBuilt{&built, g_base + kBuiltRva, g_base + kCopy20Rva, g_base + kNopRva};
        const Delegate onFailed{&failedCtx, g_base + kFailedRva, g_base + kCopy4Rva, g_base + kNopRva};
        if (!reinterpret_cast<BuildFn>(g_base + kBuildRva)(inv, 1, &onBuilt, &onFailed)) return 0;
        *step = 5;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// Dress `p` from item hashes (style 0 each), the same path Kerosene uses for NPC / wardrobe looks.
bool dressPed(Ped p, const outfit::List& items, const char** why) {
    static const char* kStep[] = {"no ped slot", "no look inventory", "inventory not tied to ped", "fill", "build not started", "started"};
    if (!ready()) {
        if (why) *why = "metaped path off";
        return false;
    }
    if (!p.valid()) {
        if (why) *why = "no ped";
        return false;
    }
    const uint64_t ped = resolvePed(p);
    if (!ped) {
        if (why) *why = "could not resolve ped";
        return false;
    }
    std::vector<uint32_t> refs;
    for (const outfit::Item& it : items) {
        refs.push_back(it.hash);
        refs.push_back(0u);
    }
    int step = 0;
    const int r = dressAt(ped, refs.empty() ? nullptr : refs.data(), uint32_t(items.size()), &step);
    if (r < 0) {
        if (why) *why = "dress faulted";
        logf("outfit metaped: dress fault at step %d", step);
        g_on = 0;
        return false;
    }
    if (r == 0) {
        if (why) *why = kStep[step < 6 ? step : 5];
        return false;
    }
    return true;
}

}  // namespace ometa