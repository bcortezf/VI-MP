// anim_test: the pure decisions of anim.h (motion, the jump detector, boarding, seats, the new wire data), no game.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "anim.h"

static int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                  \
    do {                                                                          \
        ++g_checks;                                                               \
        if (!(c)) {                                                               \
            ++g_failed;                                                           \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c);            \
        }                                                                         \
    } while (0)

using namespace anim;

static void motionTests() {
    MotionIn s;
    CHECK(motionOf(s) == M_IDLE);
    s.gait = 2;
    CHECK(motionOf(s) == M_RUN);
    s.falling = true;
    CHECK(motionOf(s) == M_FALL);
    s.jumping = true;
    CHECK(motionOf(s) == M_JUMP);
    s.swimming = true;
    CHECK(motionOf(s) == M_SWIM);
    s.climbing = true;
    CHECK(motionOf(s) == M_CLIMB);
    s.ragdoll = true;
    CHECK(motionOf(s) == M_RAGDOLL);
    s.inVehicle = true;
    CHECK(motionOf(s) == M_VEHICLE);
    s.dead = true;
    CHECK(motionOf(s) == M_DEAD);
    MotionIn w;
    w.gait = 9;
    CHECK(motionOf(w) == M_SPRINT);
    CHECK(std::string(motionName(M_CLIMB)) == "climb");
}

static void jumpTests() {
    JumpDetector j;
    // Standing: nothing.
    CHECK(!j.step(1000, false, 0.f, true, false) && !j.held);
    // Rising fast on foot: a jump starts, the flag is held 300 ms after the last fast frame.
    CHECK(j.step(1050, false, 3.2f, true, false));
    CHECK(j.held);
    CHECK(!j.step(1100, false, 3.0f, true, false));  // the same jump
    CHECK(!j.step(1300, false, -1.f, true, false) && j.held);
    CHECK(!j.step(1401, false, -1.f, true, false) && !j.held);
    // Again within the rearm time (700 ms from 1050): not a new jump.
    CHECK(!j.step(1500, false, 3.0f, true, false));
    CHECK(!j.step(1900, false, 0.f, true, false) && !j.held);
    // After it: a new one, by IS_PED_JUMPING this time.
    CHECK(j.step(2000, true, 0.f, true, false));
    CHECK(j.bySpeed == 1 && j.byNative == 1);
    // In a vehicle or climbing, rising is no jump.
    JumpDetector k;
    CHECK(!k.step(1000, false, 8.f, false, false));
    CHECK(!k.step(1100, false, 8.f, true, true));
    // jump_vz=0: IS_PED_JUMPING only.
    JumpDetector n;
    n.vz = 0;
    CHECK(!n.step(1000, false, 9.f, true, false));
    CHECK(n.step(1100, true, 0.f, true, false));
}

static BoardIn entering(uint16_t net, int8_t seat, float dist) {
    BoardIn in;
    in.entering = true;
    in.enterNet = net;
    in.enterSeat = seat;
    in.vehExists = true;
    in.dist = dist;
    return in;
}

static void boardTests() {
    BoardParams k;
    {  // Near: the animation, held until it sits.
        BoardState s;
        BoardIn in = entering(7, -1, 4.f);
        BoardOut o = boardStep(k, s, in, 1000);
        CHECK(o.act == A_ENTER && o.veh == 7 && o.seat == -1 && o.hold && s.phase == P_BOARDING);
        o = boardStep(k, s, in, 2000);
        CHECK(o.act == A_NONE && o.hold);
        in.entering = false;
        in.seatedNet = 7;
        in.seatedSeat = -1;
        o = boardStep(k, s, in, 3000);  // its sender sits: ours still walks to it
        CHECK(o.act == A_NONE && o.hold);
        in.inTarget = in.inAny = true;
        o = boardStep(k, s, in, 3500);
        CHECK(o.act == A_DONE && !o.hold && s.phase == P_NONE);
    }
    {  // Far: no animation (the VEHICLE node seats it).
        BoardState s;
        CHECK(boardStep(k, s, entering(7, 0, 25.f), 1000).act == A_NONE);
        CHECK(s.phase == P_NONE);
    }
    {  // Too long: seated at once when its sender sits; cancelled when not.
        BoardState s;
        BoardIn in = entering(7, 0, 4.f);
        boardStep(k, s, in, 1000);
        in.entering = false;
        in.seatedNet = 7;
        in.seatedSeat = 0;
        BoardOut o = boardStep(k, s, in, 7001);
        CHECK(o.act == A_SEAT && o.seat == 0 && s.phase == P_NONE);
        // No new animation into the same car while it still sits there.
        o = boardStep(k, s, entering(7, 0, 4.f), 7100);
        CHECK(o.act == A_NONE);
        BoardState t;
        BoardIn e = entering(8, 1, 4.f);
        boardStep(k, t, e, 1000);
        o = boardStep(k, t, e, 7001);
        CHECK(o.act == A_CANCEL && t.phase == P_NONE);
    }
    {  // Walks away from the car, or the car is gone.
        BoardState s;
        BoardIn in = entering(7, -1, 4.f);
        boardStep(k, s, in, 1000);
        in.dist = 16.f;
        CHECK(boardStep(k, s, in, 1500).act == A_CANCEL);
        BoardState t;
        BoardIn e = entering(7, -1, 4.f);
        boardStep(k, t, e, 1000);
        e.vehExists = false;
        CHECK(boardStep(k, t, e, 1200).act == A_CANCEL);
    }
    {  // Changes its mind: cancelled.
        BoardState s;
        BoardIn in = entering(7, -1, 4.f);
        boardStep(k, s, in, 1000);
        BoardIn none;
        none.vehExists = true;
        none.dist = 4.f;
        BoardOut o = boardStep(k, s, none, 1500);
        CHECK(o.act == A_CANCEL && !o.hold);
    }
    {  // The seat it tries changes: a new order to that seat.
        BoardState s;
        boardStep(k, s, entering(7, -1, 4.f), 1000);
        BoardOut o = boardStep(k, s, entering(7, 0, 4.f), 1200);
        CHECK(o.act == A_ENTER && o.seat == 0 && o.hold);
    }
    {  // Getting out: held until out and settled; too long: the old way.
        BoardState s;
        BoardIn in;
        in.inAny = true;
        BoardOut o = boardStep(k, s, in, 1000);
        CHECK(o.act == A_LEAVE && o.hold && s.phase == P_LEAVING);
        CHECK(boardStep(k, s, in, 2000).hold);
        in.inAny = false;
        CHECK(boardStep(k, s, in, 2500).hold);
        o = boardStep(k, s, in, 3100);
        CHECK(o.act == A_DONE && !o.hold);
        BoardState t;
        BoardIn stuck;
        stuck.inAny = true;
        boardStep(k, t, stuck, 1000);
        CHECK(boardStep(k, t, stuck, 5001).act == A_LEAVE_FAIL);
        // Then the old way: no new animated exit while it is still in.
        CHECK(boardStep(k, t, stuck, 5100).act == A_NONE && t.phase == P_NONE);
        stuck.inAny = false;
        boardStep(k, t, stuck, 6000);
        CHECK(!t.leaveGaveUp);
    }
    {  // enter_anim=0: nothing.
        BoardState s;
        BoardIn in = entering(7, -1, 4.f);
        in.enabled = false;
        CHECK(boardStep(k, s, in, 1000).act == A_NONE);
        BoardIn out;
        out.inAny = true;
        out.enabled = false;
        CHECK(boardStep(k, s, out, 1000).act == A_NONE);
    }
}

static void seatTests() {
    CHECK(firstFreeSeat({false, false, false, false}) == -1);
    CHECK(firstFreeSeat({true, false, true, false}) == 0);
    CHECK(firstFreeSeat({true, true, true, false}) == 2);
    CHECK(firstFreeSeat({true, true}) == -2);
    CHECK(firstFreeSeat({false, false}, -1) == 0);
    CHECK(firstFreeSeat({}) == -2);
}

static void wireTests() {
    MotionNode m;
    m.motion = M_SPRINT;
    m.bits = MB_DUCK | MB_ENTERING;
    m.enterNet = 0x1234;
    m.enterSeat = -1;
    std::vector<uint8_t> d = motionData(m);
    CHECK(d.size() == 5);
    MotionNode r;
    CHECK(readMotion(d, r) && r == m);
    CHECK(!readMotion({1}, r));
    CHECK(readMotion({4, 0}, r) && r.motion == M_JUMP && r.enterNet == 0);

    Controls c{-1.f, 0.5f, 1.f, 0.f};
    d = controlsData(c);
    CHECK(d.size() == 4 && static_cast<int8_t>(d[0]) == -127 && d[1] == 128 && d[2] == 255 && d[3] == 0);
    Controls rc;
    CHECK(readControls(d, rc) && std::fabs(rc.steer + 1.f) < 0.01f && std::fabs(rc.throttle - 0.5f) < 0.01f);
    CHECK(controlsData(Controls{3.f, 2.f, -1.f, 0.f})[0] == 127);
    CHECK(!controlsChanged(controlsData(Controls{0.10f, 0.5f, 0, 0}), controlsData(Controls{0.11f, 0.51f, 0, 0})));
    CHECK(controlsChanged(controlsData(Controls{0.10f, 0.5f, 0, 0}), controlsData(Controls{0.30f, 0.5f, 0, 0})));
    CHECK(controlsChanged(controlsData(Controls{0, 0.5f, 0, 0}), controlsData(Controls{0, 0.5f, 0, 1.f})));

    Melee me;
    me.phase = 1;
    me.target = 3;
    me.weapon = 0xA2719263ull;
    me.pos[0] = 1.5f;
    me.pos[2] = -2.f;
    d = meleeData(me);
    CHECK(d.size() == 23);
    Melee rm;
    CHECK(readMelee(d, rm) && rm.phase == 1 && rm.target == 3 && rm.weapon == me.weapon && rm.pos[0] == 1.5f && rm.pos[2] == -2.f);
    CHECK(readMelee({0, 0, 0}, rm) && rm.phase == 0 && rm.target == 0);
    CHECK(!readMelee({1}, rm));
}

int main() {
    motionTests();
    jumpTests();
    boardTests();
    seatTests();
    wireTests();
    std::printf("anim_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
