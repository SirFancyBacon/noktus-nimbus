#pragma once

#include <libvu0.h>

#include <array>
#include <cmath>
#include <string_view>

// The shared rig layer: the vector and joint arithmetic the passes that move a character's joints after its motion poses it share (the
// hands' reach, game/hand_ik; game/foot_ik keeps its own copy until it moves onto this). Positions and directions in the world, a frame's
// world matrix as GetLWMatrix gives it.

namespace dc::game {
class CFrame;
} // namespace dc::game

namespace dc::game::rig {

using Vec3 = std::array<float, 3>;

inline Vec3 Sub(const Vec3 &a, const Vec3 &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }

inline Vec3 Add(const Vec3 &a, const Vec3 &b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }

inline Vec3 Scale(const Vec3 &a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }

inline float Dot(const Vec3 &a, const Vec3 &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

inline Vec3 Cross(const Vec3 &a, const Vec3 &b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

inline float Length(const Vec3 &a) { return std::sqrt(Dot(a, a)); }

inline float Distance(const Vec3 &a, const Vec3 &b) { return Length(Sub(a, b)); }

/** `a` turned about the unit `axis` by `angle` radians. */
Vec3 Turn(const Vec3 &a, const Vec3 &axis, float angle);

/** Column `i` of a matrix (its axes, then its place). */
Vec3 Column(const sceVu0FMATRIX m, int i);
void SetColumn(sceVu0FMATRIX m, int i, const Vec3 &v);

/** Where a frame is in the world. */
Vec3 WorldPosition(CFrame *frame);

/** The inverse of an affine matrix, scaled or mirrored as well as turned; false where it has none. */
bool Invert(const sceVu0FMATRIX m, sceVu0FMATRIX out);

/** A frame's world matrix replaced: its local worked out under its parent's world. */
void SetWorld(CFrame *frame, sceVu0FMATRIX world);

/** The turn in the world about `from` that points a bone from `from` at `to_now` towards `to_want`; false where there's none to make. */
bool Aim(const Vec3 &from, const Vec3 &to_now, const Vec3 &to_want, sceVu0FMATRIX turn);

/** A frame's name, as the model has it. */
std::string_view Name(const CFrame *frame);

/** A frame's local matrix, column by column, to keep and put back. */
using Local = std::array<float, 16>;
Local LocalOf(const CFrame *frame);
void  SetLocal(CFrame *frame, const Local &local);

} // namespace dc::game::rig
