// Animation sync in the game: the ped guard, getting in and out of vehicles with the animation, the jump, the
// stances (down, ducking, climbing), punches, a remote car's steering and pedals, and the jack guard.
// The decisions that need no game are in anim.h (anim_test.exe checks them). Included by vimp.cpp inside its
// namespace, after the remotes and before drive(); every new thing can be turned off in vimp.ini.
#pragma once

// ---- game functions checked by their first bytes ------------------------------------------------
// Addresses in larp-image-b99f876b74d4a77f (the image this build runs as; preferred base 0x140000000). Each one is
// called only if its first 16 bytes are what the dump (game_scarlett_master.exe) has there.
struct GameFn {
    uint32_t rva;
    uint8_t head[16];
    const char* what;
};

bool headMatches(uintptr_t base, const GameFn& f) {
    __try {
        return std::memcmp(reinterpret_cast<const void*>(base + f.rva), f.head, 16) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readByte(uintptr_t a, uint8_t& v) {
    __try { v = *reinterpret_cast<const uint8_t*>(a); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

std::string headText(uintptr_t base, uint32_t rva) {
    std::string t;
    for (int i = 0; i < 16; ++i) {
        uint8_t b = 0;
        if (!readByte(base + rva + i, b)) return t + "??";
        char h[4];
        std::snprintf(h, sizeof h, "%02X ", b);
        t += h;
    }
    return t;
}

// ---- 1. ped guard --------------------------------------------------------------------------------
// A ped far away is kept in a simplified form without some of its parts (components). Several task natives read
// the part without checking it is there and close the game. The game looks a part up by the ped's id (the u32 at
// the ped's +0x9C; a ped's id has (id & 0x3E0000) == 0x60000): 0 means the ped has none. Before any order to a
// remote ped we look its parts up the same way; none of them: no order this frame.
const GameFn kPedParts[] = {
    {0x4DA10F0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1}, "tasks"},
    {0x4E59150, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1}, "clear tasks"},
    {0x4E371C0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x34, 0x81, 0xE1}, "give task"},
    {0x4EF6280, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1}, "give task 2"},
    {0x4F03110, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x23, 0x81, 0xE1}, "damage"},
    {0x50A16E0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x34, 0x81, 0xE1}, "clothes"},
};
constexpr int kPedOrderParts = 4;  // the first four: what an order (task, clear, give) reads
int g_pedGuard = -1;               // -1 not checked yet, 0 off, 1 on

uint64_t pedPart(uintptr_t base, int i, uint32_t id) {
    using Fn = uint64_t (*)(uint32_t);
    __try { return reinterpret_cast<Fn>(base + kPedParts[i].rva)(id); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// The ped's id (u32 at its +0x9C), 0 when it does not resolve.
uint32_t pedId(Ped p) {
    uintptr_t e = resolveEntity(&p);
    uint32_t id = 0;
    if (!e || !readU32(e + 0x9C, id)) return 0;
    return id;
}

// Once, with our own ped (which has every part): the functions are the dump's, and the id is a ped's.
void pedGuardInit(Ped me) {
    if (g_pedGuard >= 0) return;
    if (!g_cfg.pedGuard) {
        g_pedGuard = 0;
        logf("ped guard: off (ped_guard=0)");
        return;
    }
    uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!base) { g_pedGuard = 0; logf("ped guard: off (no game image)"); return; }
    for (const GameFn& f : kPedParts)
        if (!headMatches(base, f)) {
            g_pedGuard = 0;
            logf("ped guard: off: the %s lookup at +0x%X is not what the dump has (%s)", f.what, f.rva, headText(base, f.rva).c_str());
            return;
        }
    uint32_t id = pedId(me);
    if ((id & 0x3E0000) != 0x60000) {
        g_pedGuard = 0;
        logf("ped guard: off: our own ped's id 0x%08X is no ped id (+0x9C is not the id in this build?)", id);
        return;
    }
    std::string parts;
    for (int i = 0; i < 6; ++i) {
        uint64_t c = pedPart(base, i, id);
        char b[64];
        std::snprintf(b, sizeof b, " %s %s", kPedParts[i].what, c ? "yes" : "NO");
        parts += b;
        if (i < kPedOrderParts && !c) {
            g_pedGuard = 0;
            logf("ped guard: off: our own ped has no %s part (id 0x%08X)", kPedParts[i].what, id);
            return;
        }
    }
    g_pedGuard = 1;
    logf("ped guard: on (6 lookups match the dump; our ped id 0x%08X:%s)", id, parts.c_str());
}

// true: the ped can take orders (or the guard is off). `why` gets what it lacks.
bool pedOrdersOk(Ped p, const char** why = nullptr) {
    if (g_pedGuard != 1) return true;
    uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    uint32_t id = pedId(p);
    if (!id) { if (why) *why = "it does not resolve"; return false; }
    if ((id & 0x3E0000) != 0x60000) { if (why) *why = "its id is no ped id"; return false; }
    for (int i = 0; i < kPedOrderParts; ++i)
        if (!pedPart(base, i, id)) {
            if (why) *why = kPedParts[i].what;
            return false;
        }
    return true;
}

// A remote ped, once a frame before any order: logged when it changes. Not ok: only placed (an entity call, no
// part read) when far off its pose.
bool remoteOrdersOk(uint16_t id, Remote& rm, uint64_t now) {
    const char* why = "";
    bool ok = pedOrdersOk(rm.ped, &why);
    if (ok == !rm.guardBlocked) return ok;
    rm.guardBlocked = !ok;
    if (!ok) {
        ++rm.guardBlocks;
        logf("ped guard: player %u (%s) cannot take orders (no %s part: simplified, far?): none until it can (time %d)", id,
             rm.name.c_str(), why, rm.guardBlocks);
        bb(id, "guard-block");
    } else {
        logf("ped guard: player %u (%s) takes orders again", id, rm.name.c_str());
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
    }
    (void)now;
    return ok;
}

// ---- 2. getting in and out with the animation -------------------------------------------------
// The network id of a vehicle of this game (a remote's copy, or ours with an id); 0: none.
uint16_t netOfVehicle(Vehicle v) {
    if (!v.valid()) return 0;
    for (auto& [n, rm] : g_remotes)
        if (rm.kind == ENTITY_VEHICLE && rm.spawned && rm.ped == v && n < 0xFF00) return n;
    for (auto& [l, mv] : g_myVehicles)
        if (mv.veh == v) return mv.net;
    return 0;
}

float distTo(Entity a, Entity b) {
    Vector3 p = ENTITY::GET_ENTITY_COORDS(a, FALSE), q = ENTITY::GET_ENTITY_COORDS(b, FALSE);
    return std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z));
}

// Once a frame for a remote player: true while its getting in or out plays (no walk order, no placing, no seating).
bool boardRemote(uint16_t id, Remote& rm, uint64_t now) {
    static const anim::BoardParams k;
    anim::BoardIn in;
    in.enabled = g_cfg.enterAnim;
    in.seatedNet = rm.vehNet;
    in.seatedSeat = rm.seat;
    // A MOTION node older than 3 s says nothing about getting in now (its sender may have gone quiet).
    bool fresh = rm.haveMotion && now - rm.motionAt < 3000;
    in.entering = fresh && (rm.motion.bits & anim::MB_ENTERING) && rm.motion.enterNet;
    in.enterNet = rm.motion.enterNet;
    in.enterSeat = rm.motion.enterSeat;
    uint16_t target = rm.board.phase == anim::P_BOARDING ? rm.board.veh : in.entering ? in.enterNet : rm.vehNet;
    Vehicle v = vehicleFor(target);
    in.vehExists = v.valid() && ENTITY::DOES_ENTITY_EXIST(v);
    in.dist = in.vehExists ? distTo(rm.ped, v) : 1e9f;
    in.inAny = PED::IS_PED_IN_ANY_VEHICLE(rm.ped, FALSE, FALSE, FALSE);
    in.inTarget = in.vehExists && PED::IS_PED_IN_VEHICLE(rm.ped, v, FALSE, FALSE, FALSE);
    if (rm.board.phase == anim::P_NONE && !in.entering && !(in.inAny && !rm.vehNet)) {  // the usual case
        if (!rm.vehNet) rm.board.refused = 0;
        if (!in.inAny) rm.board.leaveGaveUp = false;
        return false;
    }
    anim::BoardOut o = anim::boardStep(k, rm.board, in, now);
    if (o.act == anim::A_NONE) return o.hold;
    const char* guardWhy = "";
    bool canOrder = pedOrdersOk(rm.ped, &guardWhy);
    switch (o.act) {
    case anim::A_ENTER: {
        // Someone else sits in that seat here (us, or another copy): the animation would pull them out.
        Entity sitting = pedInSeat(vehicleFor(o.veh), o.seat);
        if (sitting.valid() && sitting != rm.ped) {
            logf("enter anim: player %u (%s) gets into seat %d of vehicle %u, taken here: no animation (seated when its "
                 "VEHICLE node says)", id, rm.name.c_str(), o.seat, o.veh);
            rm.board = anim::BoardState{};
            rm.board.refused = o.veh;
            return false;
        }
        if (!canOrder) {
            logf("enter anim: player %u (%s) cannot take orders (no %s part): no animation into vehicle %u", id, rm.name.c_str(),
                 guardWhy, o.veh);
            rm.board = anim::BoardState{};
            rm.board.refused = o.veh;
            return false;
        }
        bb(id, "enter-vehicle", nullptr, static_cast<float>(o.seat));
        TASK::TASK_ENTER_VEHICLE(rm.ped, vehicleFor(o.veh), 20000, o.seat, 2.0f, 1);
        logf("enter anim: player %u (%s) TASK_ENTER_VEHICLE into vehicle %u seat %d, %.1f m away (%s)", id, rm.name.c_str(), o.veh,
             o.seat, in.dist, o.why);
        rm.follow.lastIssued = 0;
        return true;
    }
    case anim::A_SEAT: {
        Vehicle sv = vehicleFor(rm.vehNet);
        if (sv.valid() && canOrder) {
            bb(id, "enter-seat-now", nullptr, static_cast<float>(rm.seat));
            PED::SET_PED_INTO_VEHICLE(rm.ped, sv, rm.seat);
        }
        rm.lastSeatTry = now;
        logf("enter anim: player %u (%s) gave up the animation (%s): put in vehicle %u seat %d", id, rm.name.c_str(), o.why, rm.vehNet,
             rm.seat);
        return false;
    }
    case anim::A_CANCEL:
        if (canOrder) {
            bb(id, "enter-cancel");
            TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        }
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
        logf("enter anim: player %u (%s) stops getting into vehicle %u (%s)", id, rm.name.c_str(), o.veh, o.why);
        return false;
    case anim::A_LEAVE: {
        Vehicle cur = vh::invoke<Entity>(0xE5D157829F6B52FEull, rm.ped, FALSE);  // GET_VEHICLE_PED_IS_USING
        if (!canOrder || !cur.valid()) {
            rm.board.phase = anim::P_NONE;
            rm.board.leaveGaveUp = true;
            logf("leave anim: player %u (%s) cannot be told to get out (%s): the old way", id, rm.name.c_str(),
                 cur.valid() ? guardWhy : "no vehicle");
            return false;
        }
        bb(id, "leave-vehicle", nullptr, static_cast<float>(g_cfg.leaveFlags));
        TASK::TASK_LEAVE_VEHICLE(rm.ped, cur, g_cfg.leaveFlags, Entity{}, 0, 0);
        logf("leave anim: player %u (%s) TASK_LEAVE_VEHICLE flags %d", id, rm.name.c_str(), g_cfg.leaveFlags);
        return true;
    }
    case anim::A_LEAVE_FAIL:
        logf("leave anim: player %u (%s) still in after 4 s (flags %d): the old way (TASK_LEAVE_ANY_VEHICLE)", id, rm.name.c_str(),
             g_cfg.leaveFlags);
        rm.leaving = 0;
        return false;
    case anim::A_DONE: {
        Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        Pose p;
        float off = 0;
        if (poseAt(rm, renderTime(rm, now), p)) off = std::hypot(p.pos[0] - c.x, p.pos[1] - c.y);
        logf("%s anim: player %u (%s) %s after %llu ms, %.1f m from its pose", o.why[0] == 'o' ? "leave" : "enter", id,
             rm.name.c_str(), o.why, (unsigned long long)(now - rm.board.since), off);
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
        if (std::string(o.why) == "sat down with the animation") rm.lastSeatTry = now;
        return false;
    }
    default:
        return o.hold;
    }
}

// What we are getting into, for our MOTION node: (vehicle net, seat), or false.
bool ourEntering(Ped me, uint16_t& net, int8_t& seat) {
    static bool broken = false;
    if (broken) return false;
    Vehicle v;
    int s = -3;
    if (!guardedEntering(me, v, s)) {
        broken = true;
        logf("motion: GET_VEHICLE_PED_IS_ENTERING failed; getting in is not sent");
        return false;
    }
    if (!v.valid() || s < -1 || s > 14) return false;
    net = netOfVehicle(v);
    seat = static_cast<int8_t>(s);
    return net != 0;
}

// ---- 3 and 4. our motion and jump ---------------------------------------------------------------
anim::JumpDetector g_jump;
anim::MotionNode g_motionSent;
bool g_motionSentOnce = false;
uint64_t g_motionSentAt = 0;

// Every pose (20 Hz): the jump (its edge is the EVENT_JUMP), the motion node when it changes (at most 10 a second).
// Returns the pose flags with the jump flag as the detector says.
uint8_t ourMotion(Ped me, uint8_t flags, float vz, uint64_t now, bool& jumped) {
    g_jump.vz = g_cfg.jumpVz;
    bool inVeh = (flags & F_VEHICLE) != 0;
    bool native = (flags & F_JUMP) != 0;
    jumped = g_jump.step(now, native, vz, !inVeh, (flags & F_CLIMB) != 0);
    if (jumped)
        logf("jump: ours starts (%s, rising %.1f m/s)", native ? "IS_PED_JUMPING" : "rising fast", vz);
    flags = static_cast<uint8_t>(g_jump.held ? flags | F_JUMP : flags & ~F_JUMP);
    anim::MotionIn s;
    s.dead = ENTITY::IS_ENTITY_DEAD(me);
    s.inVehicle = inVeh;
    s.ragdoll = PED::IS_PED_RAGDOLL(me);
    s.climbing = (flags & F_CLIMB) != 0;
    s.swimming = (flags & F_SWIM) != 0;
    s.jumping = g_jump.held;
    s.falling = PED::IS_PED_FALLING(me);
    s.gait = flags & GAIT_MASK;
    anim::MotionNode m;
    m.motion = anim::motionOf(s);
    if (flags & F_DUCK) m.bits |= anim::MB_DUCK;
    if (!inVeh) {
        uint16_t net = 0;
        int8_t seat = 0;
        if (ourEntering(me, net, seat)) {
            m.bits |= anim::MB_ENTERING;
            m.enterNet = net;
            m.enterSeat = seat;
        }
    }
    static uint8_t loggedMotion = 0;
    if (m.motion != loggedMotion && (m.motion >= anim::M_JUMP || loggedMotion >= anim::M_JUMP)) {
        if (m.motion >= anim::M_JUMP) logf("motion: ours %s", anim::motionName(m.motion));
        loggedMotion = m.motion;
    } else if (m.motion < anim::M_JUMP) {
        loggedMotion = m.motion;
    }
    if (g_myId >= 0 && (!g_motionSentOnce || m != g_motionSent) && now - g_motionSentAt >= 100) {
        if ((m.bits & anim::MB_ENTERING) != (g_motionSent.bits & anim::MB_ENTERING) || m.enterNet != g_motionSent.enterNet)
            logf("motion: %s", (m.bits & anim::MB_ENTERING) ? ("getting into vehicle " + std::to_string(m.enterNet) + " seat " +
                                                              std::to_string(m.enterSeat)).c_str()
                                                           : "not getting into a vehicle");
        pushNode(static_cast<uint16_t>(g_myId), anim::NODE_MOTION, anim::motionData(m));
        g_motionSent = m;
        g_motionSentOnce = true;
        g_motionSentAt = now;
    }
    auto mirror = g_remotes.find(kMirrorId);
    if (mirror != g_remotes.end()) {
        mirror->second.motion = m;
        mirror->second.motion.bits &= static_cast<uint8_t>(~anim::MB_ENTERING);  // the mirror's cars are other entities
        mirror->second.haveMotion = true;
        mirror->second.motionAt = now;
    }
    return flags;
}

// The new jump (jump_mode=15): the walk animation at its normal rate and TASK_JUMP(ped, 0), with no clearing first:
// the copy keeps its run (the old ways jumped only while running). Then jump_hold_ms with no walk order or placing.
void jumpWay15(uint16_t id, Remote& rm) {
    if (!pedOrdersOk(rm.ped)) {
        logf("jump: player %u (%s) cannot take orders now: no jump", id, rm.name.c_str());
        return;
    }
    PED::SET_PED_MOVE_RATE_OVERRIDE(rm.ped, 1.0f);
    TASK::TASK_JUMP(rm.ped, FALSE);
}

// ---- 4. stances: down (ragdoll, a long fall), ducking, climbing --------------------------------
// true while a stance plays (no walk order, no placing). Each one is off by default (down_sync, duck_sync,
// climb_sync; stance_sync=1 all three).
bool stanceRemote(uint16_t id, Remote& rm, const Pose& p, uint64_t now) {
    if (!rm.haveMotion || id == kMirrorId) return false;
    uint8_t m = rm.motion.motion;
    bool ducking = (rm.motion.bits & anim::MB_DUCK) != 0;
    float speed = std::hypot(p.vel[0], p.vel[1]);
    if (m == anim::M_FALL) {
        if (!rm.fallSince) rm.fallSince = now;
    } else {
        rm.fallSince = 0;
    }
    bool downNow = m == anim::M_RAGDOLL || (rm.fallSince && now - rm.fallSince > 1000);
    auto clearTo = [&](uint8_t st, const char* why) {
        logf("stance: player %u (%s) %s", id, rm.name.c_str(), why);
        rm.stance = st;
        rm.stanceAt = now;
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
    };
    // Down.
    if (rm.stance == 1) {
        if (downNow) return true;
        if (pedOrdersOk(rm.ped)) {
            bb(id, "get-up");
            vh::invoke<void>(0x1E908484004ADF5Cull, rm.ped, 0);  // _TASK_KNOCKED_OUT_SET_DURATION
            TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
            PED::SET_PED_CAN_RAGDOLL(rm.ped, g_cfg.ragdoll ? TRUE : FALSE);
        }
        clearTo(0, "gets up (knocked out ended, ragdoll back as ragdoll= says)");
        return false;
    }
    if (g_cfg.downSync && downNow && rm.stance == 0) {
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "knocked-out");
        PED::SET_PED_CAN_RAGDOLL(rm.ped, TRUE);
        TASK::TASK_KNOCKED_OUT(rm.ped, -1, TRUE);
        clearTo(1, m == anim::M_RAGDOLL ? "goes down (ragdoll): TASK_KNOCKED_OUT" : "goes down (falling over 1 s): TASK_KNOCKED_OUT");
        return true;
    }
    // Climbing: TASK_CLIMB on its start, then left alone 1.5 s.
    if (rm.stance == 3) {
        if (now - rm.stanceAt < 1500) return true;
        clearTo(0, "climb done");
        return false;
    }
    if (g_cfg.climbSync && m == anim::M_CLIMB && rm.prevMotion != anim::M_CLIMB) {
        rm.prevMotion = m;
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "climb");
        TASK::TASK_CLIMB(rm.ped, FALSE);
        clearTo(3, "climbs: TASK_CLIMB");
        return true;
    }
    rm.prevMotion = m;
    // Ducking while still: TASK_DUCK 2.6 s, renewed every 2 s; cleared when it stands up or moves.
    // duck_moving=slide: crouched and moving too, the copy stays ducked and is slid along its pose (this build names no
    // native for a crouched walk). Default: only while still, as before.
    bool duckStill = ducking && m <= anim::M_WALK && (speed < 0.3f || (g_cfg.duckMoving && speed < 3.0f));
    if (rm.stance == 2) {
        if (!duckStill) {
            if (pedOrdersOk(rm.ped)) {
                bb(id, "duck-end");
                TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
            }
            clearTo(0, "stands up");
            return false;
        }
        if (now >= rm.duckRenew && pedOrdersOk(rm.ped)) {
            TASK::TASK_DUCK(rm.ped, 2600);
            rm.duckRenew = now + 2000;
        }
        if (g_cfg.duckMoving && speed >= 0.3f) {
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
            ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
        }
        return true;
    }
    if (g_cfg.duckSync && duckStill) {
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "duck");
        TASK::TASK_DUCK(rm.ped, 2600);
        rm.duckRenew = now + 2000;
        clearTo(2, "ducks: TASK_DUCK 2600 ms");
        return true;
    }
    return false;
}

// ---- 5. punches ---------------------------------------------------------------------------------
// Ours: when we start or stop a melee fight (IS_PED_IN_MELEE_COMBAT) or change whom we fight, an EVENT_MELEE with
// the target's net id (0: no one we know), our weapon and where we are. Checked 10 times a second.
// While a fight lasts, it is said again every 4 s: a receiver ends a fight it heard nothing of for 8 s, and a hold of
// 9 s was ended there before its real end came (12-12, 11:34).
struct OurMelee { bool on = false; uint16_t target = 0; uint64_t last = 0; bool broken = false; int sent = 0; uint64_t saidAt = 0; } g_melee;

bool guardedMelee(Ped me, bool& in, Entity& target) {
    __try {
        in = PED::IS_PED_IN_MELEE_COMBAT(me) != FALSE;
        target = in ? PED::GET_MELEE_TARGET_FOR_PED(me) : Entity{};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint16_t netOfPed(Entity e) {
    if (!e.valid()) return 0;
    if (e == PLAYER::PLAYER_PED_ID()) return g_myId >= 0 ? static_cast<uint16_t>(g_myId) : 0;
    for (auto& [n, rm] : g_remotes)
        if (rm.kind == ENTITY_PLAYER && rm.spawned && rm.ped == e && n != kMirrorId) return n;
    return 0;
}

void meleeOurs(Ped me, uint64_t now) {
    if (g_melee.broken || g_myId < 0 || now - g_melee.last < 100) return;
    g_melee.last = now;
    bool in = false;
    Entity t{};
    if (!guardedMelee(me, in, t)) {
        g_melee.broken = true;
        logf("melee: IS_PED_IN_MELEE_COMBAT / GET_MELEE_TARGET_FOR_PED failed (guarded): punches are not sent");
        return;
    }
    uint16_t target = in ? netOfPed(t) : 0;
    bool again = in && g_melee.on && target == g_melee.target && now - g_melee.saidAt >= 4000;
    if (!again && in == g_melee.on && (!in || target == g_melee.target)) return;
    g_melee.saidAt = now;
    anim::Melee m;
    m.phase = in ? 1 : 0;
    m.target = target;
    m.weapon = currentWeapon(me);
    Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    m.pos[0] = c.x;
    m.pos[1] = c.y;
    m.pos[2] = c.z;
    pushEvent(anim::EVENT_MELEE, anim::meleeData(m), now);
    ++g_melee.sent;
    if (again) return;  // the same fight, said again: no log line
    logf("melee: ours %s, target %s (entity %s), weapon 0x%llX", in ? (g_melee.on ? "changes target" : "starts") : "ends",
         target ? ("#" + std::to_string(target)).c_str() : "none", t.valid() ? "known" : "none", (unsigned long long)m.weapon);
    g_melee.on = in;
    g_melee.target = target;
}

// A remote's EVENT_MELEE (played on its timeline).
void meleeEvent(uint16_t id, Remote& rm, const std::vector<uint8_t>& d, uint64_t now) {
    anim::Melee m;
    if (!anim::readMelee(d, m)) return;
    if (rm.meleeOn && m.phase && m.target == rm.melee.target) {  // the same fight, said again (every 4 s): still on
        rm.meleeAt = now;
        return;
    }
    rm.meleeFacedSaid = false;
    logf("melee: player %u (%s) %s, target %s, weapon 0x%llX%s", id, rm.name.c_str(), m.phase ? "fights" : "stops fighting",
         m.target ? ("#" + std::to_string(m.target) + (m.target == g_myId ? " (us)" : "")).c_str() : "none",
         (unsigned long long)m.weapon, g_cfg.meleeSync ? "" : " (melee_sync=0: not played)");
    bool was = rm.meleeOn;
    rm.melee = m;
    rm.meleeOn = m.phase != 0;
    rm.meleeAt = now;
    if (was && !rm.meleeOn && g_cfg.meleeSync && rm.meleeTasked) {
        if (pedOrdersOk(rm.ped)) {
            bb(id, "melee-end");
            TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        }
        rm.meleeTasked = 0;
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
        logf("melee: player %u (%s) tasks cleared: it follows its pose again", id, rm.name.c_str());
    }
    if (!rm.meleeOn) rm.meleeTasked = 0;
}

// While a remote fights a player we know: TASK_COMBAT_PED at that player, renewed every 2 s at most; no walk order
// meanwhile. Off by default (melee_sync=1): it is the game's own fighting, which may hurt for real.
bool meleeRemote(uint16_t id, Remote& rm, uint64_t now) {
    if (!g_cfg.meleeSync || !rm.meleeOn || !rm.melee.target) return false;
    if (now - rm.meleeAt > 8000) {  // no news for 8 s: its end was lost (or it left)
        rm.meleeOn = false;
        if (rm.meleeTasked && pedOrdersOk(rm.ped)) TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        rm.meleeTasked = 0;
        rm.follow.lastIssued = 0;
        logf("melee: player %u (%s) no news for 8 s: stops fighting here", id, rm.name.c_str());
        return false;
    }
    Entity target{};
    if (rm.melee.target == g_myId) target = PLAYER::PLAYER_PED_ID();
    else {
        auto f = g_remotes.find(rm.melee.target);
        if (f != g_remotes.end() && f->second.kind == ENTITY_PLAYER && f->second.spawned) target = f->second.ped;
    }
    if (!target.valid() || !ENTITY::DOES_ENTITY_EXIST(target)) return false;
    // melee_at_us=0 (default): a copy fighting us is not given the game's fighting AI. In a session of 12-12 (11:33)
    // such an AI grabbed a player and killed him for real, while its player was only holding him; copy_hit_guard
    // gives health back but cannot undo a death. Their real blows still come as HURT. The copy faces us and goes on
    // following its pose. A fight between two copies is still played (it hurts no one real). 1: the AI, as before.
    if (rm.melee.target == g_myId && !g_cfg.meleeAtUs) {
        if (rm.meleeTasked && pedOrdersOk(rm.ped)) TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        rm.meleeTasked = 0;
        Vector3 a = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE), b = ENTITY::GET_ENTITY_COORDS(target, FALSE);
        if (std::hypot(b.x - a.x, b.y - a.y) < 4.0f)
            ENTITY::SET_ENTITY_HEADING(rm.ped, std::atan2(-(b.x - a.x), b.y - a.y));  // radians in this build
        if (!rm.meleeFacedSaid) {
            rm.meleeFacedSaid = true;
            logf("melee: player %u (%s) fights us: its copy faces us, no fighting AI here (melee_at_us=0); its hits come as HURT",
                 id, rm.name.c_str());
        }
        return false;
    }
    if (rm.meleeTasked && now - rm.meleeTasked < 2000) return true;
    if (!pedOrdersOk(rm.ped)) return false;
    bb(id, "combat", nullptr, static_cast<float>(rm.melee.target));
    TASK::TASK_COMBAT_PED(rm.ped, target, 0, 0, 0, 0);
    logf("melee: player %u (%s) TASK_COMBAT_PED at #%u%s (%s)", id, rm.name.c_str(), rm.melee.target,
         rm.melee.target == g_myId ? " (us)" : "", rm.meleeTasked ? "renewed" : "first");
    rm.meleeTasked = now;
    return true;
}

// ---- 6. a remote car's steering and pedals ----------------------------------------------------
// The game keeps a vehicle's controls in a store, looked up by the vehicle's id (u32 at its +0x9C). With the
// script lock held: the vehicle object from its reference, its store, and a float per control key (a joaat << 32).
// Ours are read and sent (car_controls_send=1). On the copies of the others': car_controls=1 writes them all,
// car_controls=bias writes only SET_VEHICLE_STEER_BIAS, 0 nothing.
const GameFn kCarFns[] = {
    {0x4B40, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x69, 0x1C, 0x48}, "script lock"},
    {0x4D9DAB0, {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF}, "script unlock"},
    {0xD35050, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85, 0xC0, 0x74, 0x1E, 0x48}, "vehicle from reference"},
    {0x4EC2D10, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1}, "controls store"},
    {0x54943E0, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89, 0xCF, 0x8B, 0x49, 0x1C, 0x48, 0xBE, 0x00}, "read steering"},
    {0x4EC2DA0, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xD6, 0x4C, 0x89, 0xC2, 0x4C}, "read control"},
    {0x5299A50, {0x48, 0x83, 0xEC, 0x38, 0x8B, 0x44, 0x24, 0x60, 0x4D, 0x8B, 0x10, 0x4C, 0x8D, 0x44, 0x24, 0x30}, "write control"},
};
constexpr uint32_t kScriptLockRva = 0xAAD44E0;
constexpr uint64_t kKeySteer = 0x74D5E091ull << 32, kKeyThrottle = 0xEA0151DCull << 32, kKeyBrake = 0x0E83633Cull << 32,
                   kKeyHandbrake = 0x281E61A5ull << 32;
int g_carFns = -1;  // -1 not checked, 0 off, 1 ready
uintptr_t g_carBase = 0;
struct CtlVal { float v; uint32_t tag; };

bool carFnsReady() {
    if (g_carFns >= 0) return g_carFns == 1;
    g_carFns = 0;
    g_carBase = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_carBase) { logf("car controls: off (no game image)"); return false; }
    for (const GameFn& f : kCarFns)
        if (!headMatches(g_carBase, f)) {
            logf("car controls: off: the %s at +0x%X is not what the dump has (%s); nothing is called", f.what, f.rva,
                 headText(g_carBase, f.rva).c_str());
            return false;
        }
    g_carFns = 1;
    logf("car controls: the 7 functions match the dump");
    return true;
}

template <typename T> T carFn(int i) { return reinterpret_cast<T>(g_carBase + kCarFns[i].rva); }

bool scriptLock() {
    __try { carFn<void (*)(void*)>(0)(reinterpret_cast<void*>(g_carBase + kScriptLockRva)); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void scriptUnlock() {
    __try { carFn<void (*)(void*)>(1)(reinterpret_cast<void*>(g_carBase + kScriptLockRva)); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// The vehicle's controls store (0: none), with the lock held.
uint64_t carStore(Vehicle v) {
    __try {
        uintptr_t obj = carFn<uintptr_t (*)(const void*)>(2)(&v);
        if (!obj) return 0;
        uint32_t id = *reinterpret_cast<const uint32_t*>(obj + 0x9C);
        return carFn<uint64_t (*)(uint32_t)>(3)(id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return ~0ull;
    }
}

bool carRead(uint64_t store, anim::Controls& c) {
    __try {
        c.steer = carFn<float (*)(uint64_t)>(4)(store);
        auto rd = carFn<void (*)(uint64_t, CtlVal*, uint64_t)>(5);
        CtlVal t{0, 1}, b{0, 1}, h{0, 1};
        rd(store, &t, kKeyThrottle);
        rd(store, &b, kKeyBrake);
        rd(store, &h, kKeyHandbrake);
        c.throttle = t.tag == 0 ? t.v : 0;
        c.brake = b.tag == 0 ? b.v : 0;
        c.handbrake = h.tag == 0 ? h.v : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool carWrite(uint64_t store, const anim::Controls& c) {
    __try {
        auto wr = carFn<void (*)(uint64_t, uint64_t, const CtlVal*, uint32_t, uint32_t)>(6);
        CtlVal s{c.steer, 0}, t{c.throttle, 0}, b{c.brake, 0}, h{c.handbrake, 0};
        wr(store, kKeySteer, &s, 1, 0);
        wr(store, kKeyThrottle, &t, 1, 0);
        wr(store, kKeyBrake, &b, 1, 0);
        wr(store, kKeyHandbrake, &h, 1, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void carControlsBroken(const char* what) {
    g_carFns = 0;
    logf("car controls: %s failed (guarded): off for this session", what);
}

// Ours, as the driver of a car with a network id: read 10 times a second, sent when they change and once a second
// besides (NODE_CONTROLS; a copy takes them for 2 s). Whatever car_controls says: that is about the others' copies
// here, and theirs may want ours.
void carControlsOurs(Ped me, uint64_t now) {
    static uint64_t last = 0, lastSent = 0, lastLog = 0;
    static std::vector<uint8_t> sent;
    static uint16_t sentFor = 0;
    static int said = 0, slow = 0;
    if (!said) {
        said = 1;
        const char* copies = g_cfg.carControls == 1 ? "1" : g_cfg.carControls == 2 ? "bias" : "0";
        if (!g_cfg.carControlsSend)
            logf("car controls: sending off: car_controls_send=0 (copies: car_controls=%s)", copies);
        else if (carFnsReady())
            logf("car controls: on (sending ours; copies: car_controls=%s)", copies);
    }
    if (!g_cfg.carControlsSend || g_myId < 0 || now - last < 100) return;
    last = now;
    if (!PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) return;
    Vehicle v = vh::invoke<Entity>(0xE5D157829F6B52FEull, me, FALSE);  // GET_VEHICLE_PED_IS_USING
    if (!v.valid() || pedInSeat(v, -1) != me) return;
    uint16_t net = 0;
    for (auto& [l, mv] : g_myVehicles)
        if (mv.veh == v) net = mv.net;
    if (!net || !carFnsReady()) return;
    uint64_t began = nowMs();
    if (!scriptLock()) return carControlsBroken("the script lock");
    uint64_t store = carStore(v);
    anim::Controls c;
    bool ok = store && store != ~0ull && carRead(store, c);
    scriptUnlock();
    // A read that holds the game up is worse than wheels that do not turn on the copies.
    slow = nowMs() - began > 50 ? slow + 1 : 0;
    if (slow >= 3) {
        g_cfg.carControlsSend = false;
        logf("car controls: sending off for this session: reading ours took over 50 ms 3 times in a row");
        return;
    }
    if (store == ~0ull) return carControlsBroken("the vehicle's store lookup");
    if (!ok) {
        if (store) carControlsBroken("reading our controls");
        return;
    }
    std::vector<uint8_t> d = anim::controlsData(c);
    if (net != sentFor || anim::controlsChanged(d, sent) || now - lastSent >= 1000) {
        pushControls(net, d);
        sent = d;
        sentFor = net;
        lastSent = now;
    }
    if (now - lastLog >= 1000) {
        lastLog = now;
        logf("car controls: ours (vehicle %u) steer %.2f throttle %.2f brake %.2f handbrake %.2f", net, c.steer, c.throttle, c.brake,
             c.handbrake);
    }
}

// A remote car's copy, every frame: its driver's controls while they are fresh (2 s).
void carControlsRemote(uint16_t id, Remote& rm, uint64_t now) {
    if (!g_cfg.carControls || !rm.controlsAt || now - rm.controlsAt > 2000 || !ENTITY::DOES_ENTITY_EXIST(rm.ped)) return;
    static uint64_t lastLog = 0;
    bool log = now - lastLog >= 1000;
    if (g_cfg.carControls == 2) {
        vh::invoke<void>(0x1611B03C7B2551EEull, rm.ped, rm.controls.steer);  // SET_VEHICLE_STEER_BIAS
        if (log) {
            lastLog = now;
            logf("car controls: vehicle %u steer bias %.2f (SET_VEHICLE_STEER_BIAS)", id, rm.controls.steer);
        }
        return;
    }
    if (!carFnsReady()) return;
    if (!scriptLock()) return carControlsBroken("the script lock");
    uint64_t store = carStore(rm.ped);
    bool ok = store && store != ~0ull && carWrite(store, rm.controls);
    anim::Controls back;
    bool readBack = ok && log && carRead(store, back);
    scriptUnlock();
    if (store == ~0ull) return carControlsBroken("the vehicle's store lookup");
    if (store && !ok) return carControlsBroken("writing a copy's controls");
    if (log) {
        lastLog = now;
        if (!store) logf("car controls: vehicle %u has no controls store", id);
        else
            logf("car controls: vehicle %u written steer %.2f throttle %.2f brake %.2f handbrake %.2f%s", id, rm.controls.steer,
                 rm.controls.throttle, rm.controls.brake, rm.controls.handbrake,
                 readBack ? (" | read back steer " + std::to_string(back.steer)).c_str() : "");
    }
}

// ---- 7. jack guard ----------------------------------------------------------------------------
// 4 times a second: getting into a seat where another player's copy sits would pull them out (here; they would
// pop back in, and we would sit in their seat). We stop, and go for the first free seat instead: with a server that
// checks seats, by getting in again with the animation (seatStep asks the server for that seat as usual); with an
// older one, put straight in. No free seat: we only stop. Once per try.
struct JackTry { Vehicle veh; int seat = -3; uint64_t at = 0; } g_jack;

// Checked every frame, before seatStep, so the server is never asked for the taken seat; true for 600 ms after we
// acted: seatStep waits (the game may still name the taken seat a frame or two), then asks for the new one.
bool jackGuard(Ped me, uint64_t now) {
    static bool broken = false;
    if (!g_cfg.jackGuard || broken || !me.valid()) return false;
    if (g_jack.at && now - g_jack.at < 600) return true;
    Vehicle v;
    int seat = -3;
    if (!guardedEntering(me, v, seat)) {
        broken = true;
        logf("jack guard: GET_VEHICLE_PED_IS_ENTERING failed: off");
        return false;
    }
    if (!v.valid() || seat < -1 || seat > 14) {
        g_jack = JackTry{};
        return false;
    }
    bool jackRefusedNow = g_jackRefused.veh == v && g_jackRefused.seat == seat && now < g_jackRefused.until;
    if (jackRefusedNow && g_jack.veh == v && g_jack.seat == seat && g_jack.at < g_jackRefused.until - 5000)
        g_jack = JackTry{};  // our jack of this seat was refused after it: the old way now
    if (g_jack.veh == v && g_jack.seat == seat && now - g_jack.at < 5000) return false;  // this try is handled
    Entity in = pedInSeat(v, seat);
    if (!in.valid() || in == me) return false;
    uint16_t who = 0;
    for (auto& [n, rm] : g_remotes)
        if (rm.kind == ENTITY_PLAYER && rm.spawned && rm.ped == in) who = n;
    if (!who) return false;  // a ped of the game's: the game's own way
    g_jack = JackTry{v, seat, now};
    // jack_sync: the server is asked for the seat as a jack and the game pulls the copy out, as it does to anyone;
    // the player in it is told and gets out in their game. Refused (jacking off, an older server): seatStep sets
    // g_jackRefused and we go on below, the old way, on the next try.
    uint16_t jnet = netOfVehicle(v);
    bool refusedHere = g_jackRefused.veh == v && g_jackRefused.seat == seat && now < g_jackRefused.until;
    if (g_cfg.jackSync && g_srvVehicles && jnet && !refusedHere) {
        g_seatAsk = SeatAsk{jnet, static_cast<int8_t>(seat), now, false, 0, true};
        g_jackHold = JackHold{jnet, static_cast<int8_t>(seat), who, now + 6000};
        std::vector<uint8_t> body{static_cast<uint8_t>(jnet & 0xFF), static_cast<uint8_t>(jnet >> 8),
                                  static_cast<uint8_t>(static_cast<int8_t>(seat)), 2};
        sendBlob(12, body);  // KIND_SEAT_REQUEST, SEAT_REQUEST_JACK
        logf("jack: seat %d of vehicle %u is #%u's: we ask the server to take it (the game pulls them out)", seat, jnet, who);
        return true;
    }
    int max = vh::invoke<int>(0xEA19D1F9563AA0E3ull, v);  // GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS
    if (max < 0 || max > 15) max = 3;
    std::vector<bool> occupied(static_cast<size_t>(max + 1));
    for (int s = -1; s < max; ++s) {
        BOOL free = vh::invoke<BOOL>(0x355B131B1FAD3E4Eull, v, s);  // IS_VEHICLE_SEAT_FREE
        occupied[static_cast<size_t>(s + 1)] = !free || pedInSeat(v, s).valid();
    }
    int to = anim::firstFreeSeat(occupied);
    uint16_t net = netOfVehicle(v);
    if (to < -1) {
        if (pedOrdersOk(me)) TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
        noteEnterStop("jack guard: the seat is another player's and the car is full");
        logf("jack guard: seat %d of vehicle %u is #%u's and no seat is free (of %d): we stop getting in", seat, net, who, max + 1);
        kit::chatLine("seat", "that seat is taken and the car is full", kit::kSun);
        return true;
    }
    if (g_srvVehicles && net) {
        TASK::TASK_ENTER_VEHICLE(me, v, 20000, to, 1.0f, 1);
        logf("jack guard: seat %d of vehicle %u is #%u's: we get into free seat %d instead (the server is asked for it)", seat, net,
             who, to);
    } else {
        PED::SET_PED_INTO_VEHICLE(me, v, to);
        logf("jack guard: seat %d of vehicle %u is #%u's: put in free seat %d", seat, net, who, to);
    }
    g_jack.seat = to;  // the new try is ours
    return true;
}
