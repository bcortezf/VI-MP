// jitter_test: the pure decisions of jitter.h (the adaptive playback delay and the clock slew), no game.
// A sender at 20 Hz, a server that ticks at 20 Hz, a network with delay and jitter, and a receiver drawing at 60 fps:
// how many frames are past the newest pose (drawn from a guess) with delay_ms alone and with the adaptive delay.
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <deque>
#include <random>
#include <utility>

#include "jitter.h"

static int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                  \
    do {                                                                          \
        ++g_checks;                                                               \
        if (!(c)) {                                                               \
            ++g_failed;                                                           \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c);            \
        }                                                                         \
    } while (0)

using namespace jitter;

static void latenessTests() {
    Params k;
    Lateness l;
    CHECK(l.target(k) == k.minMs);  // nothing yet: delay_ms
    for (int i = 0; i < 60; ++i) l.add(20, 0, k.window);
    CHECK(l.target(k) == k.minMs);  // a LAN: 20 + 50 + 10 under 120, as before
    for (int i = 0; i < 60; ++i) l.add(150, 0, k.window);
    CHECK(l.target(k) == 150 + k.intervalMs + k.marginMs);
    for (int i = 0; i < 60; ++i) l.add(900, 0, k.window);
    CHECK(l.target(k) == k.maxMs);  // never over delay_max_ms
    // One stall in 60 (a pose 5 s late) moves nothing: the 90th percentile.
    Lateness s;
    for (int i = 0; i < 59; ++i) s.add(40, 0, k.window);
    s.add(5000, 0, k.window);
    CHECK(s.target(k) == k.minMs);
    CHECK(s.late.back() == 1000);  // capped
}

static void delayTests() {
    Params k;
    Delay d;
    CHECK(d.step(200, 1000, k) == 200);  // starts at its target
    // Up: 0.15 ms a ms; never past the target.
    float v = d.step(300, 1100, k);
    CHECK(v > 214.9f && v < 215.1f);
    for (uint64_t t = 1100; t < 3000; t += 16) v = d.step(300, t, k);
    CHECK(v == 300);
    // Down: 0.03 ms a ms.
    v = d.step(120, 3100, k);
    CHECK(v > 296.9f && v < 297.1f);
    // A long frame (a stall) counts as 100 ms at most.
    v = d.step(120, 13100, k);
    CHECK(v > 293.9f && v < 294.1f);
}

static void slewTests() {
    ClockSlew c;
    c.step(5000, 100);
    CHECK(c.offset == 5000);  // the first: at once
    c.step(5010, 200);        // 10 ms more: 0.05 ms a ms, 5 ms in 100 ms
    CHECK(c.offset > 5004.9 && c.offset < 5005.1);
    c.step(5010, 300);
    CHECK(c.offset > 5009.9 && c.offset < 5010.1);
    c.step(9000, 400);        // a server restart: at once
    CHECK(c.offset == 9000);
    // Monotonic while it slews back: drawing never goes back in time.
    ClockSlew m;
    m.step(1000, 0);
    uint32_t prev = m.serverNow(0);
    bool mono = true;
    for (uint64_t t = 16; t < 2000; t += 16) {
        m.step(800, t);  // 200 ms less (under the snap)
        uint32_t s = m.serverNow(t);
        if (static_cast<int32_t>(s - prev) < 0) mono = false;
        prev = s;
    }
    CHECK(mono);
}

// The network: `oneWayMs` each way plus up to `jitterMs`, the server's 20 Hz tick in between (it forwards each pose
// at its next tick), `lossPct` lost. Frames at 60 fps; the share of frames past the newest pose.
// instant: the server sends each pose on as it comes (vimp_relay instant), not at its next tick. minMs: delay_ms.
static double starvedShare(bool adaptive, int oneWayMs, int jitterMs, int lossPct, unsigned seed, float* meanDelay = nullptr,
                           bool instant = false, int minMs = 120) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> jit(0, jitterMs), loss(0, 99);
    Params k;
    k.minMs = minMs;
    std::deque<std::pair<uint64_t, uint32_t>> inFlight;  // (arrives at, pose time), in send order
    Lateness late;
    Delay d;
    uint32_t newest = 0;
    bool any = false;
    int frames = 0, starved = 0;
    double delaySum = 0;
    for (uint64_t now = 0; now < 30000; ++now) {
        if (now % 50 == 17) {  // the sender: not in step with the tick
            uint64_t atServer = now + static_cast<uint64_t>(oneWayMs + jit(rng));
            uint64_t tick = instant ? atServer : (atServer / 50 + 1) * 50;
            uint64_t arrive = tick + static_cast<uint64_t>(oneWayMs + jit(rng));
            if (loss(rng) >= lossPct) inFlight.push_back({arrive, static_cast<uint32_t>(now)});
        }
        for (auto it = inFlight.begin(); it != inFlight.end();) {
            if (it->first <= now) {
                if (!any || static_cast<int32_t>(it->second - newest) > 0) {
                    newest = it->second;
                    any = true;
                    late.add(static_cast<int32_t>(now - it->second), now, k.window);
                }
                it = inFlight.erase(it);
            } else {
                ++it;
            }
        }
        if (now % 16 == 0 && any && now > 3000) {
            float ms = adaptive ? d.step(static_cast<float>(late.target(k)), now, k) : static_cast<float>(k.minMs);
            uint32_t draw = static_cast<uint32_t>(now) - static_cast<uint32_t>(ms);
            ++frames;
            delaySum += ms;
            if (static_cast<int32_t>(draw - newest) > 0) ++starved;
        }
    }
    if (meanDelay) *meanDelay = static_cast<float>(delaySum / frames);
    return frames ? static_cast<double>(starved) / frames : 1.0;
}

static void networkTests() {
    // A LAN (5 ms each way, 5 of jitter): the adaptive delay stays at delay_ms and changes nothing.
    float lanDelay = 0;
    double lanFixed = starvedShare(false, 5, 5, 0, 1), lanAdaptive = starvedShare(true, 5, 5, 0, 1, &lanDelay);
    std::printf("lan: %.1f %% of frames past the newest pose with delay_ms, %.1f %% adaptive (delay %.0f ms)\n", lanFixed * 100,
                lanAdaptive * 100, lanDelay);
    CHECK(lanDelay < 121.f);
    CHECK(lanAdaptive <= lanFixed + 0.001);
    // Nearby players over the internet (25 ms each way, 20 of jitter, 1 % loss).
    float nearDelay = 0;
    double nearFixed = starvedShare(false, 25, 20, 1, 3), nearAdaptive = starvedShare(true, 25, 20, 1, 3, &nearDelay);
    std::printf("near: %.1f %% of frames past the newest pose with delay_ms, %.1f %% adaptive (delay %.0f ms)\n", nearFixed * 100,
                nearAdaptive * 100, nearDelay);
    CHECK(nearAdaptive <= nearFixed);
    CHECK(nearAdaptive < 0.05);
    // The internet (45 ms each way, 30 of jitter, 3 % loss): with 120 ms the copy runs dry often.
    float netDelay = 0;
    double netFixed = starvedShare(false, 45, 30, 3, 2), netAdaptive = starvedShare(true, 45, 30, 3, 2, &netDelay);
    std::printf("internet: %.1f %% of frames past the newest pose with delay_ms, %.1f %% adaptive (delay %.0f ms)\n",
                netFixed * 100, netAdaptive * 100, netDelay);
    CHECK(netFixed > 0.30);
    CHECK(netAdaptive < 0.05);
    CHECK(netDelay < 300.f);
    // vimp_relay instant (no wait for the server's tick) and delay_ms=70 (the new default): the copy is drawn closer to
    // now, and adaptive_delay still keeps it fed.
    struct Net { const char* name; int oneWay, jitter, loss; unsigned seed; } nets[] = {
        {"lan", 5, 5, 0, 1}, {"near", 25, 20, 1, 3}, {"internet", 45, 30, 3, 2}};
    for (auto& n : nets) {
        float before = 0, after = 0;
        double sBefore = starvedShare(true, n.oneWay, n.jitter, n.loss, n.seed, &before);
        double sAfter = starvedShare(true, n.oneWay, n.jitter, n.loss, n.seed, &after, true, 70);
        std::printf("%s, adaptive: tick + delay_ms 120: delay %.0f ms, %.1f %% past the newest pose; instant + 70: %.0f ms, %.1f %%\n",
                    n.name, before, sBefore * 100, after, sAfter * 100);
        CHECK(after + 15.f < before);
        CHECK(sAfter < 0.05);
    }
}

// delay_stall_ms: poses read in a pass that came after a hitch of our own are not lateness.
void stallTests() {
    jitter::Params k;
    k.minMs = 70;
    jitter::Lateness counted, skipped;
    uint64_t now = 0;
    for (int i = 0; i < 60; ++i) {
        now += 50;
        counted.add(5, now, k.window);
        skipped.add(5, now, k.window);
    }
    // A 1.7 s hitch: the 34 poses that waited are read at once, 0 to 1.7 s late.
    uint64_t gap = 1700;
    for (int i = 0; i < 34; ++i) {
        int32_t late = static_cast<int32_t>(gap) - 50 * i;
        counted.add(late, now + gap, k.window);
        if (!jitter::ownStall(gap, k)) skipped.add(late, now + gap, k.window);
    }
    CHECK(counted.target(k) == k.maxMs);
    CHECK(skipped.target(k) < 150);
    CHECK(!jitter::ownStall(33, k));       // a frame at 30 fps
    CHECK(jitter::ownStall(549, k));
    jitter::Params off = k;
    off.stallMs = 0;
    CHECK(!jitter::ownStall(5000, off));   // delay_stall_ms=0: as before
}

int main() {
    stallTests();
    latenessTests();
    delayTests();
    slewTests();
    networkTests();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
