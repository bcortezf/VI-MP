// interp_test: interp.h, no game. The basis (ends, tangents, the fallbacks), then a recorded walk and drive
// (testdata/rec-larp1.csv, our own poses at ~16 Hz in Larp 1): every other pose is left out and drawn from its
// neighbours, straight and on the curve, and compared with where it really was. The curve must not be worse.
//   interp_test [testdata/rec-larp1.csv]
#include "interp.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fail;
}
static bool near3(const float a[3], const float b[3], float eps) {
    for (int k = 0; k < 3; ++k)
        if (std::fabs(a[k] - b[k]) > eps) return false;
    return true;
}

struct Row {
    double t;
    float pos[3], vel[3];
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
        for (int i = 0; i < 3; ++i) r.vel[i] = static_cast<float>(std::atof(c[5 + i].c_str()));
        rows.push_back(r);
    }
    return rows;
}

int main(int argc, char** argv) {
    // The ends and a straight, steady move: the curve is the line.
    {
        float p0[3] = {0, 0, 0}, p1[3] = {1, 0, 0}, v[3] = {10, 0, 0}, pos[3], vel[3];
        check(interp::hermite(p0, v, p1, v, 0.1f, 0.0f, pos, vel) && near3(pos, p0, 1e-5f), "f=0 is the first pose");
        check(interp::hermite(p0, v, p1, v, 0.1f, 1.0f, pos, vel) && near3(pos, p1, 1e-5f), "f=1 is the second pose");
        float mid[3] = {0.5f, 0, 0};
        check(interp::hermite(p0, v, p1, v, 0.1f, 0.5f, pos, vel) && near3(pos, mid, 1e-5f) && near3(vel, v, 1e-3f),
              "a steady move: the middle of the line, at its speed");
    }
    // A turn: going east, then north. The curve bulges toward the corner the poses went round.
    {
        float p0[3] = {0, 0, 0}, p1[3] = {1, 1, 0}, v0[3] = {10, 0, 0}, v1[3] = {0, 10, 0}, pos[3], vel[3];
        check(interp::hermite(p0, v0, p1, v1, 0.141f, 0.5f, pos, vel) && pos[0] > 0.5f && pos[1] < 0.5f,
              "a turn: the middle is on the corner's side of the straight line");
    }
    // A velocity that does not fit: the straight way instead.
    {
        float p0[3] = {0, 0, 0}, p1[3] = {1, 0, 0}, v0[3] = {0, 80, 0}, v1[3] = {10, 0, 0}, sec[3] = {10, 0, 0}, m[3];
        interp::tangent(v0, sec, m);
        check(near3(m, sec, 1e-6f), "a spike in the sent velocity: the tangent is the straight way");
        float pos[3], vel[3];
        check(interp::hermite(p0, v0, p1, v1, 0.1f, 0.5f, pos, vel) && std::fabs(pos[1]) < 1e-4f,
              "a spike does not throw the copy sideways");
        float nan[3] = {NAN, 0, 0};
        interp::tangent(nan, sec, m);
        check(near3(m, sec, 1e-6f), "a velocity that is not a number: the straight way");
    }
    // Spans not drawn as a curve.
    {
        float p0[3] = {0, 0, 0}, far[3] = {20, 0, 0}, p1[3] = {1, 0, 0}, v[3] = {1, 0, 0}, pos[3], vel[3];
        check(!interp::hermite(p0, v, far, v, 0.1f, 0.5f, pos, vel), "a teleport: straight");
        check(!interp::hermite(p0, v, p1, v, 1.0f, 0.5f, pos, vel), "a span of 1 s (poses lost): straight");
        check(!interp::hermite(p0, v, p1, v, 0.0f, 0.5f, pos, vel), "a span of 0: straight");
    }

    // The recording: every other pose drawn from its neighbours.
    const char* path = argc > 1 ? argv[1] : "testdata/rec-larp1.csv";
    std::vector<Row> rows = load(path);
    if (rows.size() < 100) {
        std::printf("FAIL %s: %zu rows\n", path, rows.size());
        return 1;
    }
    double linSum = 0, herSum = 0, linMax = 0, herMax = 0;
    int n = 0, curved = 0;
    for (size_t i = 1; i + 1 < rows.size(); i += 2) {
        const Row &a = rows[i - 1], &m = rows[i], &b = rows[i + 1];
        float span = static_cast<float>((b.t - a.t) / 1000.0);
        if (!(span > 0)) continue;
        float f = static_cast<float>((m.t - a.t) / (b.t - a.t));
        float lin[3], her[3], vel[3];
        for (int k = 0; k < 3; ++k) lin[k] = a.pos[k] + (b.pos[k] - a.pos[k]) * f;
        bool c = interp::hermite(a.pos, a.vel, b.pos, b.vel, span, f, her, vel);
        if (!c)
            for (int k = 0; k < 3; ++k) her[k] = lin[k];
        curved += c;
        auto err = [&](const float p[3]) {
            float d = 0;
            for (int k = 0; k < 3; ++k) d += (p[k] - m.pos[k]) * (p[k] - m.pos[k]);
            return std::sqrt(d);
        };
        double el = err(lin), eh = err(her);
        linSum += el, herSum += eh;
        linMax = el > linMax ? el : linMax;
        herMax = eh > herMax ? eh : herMax;
        ++n;
    }
    std::printf("recording %s: %d poses drawn from their neighbours (%d on the curve)\n", path, n, curved);
    std::printf("  straight: mean %.3f m, worst %.3f m\n", linSum / n, linMax);
    std::printf("  hermite:  mean %.3f m, worst %.3f m\n", herSum / n, herMax);
    check(n > 500 && curved > n / 2, "most spans of the recording are drawn as a curve");
    check(herSum <= linSum, "the curve is nearer to where the player was than the straight line, on average");
    check(herMax <= linMax * 1.25 + 0.05, "the curve's worst is not much worse than the line's");
    std::printf("%s\n", g_fail ? "SOME CHECKS FAILED" : "all checks passed");
    return g_fail ? 1 : 0;
}
