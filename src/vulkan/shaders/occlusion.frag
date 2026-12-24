#version 450

// Ambient occlusion (step 9): how much of the ambient reaches each pixel of the scene, from the depth of its solid world, drawn first at half the
// screen's size. As GTAO cuts it (Jimenez et al., "Practical Real-Time Strategies for Accurate Indirect Occlusion", 2016; the owner's choice of
// 2026-11-15), the hemisphere over a pixel is cut into slices through the eye, each sampled out to a radius in the world's units either side; as a
// visibility bitmask counts it (Therrien et al., "Screen Space Indirect Lighting with Visibility Bitmask", 2023; the owner's, 2026-12-23), each slice's
// half circle over the surface is 32 sectors, and what's seen there hides only the sectors between its front and a point a thickness behind it,
// where GTAO took all it stood in front of as solid: a fern's frond in front of a bank shades it, but light still comes past it, and the bank behind
// isn't black. The light through the open sectors is weighed by the cosine on the surface as GTAO's, so with no thickness limit it's close to GTAO's. What
// lies near the radius's edge counts less, to nothing at it. The slices and steps are turned by a 4 by 4 pattern, which the blur after
// (occlusion_blur.frag) evens out.

layout(push_constant) uniform Occlusion {
    mat4  unproject;       // the scene's projection's inverse: (ndc x, ndc y, depth, 1) to the eye's space, over w
    vec2  pixel;           // one texel of the depth, in 0 to 1
    float radius;          // how far around a pixel what stands there counts, in the eye's units
    float strength;        // the share reaching raised to this: 1 is as GTAO works it out, more darkens it further
    float pixels_per_unit; // how many texels a unit across covers, at an eye distance of 1
    float most_pixels;     // the furthest out a sample goes, in texels
} occlusion_;

layout(set = 0, binding = 0) uniform sampler2D depth; // reversed (nearer is more, 0 nothing drawn), read nearest
layout(set = 0, binding = 1) uniform sampler2D mask;  // r: 1 where a character was drawn: a character is darkened by the world alone, never by
                                                      // itself (its hat's brim and hair over its face) or another; g and b: the depth's
                                                      // change a texel across and down, as a share of it, of the triangle drawn there; a: 1
                                                      // where a volume of leaves was

layout(location = 0) out vec4 out_color; // r: the share of the ambient that reaches, g: the eye distance (clip w), b: a character, a: leaves, for the blur and
                                         // the meshes

const int   kSlices = 4;
const int   kSteps = 4;         // each side of a slice
const float kFalloff = 0.6;     // the outer share of the radius over which what's there fades to counting for nothing
const float kAbove = 0.05;      // how far above the pixel's surface (the sine of 3 degrees) something must rise to count
const int   kSectors = 32;      // each slice's half circle over the surface, one bit each
const float kThickness = 0.3;   // how deep behind what's seen it's taken to reach, a share of the radius
const float kPi = 3.14159265;
const float kHalfPi = 1.57079633;
const float kNothing = 65504.0; // the eye distance written where nothing was drawn: as far as half floats go

// 4 by 4 ordered dither, a sixteenth apart.
const float kPattern[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);

vec3 EyeAt(vec2 uv, float d) {
    const vec4 eye = occlusion_.unproject * vec4(uv * 2.0 - 1.0, d, 1.0);
    return eye.xyz / eye.w;
}

// The light a slice lets in from the view's direction to the angle h from it (on h's side, towards the slice's positive side above 0), weighed by
// the cosine on a surface whose normal lies at n: GTAO's arc from 0 to h, given its sign so that it rises with h.
float LightTo(float h, float n, float cos_n) {
    const float arc = (cos_n + 2.0 * h * sin(n) - cos(2.0 * h - n)) / 4.0;
    return h >= 0.0 ? arc : -arc;
}

void main() {
    const vec2  uv = gl_FragCoord.xy * occlusion_.pixel;
    const float d = textureLod(depth, uv, 0.0).r;
    const vec4  eye = occlusion_.unproject * vec4(uv * 2.0 - 1.0, d, 1.0);
    if (!(d > 0.0) || !(eye.w > 0.0)) {
        out_color = vec4(1.0, kNothing, 0.0, 0.0);
        return;
    }
    const vec4  drawn = textureLod(mask, uv, 0.0);
    const float character = drawn.r;
    const float leaves = drawn.a;
    const vec3  here = eye.xyz / eye.w;
    const float distance_ = min(1.0 / eye.w, kNothing);
    const float reach = occlusion_.radius * occlusion_.pixels_per_unit / distance_;
    // The surface's normal from the slope of the triangle drawn here, not from the neighbours' depths: where a texel of ground shows alone between
    // a fern's fronds, its neighbours are fronds, and a normal from them lay nearly edge on, the ground hiding its own light and going black.
    vec3        normal = cross(EyeAt(uv + vec2(occlusion_.pixel.x, 0.0), d * (1.0 + drawn.g)) - here,
                               EyeAt(uv + vec2(0.0, occlusion_.pixel.y), d * (1.0 + drawn.b)) - here);
    // A slope below -1 would put the neighbour past the far plane (a surface edge on, just short of its horizon): no surface to speak of.
    if (reach < 1.0 || !(drawn.g > -1.0) || !(drawn.b > -1.0) || !(dot(normal, normal) > 0.0) || any(isinf(normal)) || any(isnan(normal))) {
        out_color = vec4(1.0, distance_, character, leaves); // too far for its radius to cover a texel, or no surface to speak of
        return;
    }
    normal = normalize(normal);
    if (dot(normal, here) > 0.0) {
        normal = -normal; // towards the eye, at the origin
    }
    const vec3  view = normalize(-here); // towards the eye
    const ivec2 cell = ivec2(gl_FragCoord.xy) & 3;
    const float turn = kPattern[cell.y * 4 + cell.x] / 16.0;
    const float start = kPattern[((cell.y + 2) & 3) * 4 + ((cell.x + 1) & 3)] / 16.0;
    const float out_to = min(reach, occlusion_.most_pixels);
    // The slices turn evenly round the view, as GTAO's sum over them takes them: built round it in the eye's space, not from directions on the screen,
    // which perspective spreads unevenly away from the picture's middle. Each is sampled along the line on the screen that it lies over: the step
    // across the screen whose point (at the pixel's depth) stays in the slice, from how a texel's step each way moves in the eye's space.
    const vec3  step_x = EyeAt(uv + vec2(occlusion_.pixel.x, 0.0), d) - here;
    const vec3  step_y = EyeAt(uv + vec2(0.0, occlusion_.pixel.y), d) - here;
    const vec3  up = abs(view.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    const vec3  first = normalize(cross(view, up));
    const vec3  second = cross(view, first);
    float       visible = 0.0;
    for (int i = 0; i < kSlices; i++) {
        const float angle = (float(i) + turn) * (kPi / float(kSlices));
        const vec3  across = cos(angle) * first + sin(angle) * second; // the slice's positive side, square to the view
        const vec3  axis = cross(across, view);
        vec2        line = vec2(-dot(step_y, axis), dot(step_x, axis));
        // With no line on the screen to sample along (never, short of a degenerate projection), the slice counts as open.
        const bool  sampled = dot(line, line) > 0.0;
        if (dot(step_x * line.x + step_y * line.y, across) < 0.0) {
            line = -line;
        }
        const vec2 direction = sampled ? normalize(line) * occlusion_.pixel : vec2(0.0);
        const vec3  projected = normal - axis * dot(normal, axis); // the normal in the slice
        const float projected_length = length(projected);
        if (!(projected_length > 1e-6)) {
            continue;
        }
        const float cos_normal = clamp(dot(projected, view) / projected_length, -1.0, 1.0);
        const float n = atan(dot(projected, across), dot(projected, view)); // the normal's angle from the view, towards the slice's positive side
        // The sectors from the surface's plane on the negative side (n - a quarter turn) to it on the positive side, each a 32nd of the half circle.
        const float lowest = n - kHalfPi;
        const float sector = kPi / float(kSectors);
        uint        hidden = 0u;
        for (int side = 0; side < 2; side++) {
            const float sign_ = side == 0 ? 1.0 : -1.0;
            const float edge = n + sign_ * kHalfPi; // the surface's own plane on this side
            for (int s = 0; s < kSteps && sampled; s++) {
                // Bunched towards the pixel, where what meets it stands: a wall seen at a slant is foreshortened onto the screen.
                const float along = (float(s) + start) / float(kSteps);
                // At a texel's middle, where the depth read there was drawn: anywhere else, a flat surface would seem to rise and fall.
                const vec2  at = (floor((uv + sign_ * direction * (1.0 + along * along * out_to)) / occlusion_.pixel) + 0.5) * occlusion_.pixel;
                if (any(lessThan(at, vec2(0.0))) || any(greaterThan(at, vec2(1.0)))) {
                    break;
                }
                const float there = textureLod(depth, at, 0.0).r;
                if (!(there > 0.0) || (character > 0.5 && textureLod(mask, at, 0.0).r > 0.5)) {
                    continue;
                }
                const vec3  towards = EyeAt(at, there) - here;
                const float apart = length(towards);
                if (!(apart > 1e-4)) {
                    continue;
                }
                // Only what rises above the pixel's own surface: a sample a texel's middle away lies a little off the slice, and on a flat surface
                // would seem to.
                const vec3 way = towards / apart;
                if (dot(way, normal) < kAbove) {
                    continue;
                }
                const float weight = clamp((occlusion_.radius - apart) / (occlusion_.radius * kFalloff), 0.0, 1.0);
                if (!(weight > 0.0)) {
                    continue;
                }
                // Its front and a point the thickness behind it (further from the eye), as angles from the view; nearer the radius's edge, both
                // drawn back towards the surface's plane, so it hides less.
                const vec3  behind = towards - view * (kThickness * occlusion_.radius);
                const float front = mix(edge, sign_ * acos(clamp(dot(way, view), -1.0, 1.0)), weight);
                const float back = mix(edge, sign_ * acos(clamp(dot(normalize(behind), view), -1.0, 1.0)), weight);
                const float from = clamp((min(front, back) - lowest) / sector, 0.0, float(kSectors));
                const float to = clamp((max(front, back) - lowest) / sector, 0.0, float(kSectors));
                const uint  first_sector = uint(from + 0.5); // to the nearest sector's edge, neither side favoured
                const uint  count = uint(to + 0.5) - first_sector;
                if (count > 0u) {
                    hidden |= (count >= 32u ? 0xFFFFFFFFu : (1u << count) - 1u) << first_sector;
                }
            }
        }
        // The light between the surface's planes, less what comes through each run of hidden sectors.
        float light = LightTo(n + kHalfPi, n, cos_normal) - LightTo(lowest, n, cos_normal);
        uint  left = hidden;
        while (left != 0u) {
            const int  run_from = findLSB(left);
            const uint above = ~left & (0xFFFFFFFFu << uint(run_from));
            const int  run_to = above == 0u ? kSectors : findLSB(above);
            light -= LightTo(lowest + float(run_to) * sector, n, cos_normal) - LightTo(lowest + float(run_from) * sector, n, cos_normal);
            left = run_to >= kSectors ? 0u : left & (0xFFFFFFFFu << uint(run_to));
        }
        visible += projected_length * max(light, 0.0);
    }
    // Strength 0 darkens nothing; pow(0, 0) isn't defined.
    const float reaching = occlusion_.strength > 0.0 ? pow(clamp(visible / float(kSlices), 0.0, 1.0), occlusion_.strength) : 1.0;
    out_color = vec4(reaching, distance_, character, leaves);
}
