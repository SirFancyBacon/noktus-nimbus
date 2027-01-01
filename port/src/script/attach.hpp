#pragma once

/**
 * @file
 * Scripts attached to things (docs/SCRIPTING.md, "Scripts attached to things"; roadmap/MOD_API_LUAU.md, slice L6), as Papyrus attaches a
 * script to a form or Godot one to a node: a script_attach document names things of one kind (by ID or tag), a pack's script and the
 * values of the properties the script declares. Each thing gets its own instance (self), and the game routes each of the thing's events
 * to it: an item's script hears that item used, a species' that species killed; and each of the game's decisions about the thing, which
 * its decide_ handlers take part in as a hook's handler does (game.hooks.add): a species' script decides that species' damage. Nothing
 * runs for a thing no script is attached to.
 */

#include <cstdint>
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
    Villager, /**< A town's villager: "<town ID>/<the dialog framework's number>", vanilla:norune/3. */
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
    std::string_view also_by;   /**< A number field after it, for a thing named by two (a villager: town, then villager); empty for none. */
    std::string_view since = "1.0.0"; /**< The game's version it came in (X.Y.Z), as Call's. */
};

/** Every handler, by kind. */
std::span<const AttachHandler> AttachHandlers();

/**
 * A decision a kind of thing's script may take part in, and the hook it's made by: a decide_ handler, called as the game decides with the
 * thing's self and the hook's fields, as a game.hooks.add handler is (and held to its rules), routed by the field naming the thing.
 */
struct AttachDecision {
    Of               of;
    std::string_view name;      /**< The script's method: decide_price. */
    std::string_view hook;      /**< The hook's ID: vanilla:shop.price. */
    std::string_view routed_by; /**< The hook's field naming the thing: item. */
    std::string_view also_by;   /**< A number field after it, as AttachHandler's. */
    std::string_view since = "1.0.0"; /**< The game's version it came in (X.Y.Z), as Call's. */
};

/** Every decision, by kind. */
std::span<const AttachDecision> AttachDecisions();

/**
 * The routing key of a thing named by its field's text and, where there's a second, its number: the thing's ID as a script_attach
 * document gives it (vanilla:bread, vanilla:norune/3).
 */
std::string RouteKey(std::string_view text, const std::int64_t *number = nullptr);

/** A kind's word, as documents write it: item, species, dungeon, town, fish, villager. */
std::string_view OfWord(Of of);

/**
 * Every pack's script_attach documents (gameplay/scripts/<namespace>.<name>.json), in the packs' load order, each checked as it's read
 * (its things known, its script a path under scripts/); one that can't be used is reported (the mod report) and left out. After the
 * items, species, fish and tags it names.
 */
std::vector<Attachment> ReadAttachments();

} // namespace dc::script
