// A path's ground (MeshDraw::path_map), shared by the scene's draw of it (draw2d.frag, MESH) and the ground grass's map (ground_map.frag), so the
// dirt's edge and where the grass stops are one line. The path map, at the path picture's own uvs: red how high its earth stands (1 its top, falling
// over its bank to the floor at its edge, its stones and ruts on top), green how far inside the picture's edge (0.5 on it, 1 a tenth of the
// picture's width in, 0 as far out).

// A value noise at the picture's uvs: smooth, its lattice 1/16 of the picture, and a finer one at 1/48 for a ragged line. -1 to 1.
float PathHash(vec2 cell) {
    return fract(sin(dot(cell, vec2(127.1, 311.7))) * 43758.5453) * 2.0 - 1.0;
}

float PathValueNoise(vec2 at) {
    const vec2 cell = floor(at);
    const vec2 within = fract(at);
    const vec2 eased = within * within * (3.0 - 2.0 * within);
    const float a = PathHash(cell);
    const float b = PathHash(cell + vec2(1.0, 0.0));
    const float c = PathHash(cell + vec2(0.0, 1.0));
    const float d = PathHash(cell + vec2(1.0, 1.0));
    return mix(mix(a, b, eased.x), mix(c, d, eased.x), eased.y);
}

float PathNoise(vec2 uv) {
    return 0.65 * PathValueNoise(uv * 16.0) + 0.35 * PathValueNoise(uv * 48.0 + 17.0);
}

// How much of the dirt covers a place, 0 to 1: the picture's edge moved inwards by the noise, never out past it (the picture's clear texels carry
// no dirt's colour), softened over a little of the picture.
float PathCoverage(float edge, vec2 uv) {
    const float inside = (edge - 0.5) * 2.0;            // 0 on the edge, 1 a tenth of the picture in
    const float eaten = 0.2 + 0.2 * PathNoise(uv);      // how far in the dirt gives way to the grass: 0 to 0.4
    return smoothstep(eaten, eaten + 0.24, inside);
}

// The light on a path's earth by its height (red) and how far inside its edge (green): its bank's foot in its own shadow, a light lip where the
// bank tops out (near the edge only, not on the stones and ruts of its top), the top as drawn.
float PathShade(float height, float edge) {
    const float up_the_bank = smoothstep(0.45, 0.95, height);
    const float bank = 1.0 - smoothstep(0.72, 0.85, edge); // the bank is the picture's first 4% in, green 0.7
    const float lip = smoothstep(0.8, 0.93, height) * (1.0 - smoothstep(0.93, 1.0, height)) * bank;
    return mix(0.6, 1.0, up_the_bank) + 0.12 * lip;
}
