#pragma once

/**
 * @file
 * Scripts attached to things (docs/SCRIPTING.md, "Scripts attached to things"; roadmap/MOD_API_LUAU.md, slice L6), as Papyrus attaches a
 * script to a form or Godot one to a node: a script_attach document names things of one kind (by ID or tag), a pack's script and the
 * values of the properties the script declares. Each thing gets its own instance (self), and the game routes each of the thing's events
 * to it: an item's script hears that item used, a species' that species killed. Nothing runs for a thing no script is attached to.
 */

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "script/host.hpp"

namespace dc::script {

/** The kinds of things a script can be attached to. */
enum class Of : std::uint8_t {
    Item,
    Species,
    Dungeon,
    Town,
    Fish,
};

/** A script_attach document, read and checked. */
struct Attachment {
    std::string              id;     /**< The document's: namespace:name. */
    std::string              source; /**< Its file, as the log names it. */
    std::string              pack;   /**< The attaching pack's ID: the script is one of its own. */
    Of                       of = Of::Item;
    std::vector<std::string> things; /**< The things' IDs, tags expanded. */
    std::string              script; /**< Its path in the pack, under scripts/. */
    std::vector<Field>       properties;
};

/** A handler a kind of thing's script may have, and the event it hears: routed by the payload field that names the thing. */
struct AttachHandler {
    Of               of;
    std::string_view name; /**< The script's method: on_used. */
    Event            event;
    std::string_view routed_by; /**< The payload's field naming the thing: item. */
};

/** Every handler, by kind. */
std::span<const AttachHandler> AttachHandlers();

/** A kind's word, as documents write it: item, species, dungeon, town, fish. */
std::string_view OfWord(Of of);

/**
 * Every pack's script_attach documents (gameplay/scripts/<namespace>.<name>.json), in the packs' load order, each checked as it's read
 * (its things known, its script a path under scripts/); one that can't be used is reported (the mod report) and left out. After the
 * items, species, fish and tags it names.
 */
std::vector<Attachment> ReadAttachments();

} // namespace dc::script
