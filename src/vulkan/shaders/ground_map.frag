#version 450
#extension GL_GOOGLE_include_directive : require

// The ground's colour where it lies near level, the grass's height there in alpha (0 none); a wall or a roof's slope leaves what's under it
// showing, and a cutout's clear texels (the dirt laid over the grass) nothing.

layout(set = 0, binding = 0) uniform sampler2D albedo;
layout(set = 0, binding = 1) uniform sampler2D above; // with kGroundPeel: the layer above's depth, on the same texels
layout(set = 0, binding = 2) uniform sampler2D path_map; // with kGroundPath: a path's ground (path.glsl)

#include "path.glsl"

layout(push_constant) uniform Ground {
    mat4  clip;
    vec4  tint;
    vec4  scale;
    uvec4 flags;
} ground;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in vec3 v_place;

layout(location = 0) out vec4 o_ground;

const uint  kGroundCutout = 1u;
const uint  kGroundNoTextureAlpha = 4u;
const uint  kGroundBlackIsClear = 8u;
const uint  kGroundPeel = 16u;
const uint  kGroundPath = 32u; // a path: the dirt where it covers at least half, as the scene draws its soft edge, the grass's ground elsewhere
const float kLeastLevel = 0.86; // the most a surface may slope to count as ground: about 30 degrees, rock faces' facets left out

void main() {
    const vec4 texel = texture(albedo, v_uv);
    float      alpha = ((ground.flags.x & kGroundNoTextureAlpha) != 0u ? 1.0 : texel.a) * v_color.a;
    if ((ground.flags.x & kGroundBlackIsClear) != 0u && max(texel.r, max(texel.g, texel.b)) < 1.0 / 255.0) {
        alpha = 0.0;
    }
    if ((ground.flags.x & kGroundCutout) != 0u && alpha < ground.scale.w) {
        discard;
    }
    if ((ground.flags.x & kGroundPath) != 0u && PathCoverage(texture(path_map, v_uv).g, v_uv) < 0.5) {
        discard;
    }
    // A layer beneath: under an arch, a bridge or an overhang, the ground the layer above hides, and nothing where it hides none.
    if ((ground.flags.x & kGroundPeel) != 0u && gl_FragCoord.z < texelFetch(above, ivec2(gl_FragCoord.xy), 0).r + ground.tint.w) {
        discard;
    }
    const vec3 across = cross(dFdx(v_place), dFdy(v_place));
    if (abs(across.y) < kLeastLevel * length(across)) {
        discard;
    }
    o_ground = vec4(texel.rgb * v_color.rgb, ground.scale.z);
}
