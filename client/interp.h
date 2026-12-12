// Where a remote is drawn between two of its poses (interp=hermite, the default): a cubic Hermite curve through
// both positions with the sender's own velocities as its tangents, timed by the sender's clock (the shared-clock
// time each pose was taken at, as poseAt already uses). A walk or a drive that turns between two poses follows the
// turn instead of cutting the corner on a straight line, and the speed changes smoothly at each pose instead of
// jumping. No game here: interp_test.exe checks it against a recorded walk.
//
// A velocity that does not fit the way the poses went (a sender's spike, a pose from before a teleport) would bend
// the curve away from both poses, so each tangent is checked against the straight way between them first and the
// straight way is used where it is off (`tangent`); a span too long to trust (lost poses, a pause) or a jump too far
// (a teleport) is drawn straight (`hermiteOk`). interp=linear draws every span straight, as before 0.2.7.
//
// No code taken from another project: the Hermite basis is the textbook one. (elaaabozak's VI-MP, plugin/vimp_sync.cpp,
// `Sample`, draws the same kind of buffer on a straight line, as interp=linear does.)
#pragma once
#include <cmath>

namespace interp {

// A span longer than this (s) is drawn straight: poses were lost or the sender paused, the velocities are stale.
constexpr float kMaxSpanS = 0.4f;
// A step farther than this (m) between two poses is a teleport: straight (and drive() places the ped anyway).
constexpr float kMaxStepM = 8.0f;
// A sent velocity farther off the straight way than this (m/s) plus the straight way's own speed is not trusted (a
// right-angle turn within one span still fits; a spike does not).
constexpr float kTangentSlackMs = 3.0f;

// The tangent to use at one end: the sender's velocity, or the straight way when that velocity does not fit.
inline void tangent(const float vel[3], const float secant[3], float out[3]) {
    float d2 = 0, s2 = 0;
    for (int k = 0; k < 3; ++k) {
        float d = vel[k] - secant[k];
        d2 += d * d;
        s2 += secant[k] * secant[k];
    }
    float slack = kTangentSlackMs + std::sqrt(s2);
    bool ok = std::isfinite(d2) && d2 <= slack * slack;
    for (int k = 0; k < 3; ++k) out[k] = ok ? vel[k] : secant[k];
}

// Whether a span from p0 to p1 lasting `spanS` seconds may be drawn as a curve.
inline bool hermiteOk(const float p0[3], const float p1[3], float spanS) {
    if (!(spanS > 0.0f) || spanS > kMaxSpanS) return false;
    float d2 = 0;
    for (int k = 0; k < 3; ++k) d2 += (p1[k] - p0[k]) * (p1[k] - p0[k]);
    return d2 <= kMaxStepM * kMaxStepM;
}

// The point and velocity at fraction f (0..1) of a span of `spanS` seconds from (p0, v0) to (p1, v1). false: the span
// is not drawn as a curve (hermiteOk), out untouched.
inline bool hermite(const float p0[3], const float v0[3], const float p1[3], const float v1[3], float spanS, float f,
                    float pos[3], float vel[3]) {
    if (!hermiteOk(p0, p1, spanS)) return false;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    float secant[3], m0[3], m1[3];
    for (int k = 0; k < 3; ++k) secant[k] = (p1[k] - p0[k]) / spanS;
    tangent(v0, secant, m0);
    tangent(v1, secant, m1);
    float f2 = f * f, f3 = f2 * f;
    float h00 = 2 * f3 - 3 * f2 + 1, h10 = f3 - 2 * f2 + f, h01 = -2 * f3 + 3 * f2, h11 = f3 - f2;
    // Their derivatives over f; over time they are divided by the span.
    float d00 = 6 * f2 - 6 * f, d10 = 3 * f2 - 4 * f + 1, d01 = -6 * f2 + 6 * f, d11 = 3 * f2 - 2 * f;
    for (int k = 0; k < 3; ++k) {
        pos[k] = h00 * p0[k] + h10 * spanS * m0[k] + h01 * p1[k] + h11 * spanS * m1[k];
        vel[k] = (d00 * p0[k] + d10 * spanS * m0[k] + d01 * p1[k] + d11 * spanS * m1[k]) / spanS;
    }
    return true;
}

}  // namespace interp
