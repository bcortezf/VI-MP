// PvP in a game, the decisions that need no game (combat_test.exe checks them; the game side is combatsync.h).
//
// The shooter decides (FiveM's model, as ReVIved-MP and gecko-vimp use it): a copy of another player that loses
// health here to our shot, blow or car sends a HIT for its player to the server, which hands it to that player as a
// HURT; the copy's health is put back and follows what its player reports (NODE_HEALTH), so it only dies when its
// player does.
//
// Ported from gecko-vimp (https://github.com/Geckomacabre/vimp, commit c4a47fe), crates/vimp-client/src/combat.rs
// (`Blame`, `HealthTrack`, `line_passes`, `muzzle`, `shot_line`, the melee weapons and the time and distance limits,
// with their tests), GPL-3.0-or-later, Copyright (c) the vimp contributors; the limits there follow ReVIved-MP's
// note A79 (https://github.com/ReVIvedMP/ReVIved-MP, commit 60ea182, client/src/game/dedicated.rs), GPL-3.0-or-later,
// Copyright (c) the ReVIvedMP contributors.
// Changed: written in C++; only player copies (peds) are tracked, not vehicles or other entities; the game is asked
// through `CopyView`; the HURT check (`HurtCheck`) is VI:MP's own.
//
// The "done by me" filter (`Config::byMe`, `kMinDrop`; vimp.ini damage_by_me) follows the `Fight` function of
// elaaabozak's VI-MP (https://github.com/elaaabozak/VI-MP, commit 6a80b04, plugin/vimp_sync.cpp), GPL-3.0-or-later,
// Copyright (c) elaaabozak and the VI-MP contributors: a copy's drop counts only when the game's damage record names our
// ped (HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY) and it is at least 2 (the copy loses a point now and then on its own: falls,
// being placed; those added up to a kill). Changed: our shot's line still blames a drop in mode 1 (A79: the record
// misses many shots), the record naming our car counts too, and mode 0 keeps the rule from before. VI:MP's own: in mode
// 1 a drop on a copy in reach while we fight in melee (`meleeHit`, vimp.ini melee_blame) is ours as well, so punches
// the record misses still hurt.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>

namespace combat {

// A drop in a copy's health this soon after one of our shots, along that shot's line, is ours (A79: the game's own
// damage record misses many hits).
constexpr uint64_t kShotBlameMs = 1500;
// How near (m, from its centre) a shot's line must pass a copy for a drop on it to be ours, and how far it reaches.
constexpr float kShotNearM = 3.0f, kShotRangeM = 300.0f;
// A drop this soon after a car we drive passed this close, this fast, is ours (a ram or a run-over).
constexpr uint64_t kRamBlameMs = 1000;
constexpr float kRamRangeM = 6.0f, kRamMinSpeed = 2.0f;
// A copy this close to our ped on foot, fists or a melee weapon in hand, that loses health was hit by us.
constexpr float kMeleeReachM = 2.5f;
// A drop on a copy in reach this soon after we were in a melee fight (IS_PED_IN_MELEE_COMBAT) is our blow (melee_blame:
// the game's damage record, which damage_by_me asks for, does not name us for many punches).
constexpr uint64_t kMeleeBlameMs = 1000;
// Hits on one copy are summed this long before they go (one HIT, not one per pellet).
constexpr uint64_t kHitSumMs = 200;
// damage_by_me 1 or 2: a drop smaller than this is not ours (elaaabozak's VI-MP: the copy chips 1 point on its own).
constexpr int kMinDrop = 2;
// A copy whose health does not follow its player's is set again this often.
constexpr uint64_t kMirrorRetryMs = 500;

// Fists and melee weapons (the game's weapon hashes, as arm::normalize leaves them; 0: empty hands).
constexpr uint32_t kMeleeWeapons[] = {
    0,
    0x5595784F,  // unarmed, as this game reads it
    0xA2719263,  // unarmed
    0x29E48687,  // bat
    0xA856495A,  // bat (metal)
    0xE9578D10,  // brass knuckles
    0xD39BACD9,  // crowbar
    0x673FE88A,  // golf club
    0xDFD9E0BA,  // hammer
    0x6B992EEE,  // knife
    0x1F1A340C,  // knife (fillet)
    0x8D6185FC,  // knife (fixed blade)
    0x3DEF9F33,  // knife (switchblade)
    0x3BB4EDF6,  // lady hammer
    0xED6E6008,  // machete
    0xE107D85A,  // pipe wrench
    0x25DCBACC,  // pool cue
    0x44B3E022,  // spade
    0xF575FF13,  // switchblade
};
inline bool isMelee(uint32_t weapon) {
    for (uint32_t w : kMeleeWeapons)
        if (w == weapon) return true;
    return false;
}

inline float dist2(const float a[3], const float b[3]) {
    float d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    return d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
}

// GTA's heading (radians, 0 north, counter-clockwise) from `from` toward `to`.
inline float headingTo(const float from[3], const float to[3]) { return std::atan2(-(to[0] - from[0]), to[1] - from[1]); }

// Where a shot starts: chest height, 0.8 m toward the target (not inside the ped).
inline void muzzle(const float pos[3], const float to[3], float out[3]) {
    float from[3] = {pos[0], pos[1], pos[2] + 0.5f};
    float d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    float k = len < 0.01f ? 0.0f : 0.8f / len;
    for (int i = 0; i < 3; ++i) out[i] = from[i] + d[i] * k;
}

// Where another player's shot starts on their copy here (ReVIved-MP's A78, client/src/game/dedicated.rs): the gun hand,
// 0.5 m ahead toward the target, 0.2 m to the right, 0.45 m up from the copy's root; and the heading that faces it
// (0 to 2 pi, as SET_ENTITY_HEADING takes it in this build).
inline void gunHand(const float copy[3], const float at[3], float from[3], float& heading) {
    float d[2] = {at[0] - copy[0], at[1] - copy[1]};
    float len = std::max(1e-3f, std::sqrt(d[0] * d[0] + d[1] * d[1]));
    float fx = d[0] / len, fy = d[1] / len;
    from[0] = copy[0] + fx * 0.5f + fy * 0.2f;
    from[1] = copy[1] + fy * 0.5f - fx * 0.2f;
    from[2] = copy[2] + 0.45f;
    heading = std::atan2(-fx, fy);
    if (heading < 0) heading += 6.2831853f;
}

// Whether the line from `from` through `to` (on to kShotRangeM) passes within `within` of `at`.
inline bool linePasses(const float from[3], const float to[3], const float at[3], float within) {
    float d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len < 0.01f) return false;
    float u[3] = {d[0] / len, d[1] / len, d[2] / len};
    float v[3] = {at[0] - from[0], at[1] - from[1], at[2] - from[2]};
    float t = v[0] * u[0] + v[1] * u[1] + v[2] * u[2];
    if (t < -within || t > kShotRangeM) return false;
    float p[3] = {v[0] - u[0] * t, v[1] - u[1] * t, v[2] - u[2] * t};
    return p[0] * p[0] + p[1] * p[1] + p[2] * p[2] <= within * within;
}

// This frame's local player, as Blame::note takes it.
struct Me {
    bool ped = false;         // we have a ped
    float pos[3] = {};
    uint32_t weapon = 0;      // in hand (arm::normalize: 0 empty hands)
    bool inVehicle = false;
    bool shot = false;        // fired this frame: from `from` to `to`
    float from[3] = {}, to[3] = {};
    bool driving = false;     // at the wheel: the car's centre and speed
    float carPos[3] = {};
    float carSpeed = 0;
    bool melee = false;       // in a melee fight this frame (IS_PED_IN_MELEE_COMBAT)
};

// What the local player did lately that can hurt a copy.
struct Blame {
    struct Shot { uint64_t t; float from[3], to[3]; };
    struct Trail { uint64_t t; float at[3]; };
    bool ped = false, inVehicle = false;
    float pos[3] = {};
    uint32_t weapon = 0;
    uint64_t meleeAt = 0;     // when we were last in a melee fight on foot, fists or a melee weapon in hand (0: never)
    std::deque<Shot> shots;
    std::deque<Trail> trail;

    void note(uint64_t now, const Me& me) {
        ped = me.ped;
        inVehicle = me.inVehicle;
        std::copy(me.pos, me.pos + 3, pos);
        weapon = me.weapon;
        if (me.melee && me.ped && !me.inVehicle && isMelee(me.weapon)) meleeAt = now ? now : 1;
        if (me.shot) {
            Shot s{now, {}, {}};
            std::copy(me.from, me.from + 3, s.from);
            std::copy(me.to, me.to + 3, s.to);
            shots.push_back(s);
        }
        while (!shots.empty() && now - shots.front().t > kShotBlameMs) shots.pop_front();
        if (me.driving && me.carSpeed >= kRamMinSpeed) {
            Trail t{now, {}};
            std::copy(me.carPos, me.carPos + 3, t.at);
            trail.push_back(t);
        }
        while (!trail.empty() && now - trail.front().t > kRamBlameMs) trail.pop_front();
        while (trail.size() > 256) trail.pop_front();
        while (shots.size() > 256) shots.pop_front();
    }
    bool shotLately(uint64_t now) const { return !shots.empty() && now - shots.back().t <= kShotBlameMs; }
    // One of our shots of the last kShotBlameMs went at `at`.
    bool shotAt(const float at[3], uint64_t now) const {
        for (const Shot& s : shots)
            if (now - s.t <= kShotBlameMs && linePasses(s.from, s.to, at, kShotNearM)) return true;
        return false;
    }
    // Our ped, on foot, fists or a melee weapon in hand, is within reach of `at`.
    bool withinReach(const float at[3]) const {
        return ped && !inVehicle && isMelee(weapon) && dist2(pos, at) <= kMeleeReachM * kMeleeReachM;
    }
    // We were in a melee fight within the last kMeleeBlameMs and `at` is within reach: a drop there is our blow.
    bool meleeHit(const float at[3], uint64_t now) const {
        return meleeAt && now >= meleeAt && now - meleeAt <= kMeleeBlameMs && withinReach(at);
    }
    // A car we drive passed within kRamRangeM of `at`, moving, in the last kRamBlameMs.
    bool rammed(const float at[3], uint64_t now) const {
        for (const Trail& t : trail)
            if (now - t.t <= kRamBlameMs && dist2(t.at, at) <= kRamRangeM * kRamRangeM) return true;
        return false;
    }
};

// What HealthTrack asks the game about one copy (combatsync.h; a stub in combat_test.cpp).
struct CopyView {
    virtual bool health(int& h) = 0;          // false: not known
    virtual bool dead() = 0;
    virtual bool damagedByMe() = 0;           // the game's damage record names our ped
    virtual bool damagedByMyCar() = 0;        // ... or the car we sit in
    virtual void clearDamage() = 0;
    virtual void setHealth(int h) = 0;        // may be refused (no health part): read it back
    virtual bool pos(float out[3]) = 0;
    virtual ~CopyView() = default;
};

struct Config {
    bool report = true;   // damage we do to a copy is sent (damage_sync and the server takes hits)
    bool mirror = true;   // a copy's health follows its player's
    bool death = false;   // death_sync: dead there, killed here; dead here while its player lives, remade
    uint64_t respawnMs = 1500;
    // respawn_ms: after its player was seen dead and is alive again (a respawn), the dead copy is made again this soon.
    // It waited respawnMs too: the copy came back 1.5 s after its player, placed each frame meanwhile (12-12, 11:34).
    uint64_t respawnAfterDeathMs = 400;
    // copy_health_floor (with death_sync): while its player lives, a copy is kept at this much health at least. With
    // its player's own (say 24), one blow of ours killed it here first (it fell, lay 1.5 s and was made again, twice in
    // a fight on 12-12): its death comes from its player now. 0: its player's health, as before.
    int floor = 0;
    // damage_by_me: which drops are ours. 0: the game's damage record, our shot's line, a punch in reach or a car we
    // drove past (as before). 1: the record (our ped or our car) or our shot's line; a punch or a ram needs the record;
    // under kMinDrop never. 2: the record only, under kMinDrop never (elaaabozak's VI-MP).
    int byMe = 1;
    // melee_blame (mode 1): a drop on a copy in reach while we fight in melee is ours without the record, as a drop on
    // our shot's line is.
    bool meleeBlame = true;
};

// What became of a copy this frame.
struct Outcome {
    int damage = 0;          // >0: damage of ours to send its player (summed over kHitSumMs)
    bool byCar = false;      // a car did most of it (sent with no weapon)
    bool recorded = false;   // the game's damage record named us for some of it
    bool melee = false;      // a blow of ours in a melee fight did some of it (sent as fists when no weapon is in hand)
    bool unheld = false;     // its player's health was set on it and did not hold
    bool killed = false;     // its player is dead: health 0 was set on it this frame
    bool respawn = false;    // dead here kRespawnMs while its player lives: make it again
    // A drop the rule from before (damage_by_me=0) would have called ours, left out this frame by damage_by_me:
    int underMin = 0;        // under kMinDrop
    int unconfirmed = 0;     // the game's damage record did not name us (nor, in mode 1, did our shot pass by it)
};

// A copy's health as we last left it, and its player's.
struct HealthTrack {
    bool haveExpected = false;
    int expected = 0;       // its health here after our last look (as read back)
    bool haveApplied = false;
    int applied = 0;        // its player's health last set here
    uint64_t retryAt = 0;
    uint32_t owed = 0, owedByCar = 0;
    bool owedRecorded = false, owing = false, owedMelee = false;
    uint64_t owedSince = 0;
    bool dying = false;     // dead here while its player lives, since deadSince
    uint64_t deadSince = 0;
    bool ownerWasDead = false;  // its player was seen dead: the next life is a respawn

    // One frame: damage we did (see Blame) noted and put back; its player's health (`ownerHealth`, 0 unknown) and
    // death (`ownerDead`) followed.
    Outcome update(CopyView& g, const Config& cfg, const Blame& me, int ownerHealth, bool ownerDead, uint64_t now) {
        Outcome out;
        int here = 0;
        bool haveHere = g.health(here);
        if (haveHere && haveExpected && here < expected) {
            bool byPed = me.ped && g.damagedByMe();
            bool byCar = me.inVehicle && g.damagedByMyCar();
            float at[3];
            bool haveAt = g.pos(at);
            bool shot = haveAt && me.shotAt(at, now);
            bool close = haveAt && me.withinReach(at);
            bool blow = cfg.meleeBlame && haveAt && me.meleeHit(at, now);
            bool weapon = shot || byPed || close;
            bool rammed = !weapon && (byCar || (haveAt && me.rammed(at, now)));
            if (cfg.byMe > 0 && (weapon || rammed)) {
                // Only what the game says we did (and, in mode 1, our shots), never a point or so.
                bool sure = byPed || (cfg.byMe == 1 && (shot || blow));
                bool sureCar = !sure && byCar;
                if (expected - here < kMinDrop) {
                    if (cfg.report) out.underMin += expected - here;
                    weapon = rammed = false;
                } else if (!sure && !sureCar) {
                    if (cfg.report) out.unconfirmed += expected - here;
                    weapon = rammed = false;
                } else {
                    weapon = sure;
                    rammed = sureCar;
                }
            }
            if ((weapon || rammed) && cfg.report) {
                uint32_t d = static_cast<uint32_t>(std::max(1, expected - here));
                owed += d;
                if (rammed) owedByCar += d;
                owedRecorded = owedRecorded || byPed || byCar;
                owedMelee = owedMelee || (weapon && (blow || (close && !shot)));
                if (!owing) owedSince = now;
                owing = true;
            }
            g.clearDamage();
            // Put back while it lives here and there: its player's health comes in the stream.
            if (!ownerDead && !g.dead()) {
                g.setHealth(expected);
                // As it is now: a set the game refused leaves the drop, which is not counted again next frame.
                haveHere = g.health(here);
            }
        }
        if (owing && now - owedSince >= kHitSumMs) {
            out.damage = static_cast<int>(std::min<uint32_t>(std::max<uint32_t>(owed, 1), 0xFFFF));
            out.byCar = owedByCar * 2 > owed;
            out.recorded = owedRecorded;
            out.melee = owedMelee;
            owed = owedByCar = 0;
            owedRecorded = owing = owedMelee = false;
        }
        // Its player's health (alive only), set when it changes and again while this one differs; with death_sync, at
        // least copy_health_floor.
        int want = cfg.death && cfg.floor > ownerHealth ? cfg.floor : ownerHealth;
        if (cfg.mirror && ownerHealth > 0 && !ownerDead && haveHere && here != want &&
            (!haveApplied || applied != want || now >= retryAt) && !g.dead()) {
            haveApplied = true;
            applied = want;
            retryAt = now + kMirrorRetryMs;
            g.setHealth(want);
            int back = 0;
            haveHere = g.health(back);
            out.unheld = haveHere && back != want;
            // Never above what was set: a set that lands late must not make its player's own loss read as ours.
            here = std::min(back, want);
        }
        haveExpected = haveHere;
        expected = here;
        // Death follows its player: dead there, killed here (it falls and stays down); dead here (a car, an
        // explosion, a hit of ours its player lived through) while its player lives: made again after a while.
        if (!cfg.death) return out;
        bool deadHere = g.dead();
        if (ownerDead) {
            dying = false;
            ownerWasDead = true;
            if (!deadHere) {
                g.setHealth(0);
                out.killed = true;
                int back = 0;
                haveExpected = g.health(back);
                expected = back;
            }
            haveApplied = false;
        } else if (deadHere) {
            if (!dying) {
                dying = true;
                deadSince = now;
            }
            if (now - deadSince >= (ownerWasDead ? cfg.respawnAfterDeathMs : cfg.respawnMs)) {
                out.respawn = true;
                *this = HealthTrack{};
            }
        } else {
            dying = false;
            ownerWasDead = false;
        }
        return out;
    }
};

// A HURT taken on our own ped: the damage given with the game's function, and checked a while later; if our health
// did not go down by at least half of it, it is set (ReVIved's way).
struct HurtCheck {
    static constexpr uint64_t kWaitMs = 300;
    bool waiting = false;
    int before = 0, amount = 0;
    uint64_t at = 0;
    // A HURT given now, our health `health` before it.
    void given(int health, int dmg, uint64_t now) {
        if (!waiting) {
            before = health;
            amount = 0;
            at = now;
        }
        waiting = true;
        amount += dmg;
    }
    // >= 0: set our health to this now (the damage did not take); -1: nothing to do.
    int due(int health, bool dead, uint64_t now) {
        if (!waiting || now - at < kWaitMs) return -1;
        waiting = false;
        if (dead) return -1;
        int want = std::max(0, before - amount);
        return health > before - (amount + 1) / 2 ? want : -1;
    }
};

}  // namespace combat
