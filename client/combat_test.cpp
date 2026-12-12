// combat_test: PvP decisions with no game (combat.h): whose damage a copy's drop is, putting it back, following its
// player's health, and our own HURTs. Ported from gecko-vimp's crates/vimp-client/src/combat.rs tests (see combat.h).
#include <cstdio>

#include "combat.h"

namespace {

int fails = 0;
void check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++fails;
}

constexpr uint32_t kPistol = 0x1B06D571, kUnarmed = 0x5595784F;

// A copy in a pretend game.
struct Stub : combat::CopyView {
    int hp = 200;
    bool byMe = false, byCar = false, refuseSet = false;
    float at[3] = {5, 0, 0};
    int sets = 0;
    bool health(int& h) override { h = hp; return true; }
    bool dead() override { return hp <= 0; }
    bool damagedByMe() override { return byMe; }
    bool damagedByMyCar() override { return byCar; }
    void clearDamage() override { byMe = byCar = false; }
    void setHealth(int h) override {
        if (refuseSet) return;
        hp = h;
        ++sets;
    }
    bool pos(float out[3]) override {
        for (int i = 0; i < 3; ++i) out[i] = at[i];
        return true;
    }
    void hurt(int d, bool me = false, bool car = false) {
        hp -= d;
        byMe = byMe || me;
        byCar = byCar || car;
    }
};

combat::Me me(uint32_t weapon = kPistol, float x = 0) {
    combat::Me m;
    m.ped = true;
    m.pos[0] = x;
    m.weapon = weapon;
    return m;
}

combat::Me shotAt(float x, float y, float z) {
    combat::Me m = me();
    m.shot = true;
    float to[3] = {x, y, z};
    combat::muzzle(m.pos, to, m.from);
    for (int i = 0; i < 3; ++i) m.to[i] = to[i];
    return m;
}

void geometry() {
    float o[3] = {0, 0, 0}, north[3] = {0, 10, 0}, west[3] = {-10, 0, 0};
    check(std::fabs(combat::headingTo(o, north)) < 1e-6f, "north is heading 0");
    check(std::fabs(combat::headingTo(o, west) - 1.5707963f) < 1e-5f, "west is +90");
    float to[3] = {0, 10, 0.5f}, m[3];
    combat::muzzle(o, to, m);
    check(std::fabs(m[1] - 0.8f) < 1e-5f && std::fabs(m[2] - 0.5f) < 1e-5f, "the muzzle is chest high, 0.8 m toward the target");
    float a[3] = {0, 0, 0}, b[3] = {10, 0, 0}, ahead[3] = {25, 2, 0}, behind[3] = {-5, 0, 0};
    check(combat::linePasses(a, b, ahead, combat::kShotNearM), "a shot's line goes on past its point");
    check(!combat::linePasses(a, b, behind, combat::kShotNearM), "but not behind the shooter");
    check(combat::isMelee(0) && combat::isMelee(kUnarmed) && !combat::isMelee(kPistol), "fists are melee, a pistol is not");
    // A copy at the origin shooting north: its gun hand 0.5 m north, 0.2 m east (right), 0.45 m up; heading 0.
    float copy[3] = {0, 0, 1}, at1[3] = {0, 20, 1}, hand[3], h = -1;
    combat::gunHand(copy, at1, hand, h);
    check(std::fabs(hand[0] - 0.2f) < 1e-5f && std::fabs(hand[1] - 0.5f) < 1e-5f && std::fabs(hand[2] - 1.45f) < 1e-5f && std::fabs(h) < 1e-5f,
          "a copy's shot starts at its gun hand, and it faces the shot");
    float east[3] = {20, 0, 1};
    combat::gunHand(copy, east, hand, h);
    check(std::fabs(h - 4.712389f) < 1e-4f && std::fabs(hand[0] - 0.5f) < 1e-5f && std::fabs(hand[1] + 0.2f) < 1e-5f,
          "shooting east: heading 270 degrees (0 to 2 pi), the hand to the south");
}

void reportedAndFollowed() {
    Stub g;
    combat::Blame b;
    b.note(0, me());
    combat::Config cfg;
    combat::HealthTrack t;
    check(t.update(g, cfg, b, 200, false, 0).damage == 0, "a first look sends nothing");
    g.hurt(40, true);
    check(t.update(g, cfg, b, 200, false, 10).damage == 0, "a hit waits for the others of the same moment");
    check(g.hp == 200, "and the copy's health is put back");
    g.hurt(15, true);
    t.update(g, cfg, b, 200, false, 100);
    combat::Outcome o = t.update(g, cfg, b, 200, false, 10 + combat::kHitSumMs);
    check(o.damage == 55 && !o.byCar && o.recorded, "40 + 15 go as one hit of 55");
    // Someone else hurts it, and we did not fire: not ours, put back all the same.
    g.hurt(10);
    t.update(g, cfg, b, 200, false, 400);
    check(t.update(g, cfg, b, 200, false, 400 + combat::kHitSumMs).damage == 0, "a drop that is not ours is not sent");
    check(g.hp == 200, "and is put back too");
    t.update(g, cfg, b, 160, false, 1000);
    check(g.hp == 160, "its player's health is followed");
    combat::Config off;
    off.report = false;
    g.hurt(5, true);
    t.update(g, off, b, 160, false, 1100);
    check(t.update(g, off, b, 160, false, 1100 + combat::kHitSumMs).damage == 0, "with damage_sync off nothing is sent");
}

// copy_health_floor: a copy whose player is nearly dead is not killed here by one blow of ours; its blow still counts.
void floor() {
    combat::Blame b;
    b.ped = true;
    combat::Config cfg;
    cfg.death = true;
    cfg.floor = 100;
    Stub g;
    combat::HealthTrack t;
    t.update(g, cfg, b, 24, false, 0);
    check(g.hp == 100, "its player has 24: the copy is kept at 100");
    g.hurt(10, true);
    t.update(g, cfg, b, 24, false, 100);
    check(!g.dead() && g.hp == 100, "a blow of 10 does not kill it, and is put back");
    combat::Outcome o = t.update(g, cfg, b, 24, false, 100 + combat::kHitSumMs);
    check(o.damage == 10, "and is sent as ours");
    t.update(g, cfg, b, 120, false, 2000);
    check(g.hp == 120, "over the floor: its player's own");
    check(t.update(g, cfg, b, 0, true, 3000).killed && g.hp <= 0, "its player dies: killed here");
    // Off (0), or without death_sync: its player's health, as before.
    Stub h;
    combat::HealthTrack th;
    combat::Config off = cfg;
    off.floor = 0;
    th.update(h, off, b, 24, false, 0);
    check(h.hp == 24, "copy_health_floor=0: its player's 24");
    Stub k;
    combat::HealthTrack tk;
    combat::Config noDeath = cfg;
    noDeath.death = false;
    tk.update(k, noDeath, b, 24, false, 0);
    check(k.hp == 24, "death_sync=0: no floor (nothing would kill it)");
}

void deaths() {
    Stub g;
    combat::Blame b;
    combat::Config cfg;
    cfg.death = true;
    combat::HealthTrack t;
    t.update(g, cfg, b, 200, false, 0);
    combat::Outcome o = t.update(g, cfg, b, 0, true, 100);
    check(o.killed && g.hp <= 0, "its player dies: the copy is killed here");
    check(!t.update(g, cfg, b, 0, true, 5000).respawn && !t.update(g, cfg, b, 0, true, 5000).killed, "and stays down while its player is dead");
    check(!t.update(g, cfg, b, 200, false, 6000).respawn, "its player alive again: not at once");
    check(!t.update(g, cfg, b, 200, false, 6000 + cfg.respawnAfterDeathMs - 1).respawn, "nor before respawn_ms");
    check(t.update(g, cfg, b, 200, false, 6000 + cfg.respawnAfterDeathMs).respawn, "but respawn_ms after its respawn: made again");
    check(cfg.respawnAfterDeathMs < cfg.respawnMs, "a respawn comes back sooner than a copy that died here alone");
    // Dead here from something else (a car, an explosion) while its player lives: made again too.
    Stub h;
    combat::HealthTrack th;
    th.update(h, cfg, b, 200, false, 0);
    h.hurt(500);
    th.update(h, cfg, b, 200, false, 100);
    check(h.hp <= 0, "a copy dead here is not brought back by setting its health");
    check(th.update(h, cfg, b, 200, false, 100 + cfg.respawnMs).respawn, "it is made again once its player is still alive");
    // A dead player's copy that the game will not kill (no health part): tried again each frame, never made again.
    Stub k;
    k.refuseSet = true;
    combat::HealthTrack tk;
    int tries = 0;
    bool remade = false;
    for (uint64_t ms = 0; ms < 3000; ms += 100) {
        combat::Outcome ok = tk.update(k, cfg, b, 0, true, ms);
        tries += ok.killed;
        remade = remade || ok.respawn;
    }
    check(tries == 30 && k.hp == 200 && !remade, "a kill that does not take is tried again; a dead player's copy is not made again");
    combat::Config off;
    combat::HealthTrack to;
    Stub d;
    to.update(d, off, b, 0, true, 0);
    check(d.hp == 200, "with death_sync off the copy is left alone");
}

void shotsBlame() {
    Stub g;
    combat::Blame b;
    b.note(0, me());
    combat::Config cfg;
    combat::HealthTrack t;
    t.update(g, cfg, b, 200, false, 0);
    // The game's damage record says nothing, but we fired at it.
    b.note(100, shotAt(5, 0, 0.5f));
    g.hurt(30);
    t.update(g, cfg, b, 200, false, 100 + combat::kShotBlameMs);
    check(t.update(g, cfg, b, 200, false, 100 + combat::kShotBlameMs + combat::kHitSumMs).damage == 30,
          "a drop soon after our shot at it is ours");
    g.hurt(30);
    uint64_t late = 200 + combat::kShotBlameMs + combat::kHitSumMs;
    t.update(g, cfg, b, 200, false, late);
    check(t.update(g, cfg, b, 200, false, late + combat::kHitSumMs).damage == 0, "long after the shot it is not");
    // A shot at something else, 8 m off the copy: an explosion there that hurts the copy is not ours.
    Stub g2;
    g2.at[0] = 20;
    g2.at[1] = 8;
    combat::HealthTrack t2;
    combat::Blame b2;
    t2.update(g2, cfg, b2, 200, false, 0);
    for (uint64_t ms : {100, 150, 200}) b2.note(ms, shotAt(20, 0, 0));
    g2.hurt(150);
    t2.update(g2, cfg, b2, 200, false, 250);
    check(t2.update(g2, cfg, b2, 200, false, 250 + combat::kHitSumMs).damage == 0, "a shot at something else hurts no copy");
}

void unheldOnce() {
    // A copy whose health the game will not set (no health part): its drop is sent once, not every frame; its
    // player's health is set again until it holds.
    Stub g;
    g.at[0] = 3;
    combat::Blame b;
    b.note(0, me());
    combat::Config cfg;
    cfg.byMe = 0;  // a ram the damage record does not name: the rule from before
    combat::HealthTrack t;
    t.update(g, cfg, b, 200, false, 0);
    g.refuseSet = true;
    g.hurt(70);
    int sent = 0;
    for (uint64_t ms = 100; ms < 2000; ms += 50) {
        combat::Me m = me();
        m.inVehicle = true;
        m.driving = true;
        m.carPos[0] = 2;
        m.carSpeed = 8;
        b.note(ms, m);
        sent += t.update(g, cfg, b, 200, false, ms).damage;
    }
    check(sent == 70, "a drop that cannot be put back is sent once");
    int changes = 0;
    for (uint64_t ms = 2000; ms < 4000; ms += 50) {
        if (ms == 3000) g.refuseSet = false;
        int before = g.hp;
        t.update(g, cfg, b, 160, false, ms);
        changes += before != g.hp;
    }
    check(g.hp == 160 && changes == 1, "its player's health is set again until it holds");
}

void ramsAndPunches() {
    Stub g;
    g.at[0] = 20;
    combat::Blame b;
    combat::Config cfg;
    cfg.byMe = 0;  // rams and punches the damage record does not name: the rule from before (byMeFilter has the rest)
    combat::HealthTrack t;
    t.update(g, cfg, b, 200, false, 0);
    struct At { uint64_t ms; float x; };
    for (At a : {At{0, 5.0f}, At{500, 12.0f}, At{1000, 16.0f}}) {
        uint64_t ms = a.ms;
        float x = a.x;
        combat::Me m = me(kPistol, x);
        m.inVehicle = m.driving = true;
        m.carPos[0] = x;
        m.carSpeed = 15;
        b.note(ms, m);
    }
    g.hurt(120);
    t.update(g, cfg, b, 200, false, 1300);
    combat::Outcome o = t.update(g, cfg, b, 200, false, 1300 + combat::kHitSumMs);
    check(o.damage == 120 && o.byCar && !o.recorded, "a car we drive past a copy is a ram");
    combat::Blame parked;
    combat::Me p = me();
    p.inVehicle = p.driving = true;
    p.carPos[0] = 19;
    p.carSpeed = 0.5f;
    parked.note(5000, p);
    float at[3] = {20, 0, 0}, far[3] = {40, 0, 0};
    check(!parked.rammed(at, 5000), "a parked car rams nobody");
    check(!b.rammed(at, 1000 + combat::kRamBlameMs + 1) && !b.rammed(far, 1000), "nor one long gone or far off");
    // A punch: no shot, and the record says nothing.
    Stub h;
    h.at[0] = 1.5f;
    combat::Blame fist;
    fist.note(0, me(0));
    combat::HealthTrack th;
    th.update(h, cfg, fist, 200, false, 0);
    h.hurt(25);
    th.update(h, cfg, fist, 200, false, 50);
    check(th.update(h, cfg, fist, 200, false, 50 + combat::kHitSumMs).damage == 25, "a punch on a copy in reach is ours");
    float near[3] = {1.5f, 0, 0};
    combat::Blame gun;
    gun.note(10, me(kPistol));
    combat::Blame away;
    away.note(10, me(kUnarmed, -5));
    check(!gun.withinReach(near) && !away.withinReach(near) && !combat::Blame().withinReach(near),
          "not with a gun in hand, from far, or with no ped");
}

// damage_by_me (elaaabozak's VI-MP): only drops the game's damage record puts on us (mode 1: or our shot's line), never
// under kMinDrop.
void byMeFilter() {
    // A copy next to us, fists in hand, that loses health on its own (no record, no shot).
    combat::Config one;  // the default, 1
    check(one.byMe == 1, "damage_by_me is 1 by default");
    {
        Stub g;
        g.at[0] = 1.5f;
        combat::Blame b;
        b.note(0, me(0));
        combat::HealthTrack t;
        t.update(g, one, b, 200, false, 0);
        g.hurt(25);
        combat::Outcome o = t.update(g, one, b, 200, false, 50);
        o.damage += t.update(g, one, b, 200, false, 50 + combat::kHitSumMs).damage;
        check(o.damage == 0 && o.unconfirmed == 25, "a drop in reach the record does not name is not sent (and is counted as left out)");
        check(g.hp == 200, "it is put back all the same");
        g.hurt(25, true);
        t.update(g, one, b, 200, false, 500);
        check(t.update(g, one, b, 200, false, 500 + combat::kHitSumMs).damage == 25, "a punch the record names is ours");
        g.hurt(1, true);
        combat::Outcome s = t.update(g, one, b, 200, false, 1000);
        s.damage += t.update(g, one, b, 200, false, 1000 + combat::kHitSumMs).damage;
        check(s.damage == 0 && s.underMin == 1 && g.hp == 200, "a drop of 1 is never ours, even named; it is put back");
        // A copy that chips 1 point many times: nothing adds up to a kill.
        int sent = 0;
        for (uint64_t ms = 2000; ms < 4000; ms += 100) {
            g.hurt(1, true);
            sent += t.update(g, one, b, 200, false, ms).damage;
        }
        check(sent == 0, "twenty drops of 1 send nothing");
    }
    {
        // Our shot passed by it, the record says nothing: ours in mode 1, not in mode 2.
        combat::Config two;
        two.byMe = 2;
        for (int mode : {1, 2}) {
            combat::Config cfg = mode == 1 ? one : two;
            Stub g;
            combat::Blame b;
            b.note(0, me());
            combat::HealthTrack t;
            t.update(g, cfg, b, 200, false, 0);
            b.note(100, shotAt(5, 0, 0.5f));
            g.hurt(30);
            t.update(g, cfg, b, 200, false, 150);
            int d = t.update(g, cfg, b, 200, false, 150 + combat::kHitSumMs).damage;
            check(mode == 1 ? d == 30 : d == 0, mode == 1 ? "mode 1: a drop on our shot's line is ours without the record"
                                                          : "mode 2: not without the record");
        }
        // A ram the record names (our car): ours, sent as a car's; one it does not name: not ours.
        Stub g;
        g.at[0] = 20;
        combat::Blame b;
        combat::Me m = me(kPistol, 18);
        m.inVehicle = m.driving = true;
        m.carPos[0] = 18;
        m.carSpeed = 12;
        b.note(0, m);
        combat::HealthTrack t;
        t.update(g, two, b, 200, false, 0);
        g.hurt(60, false, true);
        t.update(g, two, b, 200, false, 100);
        combat::Outcome o = t.update(g, two, b, 200, false, 100 + combat::kHitSumMs);
        check(o.damage == 60 && o.byCar && o.recorded, "a ram the record names is ours, by car");
        g.hurt(60);
        t.update(g, two, b, 200, false, 400);
        check(t.update(g, two, b, 200, false, 400 + combat::kHitSumMs).damage == 0, "one it does not name is not");
    }
}

// melee_blame: a punch the record misses is ours while we fight in melee, in reach, for kMeleeBlameMs.
void meleeFights() {
    auto fighting = [](uint32_t weapon, float x) {
        combat::Me m = me(weapon, x);
        m.melee = true;
        return m;
    };
    combat::Config cfg;  // damage_by_me=1, melee_blame on
    {
        Stub g;
        g.at[0] = 1.5f;
        combat::Blame b;
        b.note(0, fighting(0, 0));
        combat::HealthTrack t;
        t.update(g, cfg, b, 200, false, 0);
        g.hurt(25);
        t.update(g, cfg, b, 200, false, 50);
        combat::Outcome o = t.update(g, cfg, b, 200, false, 50 + combat::kHitSumMs);
        check(o.damage == 25 && o.melee && !o.recorded, "a punch in a melee fight the record misses is ours, as a blow");
        check(g.hp == 200, "and the copy is put back");
        g.hurt(1);
        combat::Outcome s = t.update(g, cfg, b, 200, false, 600);
        s.damage += t.update(g, cfg, b, 200, false, 600 + combat::kHitSumMs).damage;
        check(s.damage == 0 && s.underMin == 1, "a drop of 1 is still not ours");
        g.hurt(25);
        uint64_t late = combat::kMeleeBlameMs + 500;
        combat::Outcome l = t.update(g, cfg, b, 200, false, late);
        l.damage += t.update(g, cfg, b, 200, false, late + combat::kHitSumMs).damage;
        check(l.damage == 0 && l.unconfirmed == 25, "a drop well after the fight is not ours");
    }
    {
        combat::Config off = cfg;
        off.meleeBlame = false;
        Stub g;
        g.at[0] = 1.5f;
        combat::Blame b;
        b.note(0, fighting(0, 0));
        combat::HealthTrack t;
        t.update(g, off, b, 200, false, 0);
        g.hurt(25);
        combat::Outcome o = t.update(g, off, b, 200, false, 50);
        o.damage += t.update(g, off, b, 200, false, 50 + combat::kHitSumMs).damage;
        check(o.damage == 0 && o.unconfirmed == 25, "melee_blame=0: the record is needed, as before");
    }
    {
        Stub g;
        g.at[0] = 4.0f;  // out of reach
        combat::Blame b;
        b.note(0, fighting(0, 0));
        combat::HealthTrack t;
        t.update(g, cfg, b, 200, false, 0);
        g.hurt(25);
        combat::Outcome o = t.update(g, cfg, b, 200, false, 50);
        o.damage += t.update(g, cfg, b, 200, false, 50 + combat::kHitSumMs).damage;
        check(o.damage == 0, "a copy out of reach is not our blow");
        combat::Blame gun;
        gun.note(0, fighting(kPistol, 0));
        float near[3] = {1.5f, 0, 0};
        check(!gun.meleeHit(near, 10), "nor with a gun in hand");
        combat::Blame car;
        combat::Me m = fighting(0, 0);
        m.inVehicle = true;
        car.note(0, m);
        check(!car.meleeHit(near, 10), "nor from a car");
    }
    {
        // Mode 2 (the record only) never takes the fight's word.
        combat::Config two = cfg;
        two.byMe = 2;
        Stub g;
        g.at[0] = 1.5f;
        combat::Blame b;
        b.note(0, fighting(0, 0));
        combat::HealthTrack t;
        t.update(g, two, b, 200, false, 0);
        g.hurt(25);
        combat::Outcome o = t.update(g, two, b, 200, false, 50);
        o.damage += t.update(g, two, b, 200, false, 50 + combat::kHitSumMs).damage;
        check(o.damage == 0, "damage_by_me=2: the record only");
    }
}

void hurts() {
    combat::HurtCheck h;
    h.given(180, 40, 1000);
    check(h.due(180, false, 1100) == -1, "the game's own damage is given time");
    check(h.due(140, false, 1300) == -1, "a hurt the game took needs nothing more");
    h.given(180, 40, 2000);
    h.given(180, 30, 2100);
    check(h.due(180, false, 2400) == 110, "one it did not take is set (both summed)");
    check(h.due(180, false, 3000) == -1, "once");
    h.given(20, 50, 4000);
    check(h.due(20, false, 4400) == 0, "never below 0");
    h.given(100, 30, 5000);
    check(h.due(100, true, 5400) == -1, "nothing on the dead");
}

}  // namespace

int main() {
    geometry();
    reportedAndFollowed();
    shotsBlame();
    floor();
    deaths();
    unheldOnce();
    ramsAndPunches();
    byMeFilter();
    meleeFights();
    hurts();
    if (fails) {
        printf("%d FAILED\n", fails);
        return 1;
    }
    printf("all passed\n");
    return 0;
}
