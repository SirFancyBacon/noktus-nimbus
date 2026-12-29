#include "game/rig.hpp"

#include <cstring>

#include "frame.hpp"
#include "mathutil.hpp"

namespace dc::game::rig {

Vec3 Turn(const Vec3 &a, const Vec3 &axis, float angle) {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return Add(Add(Scale(a, c), Scale(Cross(axis, a), s)), Scale(axis, Dot(axis, a) * (1.0f - c)));
}

Vec3 Column(const sceVu0FMATRIX m, int i) { return {m[i][0], m[i][1], m[i][2]}; }

void SetColumn(sceVu0FMATRIX m, int i, const Vec3 &v) {
    m[i][0] = v[0];
    m[i][1] = v[1];
    m[i][2] = v[2];
}

Vec3 WorldPosition(CFrame *frame) {
    sceVu0FMATRIX world;
    frame->GetLWMatrix(world);
    return Column(world, 3);
}

bool Invert(const sceVu0FMATRIX m, sceVu0FMATRIX out) {
    // a(r, c) = m[c][r]: the columns are the axes.
    const float a00 = m[0][0], a01 = m[1][0], a02 = m[2][0];
    const float a10 = m[0][1], a11 = m[1][1], a12 = m[2][1];
    const float a20 = m[0][2], a21 = m[1][2], a22 = m[2][2];
    const float c00 = a11 * a22 - a12 * a21;
    const float c01 = a12 * a20 - a10 * a22;
    const float c02 = a10 * a21 - a11 * a20;
    const float det = a00 * c00 + a01 * c01 + a02 * c02;
    if (!(std::abs(det) > 1e-12f)) {
        return false;
    }
    const float k = 1.0f / det;
    const float i00 = c00 * k, i01 = (a02 * a21 - a01 * a22) * k, i02 = (a01 * a12 - a02 * a11) * k;
    const float i10 = c01 * k, i11 = (a00 * a22 - a02 * a20) * k, i12 = (a02 * a10 - a00 * a12) * k;
    const float i20 = c02 * k, i21 = (a01 * a20 - a00 * a21) * k, i22 = (a00 * a11 - a01 * a10) * k;
    const float t0 = m[3][0], t1 = m[3][1], t2 = m[3][2];
    out[0][0] = i00, out[0][1] = i10, out[0][2] = i20, out[0][3] = 0.0f;
    out[1][0] = i01, out[1][1] = i11, out[1][2] = i21, out[1][3] = 0.0f;
    out[2][0] = i02, out[2][1] = i12, out[2][2] = i22, out[2][3] = 0.0f;
    out[3][0] = -(i00 * t0 + i01 * t1 + i02 * t2);
    out[3][1] = -(i10 * t0 + i11 * t1 + i12 * t2);
    out[3][2] = -(i20 * t0 + i21 * t1 + i22 * t2);
    out[3][3] = 1.0f;
    return true;
}

void SetWorld(CFrame *frame, sceVu0FMATRIX world) {
    if (frame->parent == nullptr) {
        frame->SetTransMatrix(world);
        return;
    }
    sceVu0FMATRIX parent;
    sceVu0FMATRIX inverse;
    sceVu0FMATRIX local;
    frame->parent->GetLWMatrix(parent);
    if (!Invert(parent, inverse)) {
        return;
    }
    MulMatrix(local, inverse, world);
    frame->SetTransMatrix(local);
}

bool Aim(const Vec3 &from, const Vec3 &to_now, const Vec3 &to_want, sceVu0FMATRIX turn) {
    const Vec3  now = Sub(to_now, from);
    const Vec3  want = Sub(to_want, from);
    const float lengths = Length(now) * Length(want);
    if (!(lengths > 1e-6f)) {
        return false;
    }
    const Vec3  axis_raw = Cross(now, want);
    const float sin_angle = Length(axis_raw) / lengths;
    const float cos_angle = Dot(now, want) / lengths;
    if (!(sin_angle > 1e-6f)) {
        return false;
    }
    const Vec3  axis = Scale(axis_raw, 1.0f / Length(axis_raw));
    const float angle = std::atan2(sin_angle, cos_angle);
    for (int i = 0; i < 3; ++i) {
        Vec3 unit{};
        unit[i] = 1.0f;
        SetColumn(turn, i, Turn(unit, axis, angle));
        turn[i][3] = 0.0f;
    }
    // Moved so `from` stays where it is.
    SetColumn(turn, 3, Sub(from, Turn(from, axis, angle)));
    turn[3][3] = 1.0f;
    return true;
}

std::string_view Name(const CFrame *frame) { return {frame->name, strnlen(frame->name, sizeof frame->name)}; }

Local LocalOf(const CFrame *frame) {
    Local local{};
    std::memcpy(local.data(), frame->local, sizeof local);
    return local;
}

void SetLocal(CFrame *frame, const Local &local) {
    sceVu0FMATRIX matrix;
    std::memcpy(matrix, local.data(), sizeof matrix);
    frame->SetTransMatrix(matrix);
}

} // namespace dc::game::rig
