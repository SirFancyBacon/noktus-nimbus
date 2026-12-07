#pragma once

/**
 * @file
 * Hit shapes (docs/COMBAT_ACTIONS.md, "Capsules"): a capsule is every point within a radius of a segment, a sphere the capsule whose
 * segment has no length. The game's tests take, of a capsule, the sphere along it nearest what they test, so a sphere's centre where
 * there's no length: these find that point. Plain arrays of three floats; no PS2 headers.
 */

namespace dc::combat::shapes {

/** The point of segment `a` to `b` nearest `point`, into `out`; `a` itself where the segment has no length. */
void NearestOnSegment(const float *a, const float *b, const float *point, float *out);

/**
 * The nearest points of segments `a1`-`b1` and `a2`-`b2`, into `on1` and `on2`: where either has no length, its end itself, and the
 * other's point nearest it.
 */
void NearestOnSegments(const float *a1, const float *b1, const float *a2, const float *b2, float *on1, float *on2);

} // namespace dc::combat::shapes
