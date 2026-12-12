// A vehicle's state as it goes between games (NODE_VEHSTATE, docs/PROTOCOL.md): its parts, whether it burns out,
// its lights and its preset. No game here (wire_test.cpp checks it); the game side is vehsync.h.
//
// The six bytes of parts, what counts as a change and health 0..1 to 0..250 are from ReVIved-MP
// (https://github.com/ReVIvedMP/ReVIved-MP, commit 60ea182), client/src/game/dedicated.rs (VehNatives,
// veh_status_tick), GPL-3.0-or-later, Copyright (c) the ReVIvedMP contributors. Changed: written in C++, with the
// flags and the preset beside them, and the test for a repair.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace vehstate {

// The next free node (anim.h has 6 and 7). A client or a server that does not know it ignores or passes it on.
constexpr uint8_t NODE_VEHSTATE = 8;
constexpr size_t kSize = 11, kSizePaint = 19;

// parts: [doors fully open, doors broken off, tyres burst, windows gone, body health x 250, engine health x 250];
// bit = door, wheel or window index.
enum : int { kDoorsOpen = 0, kDoorsBroken = 1, kTyres = 2, kWindows = 3, kBody = 4, kEngine = 5, kParts = 6 };
// flags. The two lights bits mean something only with kLightsKnown (the sender could read them); the siren and the
// indicators are reserved: neither sent nor applied yet.
constexpr uint8_t kBurnout = 1, kLights = 2, kHighBeams = 4, kSiren = 8, kIndicatorLeft = 16, kIndicatorRight = 32,
                  kLightsKnown = 64, kPaintKnown = 128;

struct State {
    uint8_t parts[kParts] = {0, 0, 0, 0, 250, 250};  // an undamaged vehicle with everything shut
    uint8_t flags = 0;
    uint32_t preset = 0;  // variant, paint and fitted parts in one hash (0: not known)
    uint32_t paintPri = 0, paintSec = 0;              // mod item hashes for PAINT1/PAINT2 (Kerosene vehcustom); 0 unknown
    bool operator==(const State& o) const {
        return std::memcmp(parts, o.parts, sizeof parts) == 0 && flags == o.flags && preset == o.preset &&
               paintPri == o.paintPri && paintSec == o.paintSec;
    }
    bool operator!=(const State& o) const { return !(*this == o); }
};

// 6 bytes of parts, 1 of flags, the preset (u32, little-endian).
inline std::vector<uint8_t> data(const State& s) {
    std::vector<uint8_t> d(s.parts, s.parts + kParts);
    uint8_t flags = s.flags;
    if (s.paintPri || s.paintSec) flags = static_cast<uint8_t>(flags | kPaintKnown);
    d.push_back(flags);
    for (int i = 0; i < 4; ++i) d.push_back(static_cast<uint8_t>(s.preset >> (8 * i)));
    if (flags & kPaintKnown) {
        for (int i = 0; i < 4; ++i) d.push_back(static_cast<uint8_t>(s.paintPri >> (8 * i)));
        for (int i = 0; i < 4; ++i) d.push_back(static_cast<uint8_t>(s.paintSec >> (8 * i)));
    }
    return d;
}

// Longer data (a later version's) is read as far as it is known.
inline bool read(const std::vector<uint8_t>& d, State& s) {
    if (d.size() < kSize) return false;
    std::memcpy(s.parts, d.data(), kParts);
    s.flags = d[kParts];
    s.preset = 0;
    for (int i = 0; i < 4; ++i) s.preset |= static_cast<uint32_t>(d[kParts + 1 + i]) << (8 * i);
    s.paintPri = s.paintSec = 0;
    if ((s.flags & kPaintKnown) && d.size() >= kSizePaint) {
        for (int i = 0; i < 4; ++i) s.paintPri |= static_cast<uint32_t>(d[kParts + 5 + i]) << (8 * i);
        for (int i = 0; i < 4; ++i) s.paintSec |= static_cast<uint32_t>(d[kParts + 9 + i]) << (8 * i);
    }
    return true;
}

// Nothing broken, nothing open, nothing burning out.
inline bool intact(const State& s) { return std::memcmp(s.parts, State{}.parts, kParts) == 0 && !(s.flags & kBurnout); }

// Worth sending: health wobbles by a point or two, so a change under 8 (of 250) of it alone is not.
inline bool differs(const State& a, const State& b) {
    auto far8 = [](uint8_t x, uint8_t y) { return x > y ? x - y >= 8 : y - x >= 8; };
    return std::memcmp(a.parts, b.parts, kBody) != 0 || far8(a.parts[kBody], b.parts[kBody]) ||
           far8(a.parts[kEngine], b.parts[kEngine]) || a.flags != b.flags || a.preset != b.preset || a.paintPri != b.paintPri ||
           a.paintSec != b.paintSec;
}

// A copy that has `have` cannot get to `want` part by part: something broken there is whole again here (a repair),
// and only the game's own repair puts a part back. Bits both have (parts a model lacks read as gone) do not count.
inline bool needsRepair(const uint8_t (&have)[kParts], const uint8_t (&want)[kParts]) {
    for (int i : {kDoorsBroken, kTyres, kWindows})
        if (have[i] & ~want[i]) return true;
    return want[kBody] == 250 && want[kEngine] == 250 && (have[kBody] <= 242 || have[kEngine] <= 242);
}

// Health 0..1, as this build's natives have it, to 0..250 and back.
inline uint8_t health(float v) {
    if (!(v >= 0.f)) return v < 0.f ? 0 : 250;  // not a number: taken as whole
    return static_cast<uint8_t>(v >= 1.f ? 250 : v * 250.f + 0.5f);
}

}  // namespace vehstate
