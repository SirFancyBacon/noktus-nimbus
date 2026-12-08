// A plant swayed by the wind (MeshDraw::sway), in its object: shared by the screen's draw of it (mesh.vert) and its shadow's (shadow.vert), so the
// two move as one. Firm at its foot (base), freest at its top, by the square of how far up it is: its top goes along the wind as far as bend,
// and its parts flutter of themselves, each at its own phase, by flutter at the top.
vec3 Swayed(vec3 p, float base, float height, vec3 bend, float flutter, float time) {
    const float tall = max(height, 1e-6);
    const float up = clamp((p.y - base) / tall, 0.0, 1.0);
    const float phase = dot(p.xz, vec2(1.7, 2.3)) / tall * 6.2831853 + p.y / tall * 4.0;
    const vec3  wave = vec3(sin(time * 2.1 + phase), 0.6 * sin(time * 2.9 + 1.3 * phase), cos(time * 1.7 + 0.7 * phase));
    return p + bend * (up * up) + wave * (flutter * up);
}
