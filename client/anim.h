// Animation sync: the pure decisions (no game calls), so anim_test.exe can check them without the game.
// vimp.cpp turns them into natives (docs/PROTOCOL.md: NODE_MOTION, NODE_CONTROLS, EVENT_MELEE).
//   - motion   : one exclusive movement state per player, sent beside the pose flags (which stay as they were).
//   - jump     : our own jump, from IS_PED_JUMPING or from how fast we rise on foot (IS_PED_JUMPING is not reliable).
//   - boarding : a remote player getting into or out of a vehicle with the animation (TASK_ENTER_VEHICLE /
//                TASK_LEAVE_VEHICLE), and when to stop waiting for it and seat it at once.
//   - seats    : the first free seat of a vehicle (jack guard).
//   - wire     : the bytes of the new node and event kinds.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace anim {

// ---- motion -------------------------------------------------------------------------------------
enum Motion : uint8_t {
    M_IDLE = 0, M_WALK = 1, M_RUN = 2, M_SPRINT = 3, M_JUMP = 4, M_FALL = 5, M_SWIM = 6, M_CLIMB = 7,
    M_RAGDOLL = 8, M_COVER = 9, M_VEHICLE = 10, M_DEAD = 11,
};
constexpr int kMotionCount = 12;

inline const char* motionName(uint8_t m) {
    static const char* n[kMotionCount] = {"idle", "walk", "run", "sprint", "jump", "fall",
                                          "swim", "climb", "ragdoll", "cover", "vehicle", "dead"};
    return m < kMotionCount ? n[m] : "?";
}

// What the game says about our ped this frame.
struct MotionIn {
    bool dead = false, inVehicle = false, ragdoll = false, climbing = false, swimming = false, cover = false;
    bool jumping = false;  // the jump detector's flag (IS_PED_JUMPING or rising fast)
    bool falling = false;
    int gait = 0;          // 0 still, 1 walk, 2 run, 3 sprint
};

// One state, the most telling first: dead over everything, then in a vehicle, ragdoll, climb, swim, jump, fall,
// then the gait.
inline uint8_t motionOf(const MotionIn& s) {
    if (s.dead) return M_DEAD;
    if (s.inVehicle) return M_VEHICLE;
    if (s.ragdoll) return M_RAGDOLL;
    if (s.climbing) return M_CLIMB;
    if (s.swimming) return M_SWIM;
    if (s.cover) return M_COVER;
    if (s.jumping) return M_JUMP;
    if (s.falling) return M_FALL;
    return static_cast<uint8_t>(s.gait < 0 ? 0 : s.gait > 3 ? 3 : s.gait);
}

// ---- jump detector ----------------------------------------------------------------------------
// A jump is IS_PED_JUMPING, or rising faster than `vz` m/s on foot (not climbing, not in a vehicle). The flag is
// held `holdMs` after the last frame that said so, so the 20 Hz pose carries it; a new jump (the rising edge) only
// `rearmMs` after the last one started.
struct JumpDetector {
    float vz = 2.5f;          // jump_vz (0: IS_PED_JUMPING only)
    uint32_t holdMs = 300;
    uint32_t rearmMs = 700;
    uint64_t lastSeen = 0, lastStart = 0;
    bool held = false;
    int byNative = 0, bySpeed = 0;  // jumps started by each signal (the log)

    // true: a jump starts now (send EVENT_JUMP). `held` says whether the pose's jump flag is up.
    bool step(uint64_t now, bool nativeJumping, float verticalSpeed, bool onFoot, bool climbing) {
        bool fast = vz > 0 && onFoot && !climbing && verticalSpeed > vz;
        bool any = (nativeJumping && onFoot) || fast;
        bool start = false;
        if (any) {
            if (!held && (!lastStart || now - lastStart >= rearmMs)) {
                start = true;
                lastStart = now;
                if (nativeJumping) ++byNative;
                else ++bySpeed;
            }
            lastSeen = now;
            held = true;
        } else if (held && now - lastSeen >= holdMs) {
            held = false;
        }
        return start;
    }
};

// ---- boarding: a remote player getting in and out with the animation ---------------------------
enum Phase : uint8_t { P_NONE = 0, P_BOARDING = 1, P_LEAVING = 2 };

struct BoardState {
    Phase phase = P_NONE;
    uint64_t since = 0;
    uint16_t veh = 0;
    int8_t seat = 0;
    uint64_t outAt = 0;      // leaving: when the ped was first seen out of the vehicle
    uint16_t refused = 0;    // a vehicle we gave up animating into (no new boarding into it until the remote stops)
    bool leaveGaveUp = false;  // getting out timed out: the old way until its ped is out
};

struct BoardIn {
    bool enabled = true;     // enter_anim
    uint16_t seatedNet = 0;  // the VEHICLE node: where the remote sits (0 on foot)
    int8_t seatedSeat = 0;
    bool entering = false;   // the MOTION node: the remote is getting into enterNet, seat enterSeat
    uint16_t enterNet = 0;
    int8_t enterSeat = 0;
    bool vehExists = false;  // a copy of the vehicle it gets into (or sits in) exists here
    float dist = 1e9f;       // from its ped to that vehicle
    bool inTarget = false;   // its ped sits in that vehicle's seat here
    bool inAny = false;      // its ped is in some vehicle here
};

enum Act : uint8_t {
    A_NONE = 0,
    A_ENTER,       // TASK_ENTER_VEHICLE into veh/seat
    A_SEAT,        // SET_PED_INTO_VEHICLE now (gave up the animation)
    A_CANCEL,      // CLEAR_PED_TASKS: it changed its mind
    A_LEAVE,       // TASK_LEAVE_VEHICLE
    A_LEAVE_FAIL,  // still in after the time: the old way (TASK_LEAVE_ANY_VEHICLE)
    A_DONE,        // the phase ended normally (log only)
};

struct BoardOut {
    Act act = A_NONE;
    uint16_t veh = 0;
    int8_t seat = 0;
    bool hold = false;       // no walk order and no placing this frame
    const char* why = "";
};

struct BoardParams {
    float nearM = 10.f;      // start the animation only this near
    float farM = 15.f;       // and give up past this
    uint32_t enterMs = 6000, leaveMs = 4000;
    uint32_t settleMs = 600; // leaving: held this long after it is out, so the walk does not drag it off at once
};

inline BoardOut boardStep(const BoardParams& k, BoardState& s, const BoardIn& in, uint64_t now) {
    BoardOut o;
    if (!in.entering && !in.seatedNet) s.refused = 0;
    if (!in.inAny) s.leaveGaveUp = false;
    switch (s.phase) {
    case P_NONE:
        if (!in.enabled) return o;
        if (in.entering && in.enterNet && !in.inTarget && !in.inAny && in.vehExists && in.dist < k.nearM &&
            s.refused != in.enterNet) {
            s.phase = P_BOARDING;
            s.since = now;
            s.veh = in.enterNet;
            s.seat = in.enterSeat;
            o.act = A_ENTER;
            o.veh = s.veh;
            o.seat = s.seat;
            o.hold = true;
            o.why = "getting in near the car";
            return o;
        }
        if (!in.seatedNet && !in.entering && in.inAny && !s.leaveGaveUp) {
            s.phase = P_LEAVING;
            s.since = now;
            s.outAt = 0;
            o.act = A_LEAVE;
            o.hold = true;
            o.why = "got out";
            return o;
        }
        return o;
    case P_BOARDING: {
        o.veh = s.veh;
        o.seat = s.seat;
        if (in.inTarget || (in.inAny && in.seatedNet == s.veh)) {
            s.phase = P_NONE;
            o.act = A_DONE;
            o.why = "sat down with the animation";
            return o;
        }
        bool stillWants = (in.entering && in.enterNet == s.veh) || in.seatedNet == s.veh;
        if (!stillWants) {
            s.phase = P_NONE;
            o.act = A_CANCEL;
            o.why = in.seatedNet ? "it sits in another vehicle" : "it stopped getting in";
            return o;
        }
        const char* giveUp = !in.vehExists ? "the vehicle is gone" : in.dist > k.farM ? "too far from the vehicle"
                           : now - s.since >= k.enterMs ? "took too long" : nullptr;
        if (giveUp) {
            s.phase = P_NONE;
            s.refused = s.veh;
            o.why = giveUp;
            if (in.seatedNet == s.veh && in.vehExists) {
                o.act = A_SEAT;
                o.seat = in.seatedSeat;
            } else {
                o.act = A_CANCEL;  // not seated yet by its sender: no animation; seated when the VEHICLE node says
            }
            return o;
        }
        // The seat the sender is trying may change while it walks round (the passenger side): follow it.
        if (in.entering && in.enterNet == s.veh && in.enterSeat != s.seat) {
            s.seat = in.enterSeat;
            o.act = A_ENTER;
            o.seat = s.seat;
            o.why = "another seat";
        }
        o.hold = true;
        return o;
    }
    case P_LEAVING: {
        if (in.seatedNet || in.entering) {  // back in (or into another): the usual seating
            s.phase = P_NONE;
            o.act = A_DONE;
            o.why = "got back in";
            return o;
        }
        if (!in.inAny) {
            if (!s.outAt) s.outAt = now;
            if (now - s.outAt >= k.settleMs) {
                s.phase = P_NONE;
                o.act = A_DONE;
                o.why = "out with the animation";
                return o;
            }
            o.hold = true;
            return o;
        }
        if (now - s.since >= k.leaveMs) {
            s.phase = P_NONE;
            s.leaveGaveUp = true;
            o.act = A_LEAVE_FAIL;
            o.why = "still in after the time";
            return o;
        }
        o.hold = true;
        return o;
    }
    }
    return o;
}

// ---- seats ------------------------------------------------------------------------------------
// occupied[i] is seat i - 1 (index 0 the driver, -1): the first free one, from the driver on; -2 when none.
inline int firstFreeSeat(const std::vector<bool>& occupied, int except = -2) {
    for (size_t i = 0; i < occupied.size(); ++i) {
        int seat = static_cast<int>(i) - 1;
        if (seat != except && !occupied[i]) return seat;
    }
    return -2;
}

// ---- wire --------------------------------------------------------------------------------------
// NODE_MOTION (6): u8 motion, u8 bits (0 ducking, 1 getting into a vehicle), u16 that vehicle's net id, i8 its seat.
constexpr uint8_t NODE_MOTION = 6;
// NODE_CONTROLS (7), on a vehicle: i8 steering (-127 left .. 127 right as the game reads it), u8 throttle, u8 brake,
// u8 handbrake (0..255).
constexpr uint8_t NODE_CONTROLS = 7;
// EVENT_MELEE (5): u8 phase (1 starts or changes target, 0 ends), u16 target's net id (0: no one, the air), u64
// weapon, f32 x y z where we are.
constexpr uint8_t EVENT_MELEE = 5;

enum : uint8_t { MB_DUCK = 1, MB_ENTERING = 2 };

struct MotionNode {
    uint8_t motion = 0, bits = 0;
    uint16_t enterNet = 0;
    int8_t enterSeat = 0;
    bool operator==(const MotionNode& o) const {
        return motion == o.motion && bits == o.bits && enterNet == o.enterNet && enterSeat == o.enterSeat;
    }
    bool operator!=(const MotionNode& o) const { return !(*this == o); }
};

inline std::vector<uint8_t> motionData(const MotionNode& m) {
    return {m.motion, m.bits, static_cast<uint8_t>(m.enterNet & 0xFF), static_cast<uint8_t>(m.enterNet >> 8),
            static_cast<uint8_t>(m.enterSeat)};
}
inline bool readMotion(const std::vector<uint8_t>& d, MotionNode& m) {
    if (d.size() < 2) return false;
    m = MotionNode{};
    m.motion = d[0];
    m.bits = d[1];
    if (d.size() >= 5) {
        m.enterNet = static_cast<uint16_t>(d[2] | d[3] << 8);
        m.enterSeat = static_cast<int8_t>(d[4]);
    }
    return true;
}

struct Controls {
    float steer = 0, throttle = 0, brake = 0, handbrake = 0;  // -1..1, 0..1, 0..1, 0..1
};
inline uint8_t unit8(float v) { return static_cast<uint8_t>(std::lround((v < 0 ? 0 : v > 1 ? 1 : v) * 255.f)); }
inline std::vector<uint8_t> controlsData(const Controls& c) {
    float s = c.steer < -1 ? -1 : c.steer > 1 ? 1 : c.steer;
    return {static_cast<uint8_t>(static_cast<int8_t>(std::lround(s * 127.f))), unit8(c.throttle), unit8(c.brake),
            unit8(c.handbrake)};
}
inline bool readControls(const std::vector<uint8_t>& d, Controls& c) {
    if (d.size() < 4) return false;
    c.steer = static_cast<int8_t>(d[0]) / 127.f;
    c.throttle = d[1] / 255.f;
    c.brake = d[2] / 255.f;
    c.handbrake = d[3] / 255.f;
    return true;
}
// Worth sending again: a change a player would see (or 1 s passed, for a node lost with a late joiner: the server
// keeps the newest anyway).
inline bool controlsChanged(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    if (a.size() != b.size()) return true;
    if (std::abs(static_cast<int8_t>(a[0]) - static_cast<int8_t>(b[0])) > 3) return true;
    for (size_t i = 1; i < a.size(); ++i)
        if (std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i])) > 8) return true;
    return false;
}

struct Melee {
    uint8_t phase = 0;
    uint16_t target = 0;
    uint64_t weapon = 0;
    float pos[3] = {0, 0, 0};
};
inline std::vector<uint8_t> meleeData(const Melee& m) {
    std::vector<uint8_t> d(1 + 2 + 8 + 12);
    d[0] = m.phase;
    std::memcpy(d.data() + 1, &m.target, 2);
    std::memcpy(d.data() + 3, &m.weapon, 8);
    std::memcpy(d.data() + 11, m.pos, 12);
    return d;
}
inline bool readMelee(const std::vector<uint8_t>& d, Melee& m) {
    if (d.size() < 3) return false;
    m = Melee{};
    m.phase = d[0];
    std::memcpy(&m.target, d.data() + 1, 2);
    if (d.size() >= 11) std::memcpy(&m.weapon, d.data() + 3, 8);
    if (d.size() >= 23) std::memcpy(m.pos, d.data() + 11, 12);
    return true;
}

}  // namespace anim
