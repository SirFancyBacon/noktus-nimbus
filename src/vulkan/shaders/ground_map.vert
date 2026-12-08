#version 450

// The ground grass grows from (RenderGroundMap), drawn from straight above: each surface's colour as the screen would take it before light, and
// where it stands, for its slope.

layout(location = 0) in vec3 a_position;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_color;

layout(push_constant) uniform Ground {
    mat4  clip;  // object to the map's clip: x and z across it, height down its depth
    vec4  tint;
    vec4  scale; // the map's half width and the heights its depth spans, in the world's units; the grass's height here in metres (0 none); a
                 // cutout's alpha reference
    uvec4 flags;
} ground;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) out vec3 v_place; // in the world's units, from the map's middle: across, up, along

const uint kGroundVertexColors = 2u;

void main() {
    const vec4 clip = ground.clip * vec4(a_position, 1.0);
    gl_Position = clip;
    v_uv = a_uv;
    v_color = (ground.flags.x & kGroundVertexColors) != 0u ? a_color : vec4(1.0);
    v_place = vec3(clip.x * ground.scale.x, -clip.z * ground.scale.y, clip.y * ground.scale.x);
}
