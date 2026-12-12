// aim_test: a copy that aims and fires like its player (aim.h), no game. See aim.h for where the steps come from.
#include <cstdio>

#include "aim.h"

namespace {

int fails = 0;
void check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++fails;
}

uint32_t u32At(const uint8_t* b, size_t off) {
    uint32_t v;
    std::memcpy(&v, b + off, 4);
    return v;
}
float f32At(const uint8_t* b, size_t off) {
    float v;
    std::memcpy(&v, b + off, 4);
    return v;
}

}  // namespace

int main() {
    using namespace aim;
    // The weapon task's block (gecko-vimp's shoot.rs tests).
    {
        uint8_t b[kBlockSize];
        const float at[3] = {1.5f, -2.0f, 3.25f};
        params(b, kModeAim, at, -1, 0);
        check(u32At(b, 0x00) == 0, "aim block: mode 0");
        check(f32At(b, 0x30) == 1.5f && f32At(b, 0x34) == -2.0f && f32At(b, 0x38) == 3.25f, "aim block: the point at +0x30");
        check(static_cast<int32_t>(u32At(b, 0x40)) == -1 && u32At(b, 0x44) == 0, "aim block: held, no pattern");
        check(f32At(b, 0x50) == 1.0f && u32At(b, 0x5C) == 1, "aim block: 1.0 at +0x50 and 1 at +0x5C");
        check(b[0x4C] == 0 && b[0x4D] == 0 && b[0x58] == 0, "aim block: no fire flags");
        params(b, kModeFire, at, kFireMs, kSingleShot);
        check(u32At(b, 0x00) == 1 && u32At(b, 0x40) == 300 && u32At(b, 0x44) == 0x5D60E4E0u, "fire block: mode 1, 300 ms, single shot");
        check(b[0x4C] == 1 && b[0x4D] == 1, "fire block: +0x4C and +0x4D set");
    }
    // When the aim order is given again.
    {
        const float from[3] = {0, 0, 0}, at[3] = {60, 0, 0}, a2[3] = {60, 2, 0}, a4[3] = {60, 4, 0};
        check(!retaskDue(at, a4, from, 100), "retask: never within 300 ms");
        check(!retaskDue(at, a2, from, 500), "retask: 2 m at 60 m is under 3 degrees");
        check(retaskDue(at, a4, from, 500), "retask: 4 m at 60 m is over");
        check(retaskDue(at, at, from, kRetaskEveryMs), "retask: renewed now and then");
    }
    {
        const float o[3] = {0, 0, 1}, to[3] = {10, 0, 1};
        float out[3];
        aheadOf(o, to, 0.3f, out);
        check(std::fabs(out[0] - 0.3f) < 1e-5f && out[1] == 0 && out[2] == 1, "a bullet starts 0.3 m ahead of the weapon");
        aheadOf(o, o, 0.3f, out);
        check(out[0] == 0 && out[2] == 1, "... or at it when the target is there");
    }
    // Whether the copy should have its weapon up.
    {
        Input in;
        float at[3];
        in.armed = true;
        check(!wants(in, 5000, at), "wants: armed but neither aiming nor firing: weapon down");
        in.aiming = true;
        check(!wants(in, 5000, at), "wants: aiming with no aim point yet (a bot): weapon down until it fires");
        in.aimAt[0] = 7;
        in.aimAtWhen = 4800;
        check(wants(in, 5000, at) && at[0] == 7, "wants: aiming with a fresh point");
        check(!wants(in, 6000, at), "wants: the point is 1.2 s old: weapon down");
        in.aiming = false;
        check(wants(in, 5000, at) && at[0] == 7, "wants: no longer aiming for 0.2 s: the weapon stays up (the flag flickers)");
        check(!wants(in, 5500, at), "wants: ... and comes down 0.6 s after the last aim point");
        in.shotAt[0] = 9;
        in.shotAtWhen = 4900;
        check(wants(in, 5000, at) && at[0] == 9, "wants: a shot from the hip keeps the weapon up at it");
        check(!wants(in, 5800, at), "wants: ... for 0.8 s");
        in.aiming = true;
        in.aimAtWhen = 4950;
        check(wants(in, 5000, at) && at[0] == 7, "wants: the newer of aim and shot");
        in.armed = false;
        check(!wants(in, 5000, at), "wants: no weapon, no aim");
    }
  // Extrapolation between aim nodes.
    {
        Input in;
        float at[3], prev[3] = {0, 0, 0};
        in.armed = true;
        in.aiming = true;
        in.aimAt[0] = 10;
        in.aimAt[1] = 0;
        in.aimAtWhen = 1000;
        std::memcpy(prev, in.aimAt, 12);
        prev[0] = 0;
        uint64_t prevWhen = 800;
        check(resolvedAt(in, prev, prevWhen, 1100, 80, at) && std::fabs(at[0] - 14.f) < 1e-4f,
              "resolved: 100 ms after a point, 80 ms extrap along +X (10 + 10 ms at 50 m/s)");
        check(resolvedAt(in, prev, prevWhen, 1100, 0, at) && at[0] == 10.f, "resolved: extrap 0 is the raw point");
        in.aiming = false;
        check(resolvedAt(in, prev, prevWhen, 1100, 80, at) && at[0] == 10.f, "resolved: no extrap after the player stops aiming");
    }
    // A copy's frames.
    {
        State s;
        const float from[3] = {0, 0, 0}, at[3] = {20, 0, 1}, turned[3] = {20, 5, 1};
        check(decide(s, false, at, false, false, from, 1000) == NONE, "decide: not aiming, nothing");
        check(decide(s, true, at, false, false, from, 1000) == AIM_STAND && s.on && !s.walking, "decide: starts aiming standing: weapon task");
        check(decide(s, true, at, false, false, from, 1016) == NONE, "decide: the next frame, nothing");
        check(decide(s, true, turned, false, false, from, 1100) == NONE, "decide: the aim turned, but 100 ms ago: not yet");
        check(decide(s, true, turned, false, false, from, 1400) == AIM_STAND, "decide: the aim turned: given again");
        check(decide(s, true, turned, false, false, from, 4400) == AIM_STAND, "decide: 3 s on: renewed");
        check(decide(s, true, turned, true, false, from, 4416) == AIM_WALK && s.walking, "decide: it starts to walk: the walking aim at once");
        check(decide(s, true, turned, true, false, from, 4432) == NONE, "decide: walking on, nothing");
        check(decide(s, true, turned, true, true, from, 4448) == AIM_WALK, "decide: a walk order is due: it becomes the walking aim");
        check(decide(s, true, turned, false, false, from, 4464) == AIM_STAND && !s.walking, "decide: it stops: the standing aim at once");
        s.fired = 4500;
        check(decide(s, true, turned, false, false, from, 4600) == NONE, "decide: 100 ms after a fire task: left to play");
        check(decide(s, true, turned, false, false, from, 4900) == AIM_STAND && !s.fired, "decide: 400 ms after it: the aim again");
        check(decide(s, false, at, false, false, from, 5000) == END && !s.on, "decide: aiming over: END once");
        check(decide(s, false, at, false, false, from, 5016) == NONE, "decide: ... and nothing after");
        check(decide(s, true, at, true, true, from, 6000) == AIM_WALK, "decide: starts aiming while walking");
    }
    {
        // Our own aim flag: drops of a frame or two are held over, a real release goes out 250 ms later.
        OwnAim a;
        check(!a.step(false, 0) && a.step(true, 100), "own aim: on at once");
        check(a.step(false, 150) && a.step(false, 190) && a.step(true, 200) && a.blips == 1, "own aim: a 50 ms drop is held over and counted");
        check(a.step(false, 300) && a.step(false, 449), "own aim: still on 249 ms after the button went up");
        check(!a.step(false, 450) && a.blips == 1, "own aim: off 250 ms after");
        check(a.step(true, 500) && a.blips == 1, "own aim: aiming again is not a blip");
        a.drop();
        check(!a.out && !a.step(false, 501), "own aim: off at once with no weapon");
    }
    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails ? 1 : 0;
}
