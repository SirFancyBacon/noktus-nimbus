#version 450

// A shadow caster's depth: a cutout casts only where its alpha passes, by the screen's own rules (leaves, fences, the PS2's black-keyed cutouts); a
// solid one everywhere.

layout(set = 0, binding = 0) uniform sampler2D albedo;

layout(push_constant) uniform Caster {
    mat4  clip;
    float alpha_reference;
    uint  flags;
    float missing_alpha;
    float opacity;
} caster;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in float v_alpha;
#ifdef MASK
// Ambient occlusion's depth first: r, 1 where a character is drawn; a, 1 where a volume of leaves is; g and b, how the depth changes a texel across and a texel down, as a share of
// the depth. That's the slope of the very triangle drawn here (the depth is flat across a triangle on the screen), so occlusion.frag finds which
// way the surface truly faces even where a texel of it shows alone between nearer things, which its neighbours' depths couldn't tell.
layout(location = 0) out vec4 out_mask;
#endif

const uint kCutout = 1u;
const uint kNoTextureAlpha = 4u; // the texture's alpha doesn't count: missing_alpha stands in
const uint kBlackIsClear = 8u;   // and black texels are clear
const uint kCharacter = 16u;     // with MASK: a character
const uint kKeepCoverage = 32u;  // a cutout keeps its coverage at a distance, as on the screen (draw2d.frag)
const uint kLeaves = 512u;       // with MASK: a volume of leaves
#ifdef MASK
const float kMostSlope = 65504.0; // as far as half floats go: a surface seen edge on
#endif

void main() {
#ifdef MASK
    const float z = gl_FragCoord.z;
    const vec2  slope = z > 0.0 ? clamp(vec2(dFdx(z), dFdy(z)) / z, -kMostSlope, kMostSlope) : vec2(0.0);
    out_mask = vec4((caster.flags & kCharacter) != 0u ? 1.0 : 0.0, slope, (caster.flags & kLeaves) != 0u ? 1.0 : 0.0);
#endif
    if ((caster.flags & kCutout) == 0u) {
        return;
    }
    // Black that's clear is only black at the texture's own size: a mip level averages it into its neighbours.
    const bool keyed = (caster.flags & kNoTextureAlpha) != 0u && (caster.flags & kBlackIsClear) != 0u;
    const vec4 texel = keyed ? textureLod(albedo, v_uv, 0.0) : texture(albedo, v_uv);
    float      alpha = texel.a;
    if ((caster.flags & kNoTextureAlpha) != 0u) {
        const bool black = texel.r + texel.g + texel.b == 0.0;
        alpha = (caster.flags & kBlackIsClear) != 0u && black ? 0.0 : caster.missing_alpha;
    } else if ((caster.flags & kKeepCoverage) != 0u) {
        alpha *= 1.0 + textureQueryLod(albedo, v_uv).x * 0.25; // as on the screen, so a cutout's shadow keeps its leaves too
    }
    if (alpha * v_alpha * caster.opacity < caster.alpha_reference) {
        discard;
    }
}
