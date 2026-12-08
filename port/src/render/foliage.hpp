#pragma once

/**
 * @file
 * Leaves drawn as foliage (a prototype, roadmap CUTOUT_GEOMETRY): a pack model's material marked `"extras": {"foliage": true}`, such as the
 * plants converted from the game's cutouts, is lit as a plant's leaves (Noktus's MeshDraw::foliage): light wraps round and passes through
 * them, and the occlusion that closes them in counts a part. A draw says whether it's foliage (Scope).
 */

namespace dc::render::foliage {

/** Whether foliage is lit as such: never with DC_FOLIAGE=0, for comparing. */
bool On();

/** Around a surface's draw: whether it's a plant's leaves. Restored after. */
class Scope {
public:
    explicit Scope(bool foliage);
    ~Scope();
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    bool previous;
};

/** Whether the surface being drawn is lit as foliage (Scope), with it on. */
bool Wanted();

/** Around a generated plant's leaves: a volume of cards, not a sheet (Noktus's MeshDraw::volume). Restored after. */
class Volume {
public:
    Volume();
    ~Volume();
    Volume(const Volume &) = delete;
    Volume &operator=(const Volume &) = delete;

private:
    bool previous;
};

/** Whether the surface being drawn is a volume of leaves (Volume). */
bool InVolume();

} // namespace dc::render::foliage
