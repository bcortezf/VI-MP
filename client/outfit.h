// What a player wears, between games (NODE_OUTFIT, docs/PROTOCOL.md), and the steps of dressing a copy in it.
// No game here (outfit_test.exe checks it; wire_test.exe sends it through a server); the game side is outfitsync.h.
//
// The list (item hash and variant pairs, as the game's outfit holds them, at most 64), the steps of dressing a copy
// (create an outfit, fill it, request it, wait for it to load for up to 10 s, apply it, keep it 8 s, release it) and
// reading the list again after are from ReVIved-MP (https://github.com/ReVIvedMP/ReVIved-MP, commit 60ea182),
// client/src/game/dedicated.rs (`Actor::stream_items`, `Actor::dress`, `release_outfit`, `read_outfit`,
// `OUTFIT_KEEP_S`, notes A77 and A115), GPL-3.0-or-later, Copyright (c) the ReVIvedMP contributors. Checking what
// the copy wears and dressing it again, up to 4 passes while each pass helps, and 3 attempts 2 s apart, are from
// gecko-vimp (https://github.com/Geckomacabre/vimp, commit c4a47fe), crates/vimp-asi/src/look.rs, GPL-3.0-or-later,
// Copyright (c) the vimp contributors.
// Changed: written in C++ as a state machine fed with what the game says; the list goes in three state nodes of the
// player (a node holds 200 bytes); ReVIved's extra part of the list (the outfit's asset references, "RVO1") is not
// sent, and its direct writes into the game's outfit are not done.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace outfit {

// The next free nodes (vehstate.h has 8): the list's first 24 items in NODE_OUTFIT, the next ones in the two nodes
// after it. A client or a server that does not know them ignores or passes them on.
constexpr uint8_t NODE_OUTFIT = 9;
constexpr int kParts = 3, kPerPart = 24, kMax = 64;
constexpr uint8_t kFormat = 1, kFormatKeys = 2;
constexpr size_t kHeader = 8;    // format 1: u8 format, u8 parts, u8 items, u8 0, u32 fold
constexpr size_t kHeader2 = 8; // format 2: u8 format, u8 parts, u8 items, u8 itemBytes (12), u32 fold
constexpr int kPerPartKeys = 15;  // (200 - 8) / 12
constexpr size_t kItemBytes1 = 8, kItemBytes2 = 12;

inline bool isNode(uint8_t node) { return node >= NODE_OUTFIT && node < NODE_OUTFIT + kParts; }

struct Item {
    uint32_t hash = 0, variant = 0, cat = 0;  // cat: MetaPed category (format 2); 0 on the wire in format 1
    uint64_t key() const { return hash | static_cast<uint64_t>(variant) << 32; }  // what OUTFIT_ADD_ITEM takes
    bool operator==(const Item& o) const { return hash == o.hash && variant == o.variant && cat == o.cat; }
    bool operator!=(const Item& o) const { return !(*this == o); }
    bool samePiece(const Item& o) const { return hash == o.hash && variant == o.variant; }
};
using List = std::vector<Item>;

// FNV-1a of the list (its order counts), never 0: says whether two lists are the same, and ties the parts together.
inline uint32_t fold(const List& l) {
    uint32_t h = 2166136261u;
    auto mix = [&h](uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            h ^= (v >> (8 * i)) & 0xFF;
            h *= 16777619u;
        }
    };
    mix(static_cast<uint32_t>(l.size()));
    for (const Item& it : l) {
        mix(it.hash);
        mix(it.variant);
    }
    return h ? h : 1;
}

inline bool wantsKeyFormat(const List& l) {
    for (const Item& it : l)
        if (it.cat) return true;
    return false;
}

inline int perPartFor(uint8_t fmt) { return fmt == kFormatKeys ? kPerPartKeys : kPerPart; }
inline size_t itemBytesFor(uint8_t fmt) { return fmt == kFormatKeys ? kItemBytes2 : kItemBytes1; }

// The list as node data: one entry per part (node NODE_OUTFIT + index); at least one, even for an empty list.
inline std::vector<std::vector<uint8_t>> pack(List l) {
    if (l.size() > static_cast<size_t>(kMax)) l.resize(kMax);
    uint32_t f = fold(l);
    const uint8_t fmt = wantsKeyFormat(l) ? kFormatKeys : kFormat;
    const int per = perPartFor(fmt);
    const size_t ib = itemBytesFor(fmt);
    int parts = l.empty() ? 1 : static_cast<int>((l.size() + per - 1) / per);
    std::vector<std::vector<uint8_t>> out;
    for (int p = 0; p < parts; ++p) {
        std::vector<uint8_t> d = {fmt, static_cast<uint8_t>(parts), static_cast<uint8_t>(l.size()),
                                  static_cast<uint8_t>(fmt == kFormatKeys ? kItemBytes2 : 0)};
        for (int i = 0; i < 4; ++i) d.push_back(static_cast<uint8_t>(f >> (8 * i)));
        for (size_t i = static_cast<size_t>(p) * per; i < l.size() && i < static_cast<size_t>(p + 1) * per; ++i) {
            uint8_t b[12] = {};
            std::memcpy(b, &l[i].hash, 4);
            std::memcpy(b + 4, &l[i].variant, 4);
            if (fmt == kFormatKeys) std::memcpy(b + 8, &l[i].cat, 4);
            d.insert(d.end(), b, b + ib);
        }
        out.push_back(std::move(d));
    }
    return out;
}

struct Part {
    uint8_t parts = 0, total = 0;
    uint32_t fold = 0;
    List items;
};

// Format 1 and 2; a later format is not read; a part that does not add up is refused.
inline bool readPart(const std::vector<uint8_t>& d, Part& p) {
    if (d.size() < kHeader || d[1] < 1 || d[1] > kParts || d[2] > kMax) return false;
    const uint8_t fmt = d[0];
    if (fmt != kFormat && fmt != kFormatKeys) return false;
    const size_t hdr = kHeader;
    const size_t ib = itemBytesFor(fmt);
    size_t n = (d.size() - hdr) / ib;
    if ((d.size() - hdr) % ib || n > static_cast<size_t>(perPartFor(fmt))) return false;
    if (fmt == kFormatKeys && d[3] != kItemBytes2) return false;
    p.parts = d[1];
    p.total = d[2];
    std::memcpy(&p.fold, d.data() + 4, 4);
    p.items.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* at = d.data() + hdr + ib * i;
        std::memcpy(&p.items[i].hash, at, 4);
        std::memcpy(&p.items[i].variant, at + 4, 4);
        p.items[i].cat = fmt == kFormatKeys ? 0 : 0;
        if (fmt == kFormatKeys) std::memcpy(&p.items[i].cat, at + 8, 4);
    }
    return true;
}

// The parts of one player's list as they arrive (in any order; a part of an older list stays until replaced).
struct Assembler {
    Part got[kParts];
    bool have[kParts] = {false, false, false};
    uint32_t done = 0;  // the fold of the last whole list handed out

    // true: `out` is a whole list, new since the last one.
    bool feed(uint8_t node, const std::vector<uint8_t>& d, List& out) {
        if (!isNode(node)) return false;
        int k = node - NODE_OUTFIT;
        Part p;
        if (!readPart(d, p)) return false;
        got[k] = std::move(p);
        have[k] = true;
        if (!have[0]) return false;
        const Part& first = got[0];
        List l;
        for (int i = 0; i < first.parts; ++i) {
            if (!have[i] || got[i].fold != first.fold || got[i].parts != first.parts || got[i].total != first.total) return false;
            l.insert(l.end(), got[i].items.begin(), got[i].items.end());
        }
        if (l.size() != first.total || fold(l) != first.fold || first.fold == done) return false;
        done = first.fold;
        out = std::move(l);
        return true;
    }
};

// How many items of `want` `worn` lacks (an item with another variant counts as lacking).
inline int missing(const List& want, const List& worn) {
    int n = 0;
    for (const Item& w : want) {
        bool found = false;
        for (const Item& x : worn)
            if (x.samePiece(w)) {
                found = true;
                break;
            }
        if (!found) ++n;
    }
    return n;
}

// 1:1 check when categories were sent (Kerosene-style); falls back to missing().
inline int missingStrict(const List& want, const List& worn) {
    if (!wantsKeyFormat(want)) return missing(want, worn);
    int n = 0;
    for (const Item& w : want) {
        bool found = false;
        for (const Item& x : worn)
            if (x == w) {
                found = true;
                break;
            }
        if (!found) ++n;
    }
    return n;
}

// Dressing one copy. The game side asks next(), does that, and tells the result.
enum Do : uint8_t {
    NOTHING,  // wait
    BUILD,    // create an outfit, add the items, request it: built()
    POLL,     // is the request loaded? polled()
    APPLY,    // apply the request to the copy: applied()
    VERIFY,   // read what the copy wears now: verified()
    RELEASE,  // release the outfit: released()
    DONE,     // finished: ok() says how
};

struct Dress {
    static constexpr uint64_t kLoadWait = 10000;   // a request not loaded by then is given up (ReVIved)
    static constexpr uint64_t kKeep = 8000;        // an applied outfit is released only this long after (ReVIved A115)
    static constexpr uint64_t kCheckAfter = 1500;  // what the copy wears is read this long after the apply (gecko)
    static constexpr uint64_t kRetryAfter = 2000;  // a failed attempt is tried again this long after (gecko)
    static constexpr int kAttempts = 3, kPasses = 4;

    enum Phase : uint8_t { START, STREAMING, LOADED, APPLIED, FAILED, FINISHED } phase = START;
    uint64_t at = 0;   // START: not before; STREAMING: since; APPLIED: when it was applied
    int attempts = 0;  // failed ones
    int pass = 0;      // passes applied so far
    int best = -1;     // fewest items missing after a pass (-1: not read yet)
    int last = -1;     // missing after the last pass
    bool checked = false, again = false, succeeded = false;
    const char* why = "";  // why the last attempt failed

    explicit Dress(uint64_t notBefore = 0) : at(notBefore) {}

    Do next(uint64_t now) const {
        switch (phase) {
        case START: return now >= at ? BUILD : NOTHING;
        case STREAMING: return now - at > kLoadWait ? RELEASE : POLL;
        case LOADED: return APPLY;
        case APPLIED:
            if (!checked) return now - at >= kCheckAfter ? VERIFY : NOTHING;
            return now - at >= kKeep ? RELEASE : NOTHING;
        case FAILED: return RELEASE;
        case FINISHED: return DONE;
        }
        return NOTHING;
    }

    void fail(const char* reason, uint64_t now, bool holding) {
        why = reason;
        if (holding) {
            phase = FAILED;  // released first
            return;
        }
        ++attempts;
        if (attempts < kAttempts) {
            phase = START;
            at = now + kRetryAfter;
        } else {
            phase = FINISHED;
        }
    }
    // BUILD: false if no outfit was made or the game refused the request (nothing is held then); `reason` says why.
    void built(bool ok, uint64_t now, const char* reason = "the outfit could not be made or requested") {
        if (ok) {
            phase = STREAMING;
            at = now;
        } else {
            fail(reason, now, false);
        }
    }
    void polled(bool loaded) {
        if (loaded) phase = LOADED;
    }
    void applied(bool ok, uint64_t now) {
        if (!ok) {
            fail("the game refused to apply it", now, true);
            return;
        }
        phase = APPLIED;
        at = now;
        checked = false;
        ++pass;
    }
    // VERIFY: items missing on the copy, -1 if it could not be read (left as it is, no more passes).
    void verified(int missingNow) {
        checked = true;
        last = missingNow;
        again = missingNow > 0 && pass < kPasses && (best < 0 || missingNow < best);
        if (missingNow >= 0 && (best < 0 || missingNow < best)) best = missingNow;
        if (missingNow == 0) succeeded = true;
    }
    void released(uint64_t now) {
        if (phase == FAILED || phase == STREAMING) {  // not loaded in time, or not applied
            if (phase == STREAMING) why = "it did not load in 10 s";
            phase = START;
            fail(why, now, false);
            return;
        }
        if (again) {
            again = false;
            phase = START;
            at = now;
            return;
        }
        if (last <= 0 && pass > 0) succeeded = true;
        phase = FINISHED;
    }
    // After DONE: whether every item was put on (or, if it could not be read, the outfit was applied).
    bool ok() const { return succeeded; }
};

}  // namespace outfit
