// A plant swayed by the wind (MeshDraw::sway), in its object: shared by the screen's draw of it (mesh.vert) and its shadow's (shadow.vert), so the
// two move as one. Firm at the height it sways from (base), freest as far from it as height, up or down (a palm's fronds hang below their hub),
// by the square of how far: there it goes along the wind as far as bend, and its parts flutter of themselves, each at its own phase, or, a plant
// of leaves as strips, each leaf moves of itself (LeafMoved).

// A leaf's own motion, as leaves move (the owner, 2026-12-08): firm at the thick base it grows from, it bends as one, twisting a little about its
// length a moment before, and a slight ripple runs along it; never its parts wiggling apart. Out of its face (across its length and its side),
// shares of flutter.
const float kLeafBend = 3.0;    // at its tip
const float kLeafTwist = 1.0;   // at its edges, at its tip
const float kLeafRipple = 0.35;
const float kLeafRate = 2.4;    // radians a second
const float kTwistLead = 1.2;   // how far ahead of its bend its twist goes, radians

// How far apart in phase leaves of neighbouring shades move, radians for each unit of their colour.
const float kLeafPhases = 211.0;

// A plant's leaf as a strip (kObjectSwayLeaves), radiating from the plant's heart on the object's y axis: where along it a point is (v from its
// tip, 0, to its base, 1) and across it (u), and which leaf by its own shade (its vertex colour, the same at every corner of a leaf and
// differing from leaf to leaf), moved of itself.
vec3 LeafMoved(vec3 p, vec2 uv, float shade, float base, float flutter, float time) {
    const float along = clamp(1.0 - uv.y, 0.0, 1.0);
    const float across = clamp(uv.x * 2.0 - 1.0, -1.0, 1.0);
    const float phase = shade * kLeafPhases;
    const vec2  out_ = dot(p.xz, p.xz) > 1e-12 ? normalize(p.xz) : vec2(1.0, 0.0);
    const vec3  ahead = vec3(p.x, p.y - base, p.z);
    const vec3  way = dot(ahead, ahead) > 1e-12 ? normalize(ahead) : vec3(0.0, 1.0, 0.0);
    const vec3  face = normalize(cross(vec3(-out_.y, 0.0, out_.x), way));
    const float bent = kLeafBend * along * along * sin(time * kLeafRate + phase);
    const float twisted = kLeafTwist * across * along * sin(time * kLeafRate + phase + kTwistLead);
    const float rippled = kLeafRipple * along * sin(time * kLeafRate * 2.3 - along * 6.0 + phase);
    return face * (flutter * (bent + twisted + rippled));
}

vec3 Swayed(vec3 p, vec2 uv, float shade, bool leaves, float base, float height, vec3 bend, float flutter, float time) {
    const float tall = max(height, 1e-6);
    const float up = clamp(abs(p.y - base) / tall, 0.0, 1.0);
    if (leaves) {
        return p + bend * (up * up) + LeafMoved(p, uv, shade, base, flutter, time);
    }
    const float phase = dot(p.xz, vec2(1.7, 2.3)) / tall * 6.2831853 + p.y / tall * 4.0;
    const vec3  wave = vec3(sin(time * 2.1 + phase), 0.6 * sin(time * 2.9 + 1.3 * phase), cos(time * 1.7 + 0.7 * phase));
    return p + bend * (up * up) + wave * (flutter * up);
}

// A strand's leaf (kObjectSwayStrands: a vine's leaf, a tress of hanging moss, an ivy leaf, a canopy's cluster), a strip lying any way: it moves
// as a plant's leaf does (LeafMoved), firm at its base, but out of its own face (its normal), there being no heart for it to radiate from. Its
// uv's v runs from its tip, 0, to its base, 1, within one of cells by cells cells of its picture: a corner on a cell's lower edge is its cell's
// base, the cell above's being clear of its leaf.
vec3 StrandSwayed(vec3 p, vec3 normal, vec2 uv, float shade, float cells, float flutter, float time) {
    const float n = max(cells, 1.0);
    const float row = clamp(floor(uv.y * n - 1e-4), 0.0, n - 1.0);
    const float column = clamp(floor(uv.x * n - 1e-4), 0.0, n - 1.0);
    const float along = clamp(1.0 - (uv.y * n - row), 0.0, 1.0);
    const float across = clamp((uv.x * n - column) * 2.0 - 1.0, -1.0, 1.0);
    const float phase = shade * kLeafPhases;
    const vec3  face = dot(normal, normal) > 1e-12 ? normalize(normal) : vec3(0.0, 1.0, 0.0);
    const float bent = kLeafBend * along * along * sin(time * kLeafRate + phase);
    const float twisted = kLeafTwist * across * along * sin(time * kLeafRate + phase + kTwistLead);
    const float rippled = kLeafRipple * along * sin(time * kLeafRate * 2.3 - along * 6.0 + phase);
    return p + face * (flutter * (bent + twisted + rippled));
}
