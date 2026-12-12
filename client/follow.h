// How a remote ped follows its pose timeline: pure decisions, no game calls, so follow_test.exe
// can replay a recording through it with a simple ped model. vimp.cpp turns the decisions into
// natives. Two ways (vimp.ini move=):
//   task  : walk orders toward a point a little ahead (TASK_GO_TO_COORD_ANY_MEANS), placed only
//           when 8 m off. The animation is the game's, but the ped lags when running and turning.
//   blend : the same walk orders for the animation, and every frame the ped's velocity is set to
//           the sender's plus a correction toward where it should be; past 1.5 m it is also slid
//           part of the way. Stopping, it is nudged onto the spot.
//   set   : placed every frame (no walk animation).
//   lead  : walk orders only, never a velocity: the goal is put further ahead the more the ped is
//           behind, and the walk animation plays faster (SET_PED_MOVE_RATE_OVERRIDE, 0.8 to 1.4)
//           while it catches up. Placed part of the way only past 3 m. In the game the velocity of
//           blend broke the gait (12-24 % matched) and the ped still lagged 1.4 m.
#pragma once
#include <cmath>
#include <cstdint>

namespace follow {

enum Mode { TASK = 0, BLEND = 1, SET = 2, LEAD = 3 };

struct Params {
    float teleportM = 8.0f;   // further than this: placed
    float slideFromM = 1.5f;  // blend: further than this, slid part of the way each frame
    float slidePart = 0.15f;  // blend: the part
    float gain = 2.5f;        // blend: correction m/s per m off
    float maxFix = 4.0f;      // blend: at most this much m/s of correction
    float aheadS = 0.6f;      // walk orders aim this far ahead of the pose
    float leadAheadS = 1.0f;  // lead: further, so the ped never slows down for its goal
    float maxRate = 1.4f;     // lead: the walk animation at most this fast while behind
    float minRate = 0.8f;     // lead: and at least this fast while ahead
    float nudgeRate = 0.0f;   // lead: slide this part of the gap per second (1.5: ~78 % in a second); 0 off (vimp.ini nudge=1.5)
    uint32_t taskEveryMs = 200;
    // lead: a new walk order only when it changes something (each one restarts the ped's stride):
    // the gait changed, the way turned more than this, the ped is near the last goal, or this long passed. 0: always.
    float retaskTurnDeg = 0.0f;
    uint32_t retaskMaxMs = 1200;
};

struct Target {
    float pos[3], vel[3], heading;
    int gait;  // 0 unknown, 1 walk, 2 run, 3 sprint
    // lead: where the timeline says it will be a little later (the path itself, corners included),
    // when the timeline has it. Better than pos + vel * t, which cuts no corner.
    bool haveAhead = false;
    float ahead[3] = {};
};

struct State {
    uint64_t lastStep = 0;
    uint64_t lastTask = 0;
    bool standing = false;
    uint64_t lastIssued = 0;
    float lastGoal[2] = {};
    float lastBlend = 0;
    int skipped = 0, issued = 0;  // lead: orders held back and given (for the log)
};

struct Step {
    bool place = false;    // SET_ENTITY_COORDS to placePos, heading
    bool nudged = false;   // lead: this place is the nudge (a few cm toward the pose), not a placing
    float placePos[3] = {};
    bool setVel = false;   // SET_ENTITY_VELOCITY to vel
    float vel[3] = {};
    bool task = false;     // walk order to goal with blend (1 walk, 2 run, 3 sprint)
    float goal[3] = {};
    float blend = 1.0f;
    float arrive = 2.0f;   // the walk order's arrived radius (lead: 0.2, so it does not slow down early)
    bool stand = false;    // stop and stand, facing heading
    bool heading = false;  // set the heading
    float moveRate = 0;    // lead: SET_PED_MOVE_RATE_OVERRIDE (0: leave it)
    float behind = 0;      // how far behind the pose along its motion (+ behind)
    float err = 0;
};

inline Step step(Mode mode, const Params& k, State& s, const Target& t, const float cur[3], const float curVel[3],
                 uint64_t now) {
    Step o;
    float dx = t.pos[0] - cur[0], dy = t.pos[1] - cur[1], dz = t.pos[2] - cur[2];
    o.err = std::sqrt(dx * dx + dy * dy + dz * dz);
    float herr = std::sqrt(dx * dx + dy * dy);
    float speed = std::sqrt(t.vel[0] * t.vel[0] + t.vel[1] * t.vel[1]);
    auto place = [&](const float* at) {
        o.place = true;
        for (int i = 0; i < 3; ++i) o.placePos[i] = at[i];
        o.heading = true;
        s.lastTask = 0;
        s.standing = false;
    };
    if (mode == SET || o.err > k.teleportM) {
        place(t.pos);
        return o;
    }
    if (speed > 0.5f) o.behind = (dx * t.vel[0] + dy * t.vel[1]) / speed;
    if (mode == LEAD && herr > 3.0f) {  // far: part of the way, once in a while
        if (now - s.lastTask >= k.taskEveryMs) {
            float at[3] = {cur[0] + dx * 0.5f, cur[1] + dy * 0.5f, t.pos[2]};
            place(at);
            o.heading = false;
        }
    }
    bool moving = speed > 0.3f || herr > (mode == BLEND || mode == LEAD ? 0.6f : 1.5f);
    if (moving) {
        if (now - s.lastTask >= k.taskEveryMs) {
            float ahead = mode == LEAD ? k.leadAheadS : k.aheadS;
            if (mode == LEAD && speed > 0.5f) ahead += std::fmin(std::fmax(o.behind / speed, 0.0f), 1.5f);
            for (int i = 0; i < 2; ++i) o.goal[i] = t.pos[i] + t.vel[i] * ahead;
            if (mode == LEAD && t.haveAhead) {
                // The path ahead, and a little more past it while behind.
                float extra = std::fmin(std::fmax(o.behind / std::fmax(speed, 0.5f), 0.0f), 1.0f);
                for (int i = 0; i < 2; ++i) o.goal[i] = t.ahead[i] + t.vel[i] * extra;
            }
            o.goal[2] = t.pos[2];
            o.blend = t.gait ? static_cast<float>(t.gait) : (speed < 2.2f ? 1.0f : (speed < 4.5f ? 2.0f : 3.0f));
            o.task = true;
            if (mode == LEAD && k.retaskTurnDeg > 0 && s.lastIssued && s.lastBlend == o.blend && now - s.lastIssued < k.retaskMaxMs) {
                float ox = s.lastGoal[0] - cur[0], oy = s.lastGoal[1] - cur[1], nx = o.goal[0] - cur[0], ny = o.goal[1] - cur[1];
                float ol = std::sqrt(ox * ox + oy * oy), nl = std::sqrt(nx * nx + ny * ny);
                float cosA = (ol > 0.01f && nl > 0.01f) ? (ox * nx + oy * ny) / (ol * nl) : -1.0f;
                if (ol > 2.0f && cosA > std::cos(k.retaskTurnDeg * 0.01745329252f)) {
                    o.task = false;  // same way, same gait, still far from the last goal: let the stride run on
                    ++s.skipped;
                }
            }
            if (o.task) {
                s.lastGoal[0] = o.goal[0];
                s.lastGoal[1] = o.goal[1];
                s.lastBlend = o.blend;
                s.lastIssued = now;
                ++s.issued;
            }
            if (mode == LEAD) {
                o.arrive = 0.2f;
                // Tried in game: a gait above the sender's while behind (walk to 1.6, run to 2.6) did not
                // close the gap (-1.7 m) and broke the gait match (7-39 %). Not used.
            }
            s.lastTask = now;
            s.standing = false;
        }
    } else if (!s.standing) {
        o.stand = true;
        o.heading = true;
        s.standing = true;
    }
    if (mode == LEAD && k.nudgeRate > 0 && herr > 0.3f && herr <= 3.0f && !o.place && s.lastStep && now > s.lastStep) {
        // A few centimetres a frame toward the pose: no velocity, the walk animation keeps playing.
        float dt = std::fmin(static_cast<float>(now - s.lastStep) / 1000.0f, 0.1f);
        float part = 1.0f - std::exp(-k.nudgeRate * dt);
        o.place = true;
        o.nudged = true;
        o.placePos[0] = cur[0] + dx * part;
        o.placePos[1] = cur[1] + dy * part;
        o.placePos[2] = cur[2];
    }
    s.lastStep = now;
    if (mode == LEAD) {
        o.moveRate = moving && speed > 0.5f ? std::fmin(std::fmax(1.0f + 0.3f * o.behind, k.minRate), k.maxRate) : 1.0f;
        return o;
    }
    if (mode != BLEND) return o;
    if (herr > k.slideFromM) {
        float at[3] = {cur[0] + dx * k.slidePart, cur[1] + dy * k.slidePart, t.pos[2]};
        o.place = true;
        for (int i = 0; i < 3; ++i) o.placePos[i] = at[i];
    }
    if (moving || herr > 0.25f) {
        float fx = dx * k.gain, fy = dy * k.gain;
        float f = std::sqrt(fx * fx + fy * fy);
        if (f > k.maxFix) {
            fx *= k.maxFix / f;
            fy *= k.maxFix / f;
        }
        o.setVel = true;
        o.vel[0] = (moving ? t.vel[0] : 0.f) + fx;
        o.vel[1] = (moving ? t.vel[1] : 0.f) + fy;
        o.vel[2] = curVel[2];  // gravity and slopes stay the game's
    }
    return o;
}

inline const char* name(Mode m) { return m == TASK ? "task" : (m == BLEND ? "blend" : (m == LEAD ? "lead" : "set")); }

}  // namespace follow
