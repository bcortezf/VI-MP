// arm_test: arming a copy of another player (arm.h), no game. See arm.h for where the steps come from.
#include <cstdio>

#include "arm.h"

namespace {

int fails = 0;
void check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++fails;
}

constexpr uint32_t kPistol = 0x362C337Eu, kRifle = 0x5DD5E66Du;

arm::Facts facts(bool exists, bool inventory, bool hasItem) {
    arm::Facts f;
    f.exists = exists;
    f.inventory = inventory;
    f.hasItem = hasItem;
    return f;
}

}  // namespace

int main() {
    using namespace arm;
    check(normalize(0) == 0 && normalize(kUnarmed) == 0 && normalize(kHands) == 0, "0, unarmed and empty hands are no weapon");
    check(normalize(0x00000000362C337Eull) == kPistol && normalize(0x8000000000000000ull | kPistol) == kPistol,
          "the node's u64 is read as its low 32 bits");

    {
        State s;
        check(!s.busy(0) && s.step(0, 0, {}) == SAME, "nothing wanted, nothing held: nothing to do");
        check(s.step(kPistol, 1000, facts(true, true, false)) == GIVE, "a weapon the copy lacks is given");
        check(s.step(kPistol, 1016, facts(true, true, false)) == WAIT, "then waited for");
        check(s.step(kPistol, 1500, facts(true, true, true)) == DRAW && s.shown == kPistol, "drawn once it is in the inventory");
        check(s.step(kPistol, 1600, facts(true, true, true)) == SAME && !s.busy(kPistol), "and left alone after");
        check(!s.checkDue(2000) && s.checkDue(3000), "read back 1.5 s after the draw");
        check(!s.check(kPistol, 3000) && !s.checkDue(4000), "holding it: no more checks");
        check(s.step(normalize(kUnarmed), 5000, {}) == PUT_AWAY && s.shown == 0, "unarmed puts it away");
        check(s.step(0, 5016, {}) == SAME, "once");
    }
    {
        State s;
        check(s.step(kPistol, 0, facts(true, true, true)) == WAIT, "a weapon already carried is not given again");
        check(s.step(kPistol, 16, facts(true, true, true)) == DRAW, "but drawn the next frame");
    }
    {
        State s;
        check(s.step(0xDEADBEEFu, 0, facts(false, true, false)) == UNKNOWN, "a weapon this game does not define is unknown");
        check(!s.busy(0xDEADBEEFu) && s.step(0xDEADBEEFu, 16, facts(false, true, false)) == SAME, "and not tried every frame");
        check(s.step(kPistol, 32, facts(true, true, false)) == GIVE, "until the player holds another");
    }
    {
        State s;
        check(s.step(kPistol, 0, facts(true, false, false)) == WAIT && s.arming == 0, "no inventory yet: wait, nothing given");
        check(s.step(kPistol, 100, facts(true, true, false)) == GIVE, "given once there is one");
        check(s.step(kPistol, 5000, facts(true, true, false)) == WAIT, "waited for up to 5 s");
        check(s.step(kPistol, 5200, facts(true, true, false)) == GAVE_UP && s.shown == kPistol, "given up after");
        check(s.step(kPistol, 5300, facts(true, true, false)) == SAME, "and not given again every frame");
        check(s.step(0, 6000, {}) == PUT_AWAY, "an empty hand still puts it away");
    }
    {
        State s;
        s.step(kPistol, 0, facts(true, true, false));
        check(s.step(kRifle, 100, facts(true, true, false)) == GIVE && s.arming == kRifle, "another weapon while one is given: that one");
        check(s.step(kRifle, 200, facts(true, true, true)) == DRAW && s.shown == kRifle, "and it is drawn");
    }
    {
        State s;
        s.step(kPistol, 0, facts(true, true, true));
        s.step(kPistol, 16, facts(true, true, true));
        check(s.check(0, 1000) == false, "not checked before 1.5 s");
        check(s.check(0, 1616) == true, "the copy holds nothing after the draw: drawn again");
        check(s.check(0, 3200) == true, "a second time");
        check(s.check(0, 4800) == false && !s.checkDue(9000), "not a third: given up");
    }
    printf("%s\n", fails ? "arm_test: FAILED" : "arm_test: all passed");
    return fails ? 1 : 0;
}
