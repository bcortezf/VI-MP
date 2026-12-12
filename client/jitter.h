// How far behind the shared clock remote entities are drawn, and the clock they are drawn on: pure decisions, no game
// calls, so jitter_test.exe can check them without the game. vimp.cpp feeds them (vimp.ini adaptive_delay=, delay_ms=,
// delay_max_ms=).
//
//   - Lateness : how late the newest pose of a sender comes (the shared clock when it arrived minus its time). It is
//                its way to the server, the wait for the server's tick (up to 50 ms) and the way to us.
//   - target   : the delay that sender needs so that the pose after the moment we draw is (nearly) always here: its
//                lateness (90th percentile of the last ~3 s) plus one pose interval and a margin, never under delay_ms
//                (a LAN plays exactly as before) nor over delay_max_ms. With delay_ms=120 a player with a 60 ms ping
//                and another with 80 ms (one way 30 + 40, the tick 0-50) ran past their newest pose often: it was
//                carried forward by its velocity, then pulled back when the next one came (the copy shook).
//   - Delay    : one remote's delay, moved toward its sender's target a little each frame: up at 0.15 ms a ms (the
//                copy plays at 0.85x for a moment), down at 0.03 (1.03x). A step would make it jump.
//   - ClockSlew: the clock offset used to draw and to stamp what we send, moved toward the PING/PONG estimate at
//                0.05 ms a ms. A new quickest round trip moves the estimate a few ms at once: every remote jumped with
//                it (a car at 30 m/s: 15 cm for 5 ms). Past 250 ms off (the first PONG, a server restart) it is taken
//                at once.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>

namespace jitter {

struct Params {
    int minMs = 120;          // delay_ms
    int maxMs = 400;          // delay_max_ms
    int intervalMs = 50;      // the senders' pose interval (20 Hz)
    int marginMs = 10;
    float pct = 0.9f;         // of the last `window` latenesses
    size_t window = 60;       // ~3 s of poses at 20 Hz
    float riseRate = 0.15f;   // ms of delay per ms while it goes up
    float fallRate = 0.03f;   // and while it comes down
    int stallMs = 150;        // delay_stall_ms: see ownStall (0: every pose counts, as before)
};

// Our own pass came `passGapMs` after the one before (the game stood still: loading, a hitch). What it reads waited for
// us, not on the network: it is not counted as lateness. Counted, one 1.7 s hitch of ours took the delay of a sender on
// a 2 ms ping to 400 ms, and it took ~10 s to come down (12-12, while the game loaded).
inline bool ownStall(uint64_t passGapMs, const Params& k) {
    return k.stallMs > 0 && passGapMs > static_cast<uint64_t>(k.stallMs);
}

struct Lateness {
    std::deque<int32_t> late;  // ms, newest last
    uint64_t lastAt = 0;       // when the newest came (our clock)

    void add(int32_t ms, uint64_t now, size_t window) {
        // A pose from a stalled sender (seconds late) says nothing of the network: capped, so one stall does not
        // hold the delay at its maximum for the next 3 s.
        late.push_back(std::max<int32_t>(-1000, std::min<int32_t>(ms, 1000)));
        while (late.size() > window) late.pop_front();
        lastAt = now;
    }

    // The delay this sender needs (ms). No poses yet: delay_ms.
    int target(const Params& k) const {
        if (late.size() < 5) return k.minMs;
        std::vector<int32_t> v(late.begin(), late.end());
        size_t i = static_cast<size_t>(k.pct * static_cast<float>(v.size() - 1) + 0.5f);
        std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(i), v.end());
        int want = v[i] + k.intervalMs + k.marginMs;
        return std::max(k.minMs, std::min(want, k.maxMs));
    }
};

struct Delay {
    float ms = -1;      // -1: not set yet
    uint64_t at = 0;

    // Once a frame; returns the delay to draw with now.
    float step(float target, uint64_t now, const Params& k) {
        if (ms < 0) {
            ms = target;  // a new remote starts where its sender needs it
        } else {
            float dt = at && now > at ? static_cast<float>(std::min<uint64_t>(now - at, 100)) : 0.f;
            if (target > ms) ms = std::min(target, ms + dt * k.riseRate);
            else ms = std::max(target, ms - dt * k.fallRate);
        }
        at = now;
        return ms;
    }
};

struct ClockSlew {
    double offset = 0;  // ms, added to our clock
    bool have = false;
    uint64_t at = 0;
    double rate = 0.05;    // ms per ms
    double snapMs = 250;   // further off than this: taken at once

    // Once a frame, with the estimate as it is now (wire::ClockSync::offset).
    void step(int64_t want, uint64_t now) {
        double w = static_cast<double>(want);
        if (!have || std::fabs(w - offset) > snapMs) {
            offset = w;
        } else {
            double dt = at && now > at ? static_cast<double>(std::min<uint64_t>(now - at, 100)) : 0.0;
            double d = w - offset, most = dt * rate;
            offset += d > most ? most : d < -most ? -most : d;
        }
        have = true;
        at = now;
    }

    uint32_t serverNow(uint64_t now) const {
        return static_cast<uint32_t>(static_cast<int64_t>(now) + static_cast<int64_t>(std::llround(offset)));
    }
};

}  // namespace jitter
