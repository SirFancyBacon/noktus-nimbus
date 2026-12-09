#version 450
#extension GL_GOOGLE_include_directive : require

// A shadow caster drawn into one cascade of the sun's shadow map: its depth along the sun's light alone, and what a cutout's alpha needs.

layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_color;

layout(push_constant) uniform Caster {
    mat4  clip;            // object to the cascade's clip space
    float alpha_reference; // a cutout's: below it, nothing is cast
    uint  flags;
    float missing_alpha;
    float opacity;
    vec4  cut; // the object's points p with dot(cut, (p, 1)) > 0 cast nothing (MeshDraw::cast_height); zero, all cast
    vec4  sway;       // with kSway: how far its top goes, in the object; the height it sways from
    vec4  sway_shape; // how tall it is above that; its flutter; the wind's time, seconds
} caster;

#include "sway.glsl"

#ifdef CUT
out gl_PerVertex {
    vec4  gl_Position;
    float gl_ClipDistance[1];
};
#endif

layout(location = 0) out vec2 v_uv;
layout(location = 1) out float v_alpha;

const uint kVertexAlpha = 2u;
const uint kSway = 64u;
const uint kSwayLeaves = 128u;
const uint kSwayStrands = 256u; // its picture's cells where the others' base is (sway.w)

void main() {
    const vec3 placed = (caster.flags & kSway) == 0u          ? a_position
                        : (caster.flags & kSwayStrands) != 0u ? StrandSwayed(a_position, a_normal, a_uv, a_color.r, caster.sway.w, caster.sway_shape.y,
                                                                             caster.sway_shape.z)
                                                              : Swayed(a_position, a_uv, a_color.r, (caster.flags & kSwayLeaves) != 0u, caster.sway.w,
                                                                       caster.sway_shape.x, caster.sway.xyz, caster.sway_shape.y, caster.sway_shape.z);
    gl_Position = caster.clip * vec4(placed, 1.0);
#ifdef CUT
    gl_ClipDistance[0] = -dot(caster.cut, vec4(placed, 1.0));
#endif
    v_uv = a_uv;
    v_alpha = (caster.flags & kVertexAlpha) != 0u ? a_color.a : 1.0;
}
