#version 450

// After FSR, onto the screen: what FSR gave back, except at 2D fixed on the screen drawn before it (reactive 1 is its alone), which stays exactly
// as drawn. FSR takes every pixel for one drawn jittered: it would soften 2D, and spread its light a pixel or two into the scene round it, so
// those stay as drawn too. Blended over the screen, so its alpha stays the screen's.

layout(set = 0, binding = 0) uniform sampler2D anti_aliased;
layout(set = 0, binding = 1) uniform sampler2D reactive;

layout(location = 0) out vec4 out_color;

// How far FSR's Lanczos spreads a hard edge's light, in pixels: two, and one more for the jitter.
const int kSpread = 3;

void main() {
    const vec2  texel = 1.0 / vec2(textureSize(reactive, 0));
    const ivec2 here = ivec2(gl_FragCoord.xy);
    // 2x2 blocks from kSpread before to kSpread + 1 after, a gather each (the sampler clamps at the picture's edges).
    float most = 0.0;
    for (int y = -kSpread; y <= kSpread; y += 2) {
        for (int x = -kSpread; x <= kSpread; x += 2) {
            const vec4 block = textureGather(reactive, (vec2(here + ivec2(x, y)) + 1.0) * texel, 0);
            most = max(most, max(max(block.x, block.y), max(block.z, block.w)));
        }
    }
    out_color = vec4(texelFetch(anti_aliased, here, 0).rgb, most >= 1.0 ? 0.0 : 1.0);
}
