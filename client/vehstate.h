// A vehicle's state as it goes between games (NODE_VEHSTATE, docs/PROTOCOL.md): its parts, whether it burns out
// and its preset. No game here (wire_test.cpp checks it); the game side is vehsync.h.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace vehstate {

// The next free node (anim.h has 6 and 7). A client or a server that does not know it ignores or passes it on.
constexpr uint8_t NODE_VEHSTATE = 8;
constexpr size_t kSize = 11;

// parts: [doors fully open, doors broken off, tyres burst, windows gone, body health x 250, engine health x 250];
// bit = door, wheel or window index.
enum : int { kDoorsOpen = 0, kDoorsBroken = 1, kTyres = 2, kWindows = 3, kBody = 4, kEngine = 5, kParts = 6 };
constexpr uint8_t kBurnout = 1;  // flags

struct State {
    uint8_t parts[kParts] = {0, 0, 0, 0, 250, 250};  // an undamaged vehicle with everything shut
    uint8_t flags = 0;
    uint32_t preset = 0;  // variant, paint and fitted parts in one hash (0: not known)
    bool operator==(const State& o) const {
        return std::memcmp(parts, o.parts, sizeof parts) == 0 && flags == o.flags && preset == o.preset;
    }
    bool operator!=(const State& o) const { return !(*this == o); }
};

// 6 bytes of parts, 1 of flags, the preset (u32, little-endian).
inline std::vector<uint8_t> data(const State& s) {
    std::vector<uint8_t> d(s.parts, s.parts + kParts);
    d.push_back(s.flags);
    for (int i = 0; i < 4; ++i) d.push_back(static_cast<uint8_t>(s.preset >> (8 * i)));
    return d;
}

// Longer data (a later version's) is read as far as it is known.
inline bool read(const std::vector<uint8_t>& d, State& s) {
    if (d.size() < kSize) return false;
    std::memcpy(s.parts, d.data(), kParts);
    s.flags = d[kParts];
    s.preset = 0;
    for (int i = 0; i < 4; ++i) s.preset |= static_cast<uint32_t>(d[kParts + 1 + i]) << (8 * i);
    return true;
}

}  // namespace vehstate
