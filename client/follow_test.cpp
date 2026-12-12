// follow_test: replays a recording (testdata/rec-larp1.csv: our own walk, run, jump in Larp 1) through
// follow.h with a simple ped: a walk order makes it head for the goal at its gait's speed, reached
// with a limited acceleration (the game's animation); a set velocity holds for that frame only and
// the animation pulls back from it. Reports how far the ped stays from the pose, task vs blend.
#include "follow.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

struct Row {
    double t;
    float pos[3], heading, vel[3];
    int flags;
};

static std::vector<Row> load(const char* path) {
    std::vector<Row> rows;
    std::ifstream f(path);
    std::string line;
    std::getline(f, line);
    while (std::getline(f, line)) {
        Row r{};
        std::stringstream ss(line);
        std::string c[10];
        for (auto& x : c) std::getline(ss, x, ',');
        r.t = std::atof(c[0].c_str());
        for (int i = 0; i < 3; ++i) r.pos[i] = static_cast<float>(std::atof(c[1 + i].c_str()));
        r.heading = static_cast<float>(std::atof(c[4].c_str()));
        for (int i = 0; i < 3; ++i) r.vel[i] = static_cast<float>(std::atof(c[5 + i].c_str()));
        r.flags = std::atoi(c[8].c_str());
        rows.push_back(r);
    }
    return rows;
}

static Row at(const std::vector<Row>& rows, double t) {
    size_t i = 1;
    while (i < rows.size() && rows[i].t < t) ++i;
    if (i >= rows.size()) return rows.back();
    const Row &a = rows[i - 1], &b = rows[i];
    double u = b.t > a.t ? (t - a.t) / (b.t - a.t) : 0;
    Row r = a;
    for (int k = 0; k < 3; ++k) {
        r.pos[k] = static_cast<float>(a.pos[k] + (b.pos[k] - a.pos[k]) * u);
        r.vel[k] = static_cast<float>(a.vel[k] + (b.vel[k] - a.vel[k]) * u);
    }
    return r;
}

struct Result {
    double avg = 0, max = 0, avgRun = 0;
    int n = 0, nRun = 0, placed = 0;
};

// The point ahead the ped is sent to: `aheadMs` later on the path; with `adapt`, nearer where the path turns
// between now and there (as vimp.cpp's ahead_adapt).
static Row aheadOf(const std::vector<Row>& rows, const Row& r, double t, double aheadMs, bool adapt) {
    if (adapt) {
        Row f = at(rows, t + aheadMs);
        float v0 = std::hypot(r.vel[0], r.vel[1]), v1 = std::hypot(f.vel[0], f.vel[1]), turn = 0;
        if (v0 > 0.5f && v1 > 0.5f) {
            float c = (r.vel[0] * f.vel[0] + r.vel[1] * f.vel[1]) / (v0 * v1);
            turn = std::acos(c < -1 ? -1.f : (c > 1 ? 1.f : c));
        } else if (v1 <= 0.5f) {
            turn = 3.1416f;
        }
        float k = 1.0f - turn / 1.5708f;
        if (k < 0.2f) k = 0.2f;
        if (v0 < 2.0f && k > 0.6f) k = 0.6f;
        aheadMs *= k;
    }
    return at(rows, t + aheadMs);
}

static double g_aheadMs = 700;
static bool g_adapt = false;

// rateWorks=false: SET_PED_MOVE_RATE_OVERRIDE plays the animation faster but the ped covers no more ground (what the
// game showed: a copy 1.3 m behind at its sender's 1.9 m/s with the rate at 1.4). The game also takes its time to
// start a walk order (reactMs). nudge: follow::Params::nudgeRate.
static Result run(const std::vector<Row>& rows, follow::Mode mode, bool rateWorks = true, float nudge = 0.0f, double reactMs = 0) {
    follow::Params k;
    k.retaskTurnDeg = 12.0f;
    k.nudgeRate = nudge;
    double startAt = -1;
    follow::State s;
    const double dt = 1.0 / 30.0;  // larp's frame rate in these tests
    float pos[3], vel[3] = {0, 0, 0}, goal[3];
    float gaitSpeed = 0, baseSpeed = 0;
    bool walking = false;
    Row r0 = rows.front();
    for (int i = 0; i < 3; ++i) pos[i] = goal[i] = r0.pos[i];
    Result res;
    for (double t = rows.front().t; t < rows.back().t; t += dt * 1000) {
        Row r = at(rows, t);
        if (r.flags & 32) {  // in a car: another story
            for (int i = 0; i < 3; ++i) pos[i] = r.pos[i];
            continue;
        }
        follow::Target tg{};
        for (int i = 0; i < 3; ++i) {
            tg.pos[i] = r.pos[i];
            tg.vel[i] = r.vel[i];
        }
        tg.gait = r.flags & 3;
        Row ra = aheadOf(rows, r, t, g_aheadMs, g_adapt);
        tg.haveAhead = true;
        for (int i = 0; i < 3; ++i) tg.ahead[i] = ra.pos[i];
        follow::Step o = follow::step(mode, k, s, tg, pos, vel, static_cast<uint64_t>(t));
        if (o.place) {
            for (int i = 0; i < 3; ++i) pos[i] = o.placePos[i];
            if (o.err > k.teleportM) ++res.placed;
        }
        if (o.task) {
            for (int i = 0; i < 3; ++i) goal[i] = o.goal[i];
            gaitSpeed = o.blend <= 1.f ? 1.6f : (o.blend <= 2.f ? 4.6f : 7.2f);
            baseSpeed = gaitSpeed;
            if (!walking && startAt < 0) startAt = t + reactMs;
            walking = true;
        }
        if (o.stand) {
            walking = false;
            startAt = -1;
        }
        if (o.moveRate > 0 && rateWorks) gaitSpeed = baseSpeed * o.moveRate;
        bool started = walking && (startAt < 0 || t >= startAt);
        // The animation: toward the goal at the gait's speed, 6 m/s² at most.
        float want[2] = {0, 0};
        if (started) {
            float gx = goal[0] - pos[0], gy = goal[1] - pos[1], g = std::sqrt(gx * gx + gy * gy);
            if (g > 0.3f) {
                want[0] = gx / g * gaitSpeed;
                want[1] = gy / g * gaitSpeed;
            }
        }
        float base[2] = {vel[0], vel[1]};
        if (o.setVel) {
            base[0] = o.vel[0];
            base[1] = o.vel[1];
        }
        float step[2];
        for (int i = 0; i < 2; ++i) {
            float d = want[i] - base[i], lim = static_cast<float>(6.0 * dt);
            float moved = o.setVel ? base[i] : base[i] + (d > lim ? lim : (d < -lim ? -lim : d));
            step[i] = moved;
            vel[i] = base[i] + (d > lim ? lim : (d < -lim ? -lim : d));  // next frame, the animation pulls
        }
        for (int i = 0; i < 2; ++i) pos[i] += static_cast<float>(step[i] * dt);
        pos[2] = r.pos[2];  // the ground
        float ex = r.pos[0] - pos[0], ey = r.pos[1] - pos[1], e = std::sqrt(ex * ex + ey * ey);
        res.avg += e;
        if (e > res.max) res.max = e;
        ++res.n;
        if ((r.flags & 3) >= 2) {
            res.avgRun += e;
            ++res.nRun;
        }
    }
    if (res.n) res.avg /= res.n;
    if (res.nRun) res.avgRun /= res.nRun;
    return res;
}

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "testdata/rec-larp1.csv";
    if (argc > 2) g_aheadMs = std::atof(argv[2]);       // follow_test <rec.csv> [ahead ms] [adapt]
    if (argc > 3) g_adapt = std::atoi(argv[3]) != 0;
    auto rows = load(path);
    if (rows.size() < 10) {
        std::printf("follow_test: no recording at %s\n", path);
        return 2;
    }
    std::printf("follow_test: %zu poses, %.0f s\n", rows.size(), (rows.back().t - rows.front().t) / 1000);
    Result task = run(rows, follow::TASK), blend = run(rows, follow::BLEND), lead = run(rows, follow::LEAD);
    for (auto [n, r] : {std::pair{"task ", task}, std::pair{"blend", blend}, std::pair{"lead ", lead}})
        std::printf("  %s: off avg %.2f m, max %.2f m, running avg %.2f m, placed %d times\n", n, r.avg, r.max, r.avgRun,
                    r.placed);
    // The ped the game showed: the rate gives no ground, a walk order starts 300 ms late.
    Result leadGame = run(rows, follow::LEAD, false, 0.0f, 300), nudged = run(rows, follow::LEAD, false, 1.0f, 300);
    std::printf("  lead, game-like ped (no ground from the rate, 300 ms to start): off avg %.2f m, max %.2f m, running %.2f m, placed %d\n",
                leadGame.avg, leadGame.max, leadGame.avgRun, leadGame.placed);
    std::printf("  lead + nudge 1.0, same ped: off avg %.2f m, max %.2f m, running %.2f m, placed %d\n", nudged.avg, nudged.max,
                nudged.avgRun, nudged.placed);
    for (float n : {0.5f, 1.5f, 2.0f, 3.0f}) {
        Result r = run(rows, follow::LEAD, false, n, 300);
        std::printf("  lead + nudge %.1f: off avg %.2f m, max %.2f m, running %.2f m\n", n, r.avg, r.max, r.avgRun);
    }
    bool ok = blend.avg < task.avg && blend.avgRun < task.avgRun && blend.avg < 0.5 && blend.placed <= task.placed &&
              lead.avg < task.avg && nudged.avg < leadGame.avg * 0.7;
    std::printf("follow_test: %s\n", ok ? "all ok (blend and lead follow closer than task)" : "FAILED");
    return ok ? 0 : 1;
}
