// arm_test: arming a copy of another player (arm.h), no game. See arm.h for where the steps come from.
#include <cstdio>

#include "arm.h"
#include "speclists.h"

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
    {
        // A weapon given up on is given again 10 s later, then every 10 s, and drawn once it shows up.
        State s;
        s.step(kPistol, 0, facts(true, true, false));
        check(s.step(kPistol, 5200, facts(true, true, false)) == GAVE_UP && s.wrong(), "given up: the copy is wrong");
        check(!s.retry(kPistol, 10000), "not tried again before 10 s");
        check(s.retry(kPistol, 15300) && s.busy(kPistol), "tried again after 10 s");
        check(s.step(kPistol, 15300, facts(true, true, false)) == GIVE, "given again");
        check(s.step(kPistol, 15400, facts(true, true, true)) == DRAW && !s.wrong(), "it showed up: drawn, no longer wrong");
        check(!s.retry(kPistol, 60000), "nothing to try again once drawn");
        State u;
        u.step(kPistol, 0, facts(true, true, false));
        u.step(kPistol, 5200, facts(true, true, false));
        check(!u.retry(kRifle, 20000) && !u.retry(0, 20000), "only the weapon given up on is tried again");
        uint64_t now = 5200;
        for (int i = 0; i < kQuickRetries; ++i) {
            now += kRetryEvery;
            check(u.retry(kPistol, now), "a quick retry");
            u.step(kPistol, now, facts(true, true, false));
            now += kGiveWait + 1;
            check(u.step(kPistol, now, facts(true, true, false)) == GAVE_UP, "given up again");
        }
        check(!u.retry(kPistol, now + kRetryEvery) && u.retry(kPistol, now + kSlowRetry), "then once a minute");
    }
    {
        // An armed copy's hand is read every 5 s: a weapon the game put away is drawn again, one gone is given again.
        State s;
        s.step(kPistol, 0, facts(true, true, true));
        s.step(kPistol, 16, facts(true, true, true));
        check(!s.verifyDue(3000), "not while the draw is being checked");
        check(s.check(kPistol, 1600) == false && !s.stuck, "the draw took");
        check(!s.verifyDue(6000) && s.verifyDue(6700), "its hand is read 5 s later");
        check(!s.verify(kPistol, 6700) && !s.verifyDue(7000) && s.verifyDue(11700), "it holds it: read again in 5 s");
        check(s.verify(0, 11700) && s.redraws == 0 && s.checkDue(13300), "it holds nothing: drawn again and checked");
        s.lost();
        check(s.busy(kPistol) && s.step(kPistol, 13400, facts(true, true, false)) == GIVE, "gone from the inventory: given again");
        State k;
        k.step(kPistol, 0, facts(true, true, true));
        k.step(kPistol, 16, facts(true, true, true));
        k.check(0, 1616);
        k.check(0, 3200);
        check(k.check(0, 4800) == false && k.stuck && k.wrong() && !k.verifyDue(99999), "never held after 3 draws: stuck, left alone");
        check(k.step(kRifle, 5000, facts(true, true, true)) == WAIT && !k.stuck, "until its player holds another");
        State n;
        n.step(0xDEADBEEFu, 0, facts(false, true, false));
        check(n.wrong() && !n.verifyDue(99999) && !n.retry(0xDEADBEEFu, 99999), "an unknown weapon is wrong and left alone");
    }
    {
        // weapon_give_internal: once given up on, the second way of giving is due once per weapon; if it took, the
        // weapon is looked for again in 1 s, not 10.
        State s;
        s.step(kPistol, 0, facts(true, true, false));
        check(!s.backupDue(), "not while the first give is waited for");
        check(s.step(kPistol, 5200, facts(true, true, false)) == GAVE_UP && s.backupDue(), "given up: the second way is due");
        s.backupGiven(true);
        check(!s.backupDue(), "once");
        check(!s.retry(kPistol, 5200 + kBackupLook - 1) && s.retry(kPistol, 5200 + kBackupLook), "it took: looked for again in 1 s");
        check(s.retries == 0, "and that is not counted as a retry");
        check(s.step(kPistol, 6300, facts(true, true, true)) == WAIT && s.step(kPistol, 6316, facts(true, true, true)) == DRAW,
              "it is there: drawn");
        State r;
        r.step(kPistol, 0, facts(true, true, false));
        r.step(kPistol, 5200, facts(true, true, false));
        r.backupGiven(false);
        check(!r.retry(kPistol, 5200 + kBackupLook) && r.retry(kPistol, 5200 + kRetryEvery), "it did not take: the usual 10 s");
        r.step(kPistol, 15200, facts(true, true, false));
        check(r.step(kPistol, 15200 + kGiveWait + 1, facts(true, true, false)) == GAVE_UP && !r.backupDue(),
              "given up again: not tried the second way again for the same weapon");
        r.step(kRifle, 30000, facts(true, true, false));
        check(r.step(kRifle, 30000 + kGiveWait + 1, facts(true, true, false)) == GAVE_UP && r.backupDue(), "but for the next weapon, yes");
        State g;
        g.step(kPistol, 0, facts(true, true, false));
        g.backupGiven(true);  // at a give the inventory refused: nothing given up on, so no quick look
        check(!g.lookSoon && !g.backupDue(), "tried at the give itself: no quick look, not tried again after a give-up");
    }
    // The spec lists (speclists.h): a weapon's item hash is joaat of its spec name, as the WEAPON node carries it.
    check(speclists::kVehicleCount == 319 && speclists::kWeaponCount == 96, "319 vehicle and 96 weapon specs");
    check(speclists::itemOf("weaponspec_pistol_military_default") == kPistol &&
              speclists::itemOf("WEAPONSPEC_PISTOL_MILITARY_DEFAULT") == kPistol,
          "a weapon spec's item hash is joaat of its name, upper or lower case");
    check(speclists::weaponOfItem(kPistol) != nullptr && speclists::weaponOfItem(0xDEADBEEFu) == nullptr, "and found back from it");
    check(kGiveAmmo[0] == kAmmo && kGiveAmmo[1] == 0xFFFFFFFFu && kGiveAmmo[2] == 0, "a give asks for rounds, then none, then 0");
    printf("%s\n", fails ? "arm_test: FAILED" : "arm_test: all passed");
    return fails ? 1 : 0;
}
