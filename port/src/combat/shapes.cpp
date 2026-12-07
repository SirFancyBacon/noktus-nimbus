#include "combat/shapes.hpp"

#include <algorithm>

namespace dc::combat::shapes {

namespace {

float Dot(const float *u, const float *v) {
    return u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
}

// The segment's point at `t` (0 to 1), its ends copied as they are so a capsule's ends test as the spheres they are.
void At(const float *a, const float *b, float t, float *out) {
    if (t <= 0.0f) {
        std::copy_n(a, 3, out);
    } else if (t >= 1.0f) {
        std::copy_n(b, 3, out);
    } else {
        for (int i = 0; i < 3; i++) {
            out[i] = a[i] + t * (b[i] - a[i]);
        }
    }
}

} // namespace

void NearestOnSegment(const float *a, const float *b, const float *point, float *out) {
    const float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const float length2 = Dot(d, d);
    if (!(length2 > 0.0f)) {
        std::copy_n(a, 3, out);
        return;
    }
    const float r[3] = {point[0] - a[0], point[1] - a[1], point[2] - a[2]};
    At(a, b, std::clamp(Dot(r, d) / length2, 0.0f, 1.0f), out);
}

// As Ericson's Real-Time Collision Detection, 5.1.9: the nearest points of two segments, clamped to their ends.
void NearestOnSegments(const float *a1, const float *b1, const float *a2, const float *b2, float *on1, float *on2) {
    const float d1[3] = {b1[0] - a1[0], b1[1] - a1[1], b1[2] - a1[2]};
    const float d2[3] = {b2[0] - a2[0], b2[1] - a2[1], b2[2] - a2[2]};
    const float r[3] = {a1[0] - a2[0], a1[1] - a2[1], a1[2] - a2[2]};
    const float a = Dot(d1, d1);
    const float e = Dot(d2, d2);
    const float f = Dot(d2, r);
    if (!(a > 0.0f)) {
        std::copy_n(a1, 3, on1);
        NearestOnSegment(a2, b2, a1, on2);
        return;
    }
    if (!(e > 0.0f)) {
        std::copy_n(a2, 3, on2);
        NearestOnSegment(a1, b1, a2, on1);
        return;
    }
    const float c = Dot(d1, r);
    const float b = Dot(d1, d2);
    const float denominator = a * e - b * b;
    // Parallel segments (no single nearest pair): any s will do, so the first end.
    float s = denominator > 0.0f ? std::clamp((b * f - c * e) / denominator, 0.0f, 1.0f) : 0.0f;
    float t = (b * s + f) / e;
    if (t < 0.0f) {
        t = 0.0f;
        s = std::clamp(-c / a, 0.0f, 1.0f);
    } else if (t > 1.0f) {
        t = 1.0f;
        s = std::clamp((b - c) / a, 0.0f, 1.0f);
    }
    At(a1, b1, s, on1);
    At(a2, b2, t, on2);
}

} // namespace dc::combat::shapes
