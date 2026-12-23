#pragma once

/**
 * @file
 * The model framework's stand-in rule (docs/MODEL_FRAMEWORK.md, "Stand-ins"): where the game draws a region of one of its pictures on flat
 * cards, a model is drawn in their place, laid over them in one of a few ways. A document kind built on it (vegetation.json,
 * world/vegetation.hpp) reads each rule's shared fields here and adds fields of its own. Which areas of which pictures the documents stand
 * in for is kept here too, so that two documents claiming one area are reported, not both drawn.
 */

#include <nlohmann/json.hpp>

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dc::data::stand_ins {

/** One rule: the game's cards it stands in for (a region of a picture), the model drawn in their place, and how that model is laid. */
struct Rule {
    std::string          picture;              /**< As packs name pictures: its first level's path without its extension, as export-png writes it. */
    std::array<float, 4> region{};             /**< u0, v0, u1, v1, from 0 to 1 (v down the picture), its first corner before its second. */
    std::string          model;                /**< A glTF from the data's root (a pack's). */
    bool                 only_joining = false; /**< Its cards taken only where they join another rule's in one group. */
    bool                 by_corners = false;   /**< Its groups are its cards joined by their corners, not those whose boxes overlap. */
    bool                 each_card = false;    /**< Its model laid along each card, not fitted to a group of them. */
    bool                 poles = false;        /**< Its model laid along each part (triangles joined by their corners), as a pole. */
};

/** The rule's fields as a document spells them, for a kind's report of the fields it doesn't read. */
inline constexpr std::array<std::string_view, 7> kFields = {"picture", "region", "model", "only_joining", "by_corners", "each_card", "poles"};

/** Whether name is one of the rule's fields. */
bool IsField(std::string_view name);

/**
 * Reads the rule's fields from a row of a document built on it. Throws std::runtime_error, naming the picture where it has one, for a field
 * missing or wrong, or for two ways of laying the model that don't go together. The row's other fields are the kind's: reading them, and
 * noting the ones nobody reads, is its own.
 */
Rule Read(const nlohmann::json &row);

/** Whether two rules stand in for overlapping regions of one picture. */
bool Overlap(const Rule &a, const Rule &b);

/** Throws std::runtime_error where two of one document's rules stand in for overlapping regions of one picture. */
void CheckOverlaps(std::span<const Rule> rules);

/**
 * Takes the regions a document's rules stand in for, for its kind, once the document is used (call it last in its parse, when nothing can
 * refuse it any more). It replaces whatever that kind claimed before, so a kind read again starts afresh, and a kind with no document
 * passes no rules. A rule over a region that a document of another kind already claims is left out (false in the result, at its place)
 * and said, naming both documents: a conflict in the mod report when they are in different packs, a problem otherwise (one pack's own
 * documents, or the data's). Kinds are read one after another at start-up, so the one read first keeps it.
 *
 * A kind holds one document's claims at a time, which suits a kind a pack replaces whole (native_config::Read); a kind every pack patches
 * (ReadEach) would need its claims kept by document. Claims are taken as the documents load at start-up: a kind read again later frees its
 * regions, but a rule another kind left out for them stays out until that kind is read again too.
 */
std::vector<bool> Claim(std::string_view kind, std::string_view source, std::span<const Rule> rules);

/** Forgets every kind's claims. */
void ForgetClaims();

} // namespace dc::data::stand_ins
