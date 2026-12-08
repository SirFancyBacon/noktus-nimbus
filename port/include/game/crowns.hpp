#pragma once

/**
 * @file
 * Generated vegetation in place of the game's cutout tree crowns (docs/VEGETATION.md): a piece of the map whose cards show a crown's picture
 * (a region of an atlas, as vegetation.json's rules name it) draws a generated crown fitted to each tree's cards, its cards left out while it
 * does. Found as each piece's visual is built, before it's finished; drawn with the piece, at its matrix, in its shadows too.
 */

#include <array>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace dc::render {
struct Draw3DVisual;
} // namespace dc::render

namespace dc::game::crowns {

/** A kind of crown: the picture its cards show (as packs name pictures), the region of it that's the crown (u0, v0, u1, v1), its model. */
struct Rule {
    std::string          picture;
    std::array<float, 4> region{};
    std::string          model; /**< A glTF from the data's root (a pack's), its nearest level the node "lod0", the next "lod1". */
};

/** The rules, from vegetation.json (world::vegetation); none: the game's crowns as it drew them. Pieces built after take them. */
void SetRules(std::vector<Rule> rules);

/** The rules as set. */
std::vector<Rule> Rules();

/** A tree's crown cards' box, in the piece's space, and the rule they're of. */
struct Tree {
    std::array<float, 3> low{};
    std::array<float, 3> high{};
    int                  rule = -1;
};

/**
 * Find's first step: moves a visual's triangles on a rule's picture (picture_of names a texture handle's) whose every corner lies within its
 * region into strips of their own after each strip's others, marked stood_in, and returns the trees they make (cards whose boxes overlap,
 * whichever rule's; a tree the rule of the most of its cards). The visual unchanged and none where it has no such cards.
 */
std::vector<Tree> SplitCards(render::Draw3DVisual &visual, std::span<const Rule> rules, const std::function<std::string(int)> &picture_of);

/**
 * Marks a visual's crown cards (its triangles on a rule's picture, every corner within the region) as stood in, in strips of their own, and
 * gives it a stand-in drawing a generated crown fitted to each tree's cards (cards whose boxes overlap). Before the visual is finished; nothing
 * where it has none or the rule's model can't be read.
 */
void Find(render::Draw3DVisual &visual);

} // namespace dc::game::crowns
