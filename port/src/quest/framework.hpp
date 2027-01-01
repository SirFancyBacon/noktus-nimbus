#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dialog/framework.hpp"
#include "item/framework.hpp"

/**
 * Quests (docs/QUEST_FRAMEWORK.md). A quest is a state machine: named stages, its own numbers, rules
 * that move it on when a condition holds, and choices it adds to NPCs' conversations. A quest reaches
 * the game only through quest::IGame, so it runs the same against the save data in play and against a
 * fake in a test. Like dialog_framework.hpp, this header includes no PS2 headers.
 */
namespace dc::quest {

/**
 * Text a quest shows: its key in lang/<language>.json, and the English for a language without it.
 */
struct Text {
    std::string_view key;
    std::string_view english;
};

/**
 * One item a quest's shop sells, at the quest's price.
 */
struct ShopGood {
    int item = -1;
    int price = 0;
};

/**
 * Who stands behind a quest's shop counter.
 */
enum class Shopkeeper : uint8_t {
    Speaker, /**< The NPC the conversation was with, by their town model; look_of_shop's where it cannot be. */
    Retail,  /**< look_of_shop's own shopkeeper. */
};

/**
 * The shopkeeper's lines a quest's shop can give, by when the shop screen shows them.
 */
enum class ShopLine : uint8_t {
    Greeting,       /**< Opening the shop. */
    Browsing,       /**< The cursor on the shop's goods. */
    Selling,        /**< The cursor on the player's own items. */
    NotEnoughMoney, /**< A purchase the player cannot pay for. */
    NoRoom,         /**< A purchase the player has no room for. */
    Confirm,        /**< Asking to settle up. */
    Thanks,         /**< A purchase made. */
    Goodbye,        /**< Leaving. */
};

/**
 * A shop screen a quest opens: retail's item shop screen, with the quest's goods, prices, shopkeeper
 * and lines, laid out as retail shop look_of_shop is (where its shopkeeper stands, and the lines the
 * quest does not give). Retail's shops keep their own.
 */
struct ShopSpec {
    int                                    look_of_shop = 0;
    std::vector<ShopGood>                  goods;
    std::string                            stock; /**< A shop's ID (docs/SHOPS.md) selling in place of goods. */
    Shopkeeper                             keeper = Shopkeeper::Speaker;
    std::vector<std::pair<ShopLine, Text>> lines;
};

// What the save holds (CSaveData's game_flags, game_int_flag and map_flags), which a quest's step and a script's call must name within.
inline constexpr int kGameFlags = 256 * 32;
inline constexpr int kGameNumbers = 32;
inline constexpr int kMaps = 80;
inline constexpr int kMapFlags = 16 * 32; /**< A map's flags are 1 to kMapFlags - 1. */

/**
 * A character's life and water, as the party's gauges hold them.
 */
struct Life {
    int    hp = 0;
    int    max_hp = 0;
    double water = 0.0; /**< As the gauge holds it, ten to a drop. */
    double max_water = 0.0;
};

/**
 * The ailments a character can have, retail's (CUserStatus::ailments), as bits of IGame::Ailments: 1 << Freeze and on. Stamina is the
 * Stamina Drink's, a help; freeze and stamina run on a timer, the others until cured or the dungeon is left.
 */
enum class Ailment : std::uint8_t {
    Freeze,
    Stamina,
    Poison,
    Curse,
    Goo
};
inline constexpr int kAilments = 5;

/**
 * Why the character being played can't be switched to another now (IGame::SwitchRefusal), the game's own quick change's refusals.
 */
enum class Switch : std::uint8_t {
    Allowed,
    NotInDungeon,   /**< Characters are changed in a dungeon only. */
    Busy,           /**< Not under the player's control, or an attack or action under way. */
    RestrictedZone, /**< A floor's zone that keeps the party as it is (the quick change's first message). */
    OsmondGround,   /**< Osmond on the ground he can't be changed on (its second). */
    NotInParty,     /**< That one hasn't joined. */
    KnockedOut,     /**< That one has no life. */
};

// The game's sound effects' table (GetSeInfo): numbers 0 to 2,799, those of 100 up the area's, the characters' and the voices' own.
inline constexpr int kSoundEffects = 2800;

// A character's weapon slots (CUserStatus's chara_weapons): ten held, an eleventh the overflow the game makes them throw one away from.
inline constexpr int kWeaponSlots = 10;

/**
 * One weapon a character holds (WEAPON_HAVE), as a script reads and changes it. Retail's caps hold for what's set: attack 1 to the
 * weapon's most, endurance and speed to 99, magic to its most, the most durability 1 to 99, each element and family 0 to 99.
 */
struct WeaponCopy {
    int                 item = 0; /**< Its item number. */
    int                 level = 0;
    int                 attack = 0;
    int                 endurance = 0;
    int                 speed = 0;
    int                 magic = 0;
    int                 max_durability = 0;
    double              durability = 0.0; /**< As the gauge holds it, fractions and all. */
    int                 abs = 0;          /**< ABS toward the next level. */
    int                 abs_max = 0;      /**< The ABS the next level takes (GetWeaponMaxExp). */
    std::array<int, 5>  elements{};       /**< fire, ice, thunder, wind, holy */
    std::array<int, 10> families{};       /**< dragon, undead, marine, rock, plant, beast, sky, metal, mimic, mage */
    int                 synthesis = 0;    /**< Synthesis points, drawn as stars. */
    bool                equipped = false;
};

/**
 * A live monster on the dungeon floor as the game holds it (a pack's script's entities.* calls).
 */
struct MonsterState {
    int   hp = 0;
    int   max_hp = 0;
    int   defense = 0;
    int   reward_exp = 0;   /**< What the weapon that defeats it gains. */
    int   reward_money = 0; /**< The least money it drops. */
    int   drop_item = -1;   /**< The item it drops, or -1. */
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    bool  revealed = true; /**< Out of its treasure chest (a mimic in one isn't). */
    bool  in_play = true;  /**< Taking part: near enough and not held back by the view limit (a monster's tick runs only then). */
    float knockback = 1.0f; /**< Its species' scale on knockback: 0 for one no blow moves. */
};

/** A timed status a script gives a live monster (game.combat.status_add): retail's slowing and stop. */
enum class MonsterStatus : std::uint8_t { Slow, Stop };

/** What giving a monster a status did. */
struct MonsterStatusResult {
    enum class Refused : std::uint8_t {
        No,
        Immune,      /**< Its species takes no status (status_chance 0), as retail's statuses don't take on it. */
        OtherStatus, /**< A slow under a stop, poison or anger, as a slowing hit isn't taken. */
        Slowed,      /**< A slow on one the game slowed, which lasts until a stop, poison or anger ends it. */
    };
    Refused refused = Refused::No;
    int     previous = 0; /**< Its timer before, in ticks. */
    int     frames = 0;   /**< Its timer now. */
};

/** What a script's transition (game.world.transition) goes to: a town or a dungeon, by number (world/ids.hpp). */
enum class TransitionTo : std::uint8_t { Town, Dungeon };

/** What asking for a transition did. */
enum class Transition : std::uint8_t {
    Asked,      /**< Queued: made at the town's next frame of walking, as the Move menu makes a jump. */
    Here,       /**< The place the player is in: nothing asked. */
    NotOffered, /**< A place the world map doesn't offer now (not held yet, not visited, not one of its places). */
    NotInTown,  /**< Not asked from a town's ground (a dungeon, an interior). */
};

/** One of the game's own effects a script plays at a point (game.effects.burst). */
enum class Burst : std::uint8_t { Explosion, Heal, Sparks, Guard, Impact };

/**
 * Stats a script sets on a live monster: those given.
 */
struct MonsterStats {
    std::optional<int> hp;
    std::optional<int> max_hp;
    std::optional<int> defense;
    std::optional<int> reward_exp;
    std::optional<int> reward_money;
    std::optional<int> drop_item; /**< -1 for none. */
};

/**
 * What a quest, or a pack's script (script/calls.cpp), can ask of the game and do to it.
 */
class IGame {
public:
    virtual ~IGame() = default;

    /**
     * Items the player carries (the pack and the stored items).
     */
    virtual int ItemCount(int item) const = 0;
    /**
     * Gives the player one item, as a pickup does: a dungeon item into the pack, a weapon to the
     * character who wields it. False, changing nothing, where there is no room for it.
     */
    virtual bool GiveItem(int item) = 0;
    /**
     * Takes one item from the player: false, changing nothing, where they have none.
     */
    virtual bool TakeItem(int item) = 0;

    /**
     * The money the player has.
     */
    virtual int Money() const = 0;
    /**
     * Takes amount from the player: false, changing nothing, where they have less than amount.
     */
    virtual bool SpendMoney(int amount) = 0;
    /**
     * Gives the player amount, up to the most the game holds.
     */
    virtual void EarnMoney(int amount) = 0;

    /**
     * Whether the player has the item anywhere: the pack or the stored items.
     */
    virtual bool HasItemAnywhere(int item) const = 0;

    /**
     * The deepest floor reached in a dungeon (0 is the Divine Beast Cave), or -1 if never entered.
     */
    virtual int DeepestFloor(int dungeon) const = 0;
    /**
     * A dungeon's count as the town scripts read it (CSaveData::QuestDungeon): 0 until the player has
     * been in.
     */
    virtual int DungeonCount(int dungeon) const = 0;
    /**
     * Game flags, 0 to 8191 (_SGET_GAME_FLAG, _SSET_GAME_FLAG), as the town scripts read and set them.
     * Setting one changes what retail does: a quest sets only flags it knows the meaning of.
     */
    virtual bool GameFlag(int flag) const = 0;
    virtual void SetGameFlag(int flag, bool on) = 0;
    /**
     * The 32 game numbers (_SGET_GAME_INT_FLAG, _SSET_GAME_INT_FLAG).
     */
    virtual int  GameNumber(int slot) const = 0;
    virtual void SetGameNumber(int slot, int value) = 0;
    /**
     * A map's flags, as the scripts read them (_SGET_MAP_FLAG): set where the save holds 0.
     */
    virtual bool MapFlag(int map, int flag) const = 0;
    virtual void SetMapFlag(int map, int flag, bool on) = 0;

    /**
     * Georama, by town (0 Norune, 1 Matataki, 2 Queens, 3 Muska Lacka, 4 Yellow Drops) and part (0 to
     * 23, as the town's parts are numbered): the town the player is in as it stands, any other as its
     * save keeps it.
     */
    virtual bool PartObtained(int town, int part) const = 0;
    /**
     * Copies of the part standing in the town.
     */
    virtual int PartPlaced(int town, int part) const = 0;
    /**
     * Every element the part wants is in place (CEditPartsInfo::CheckComplete).
     */
    virtual bool PartComplete(int town, int part) const = 0;
    /**
     * The part's completion event has run (CEditPartsInfo::GetCompEvent): Norune's part 7 is Gaffer's Buggy.
     */
    virtual bool PartEventDone(int town, int part) const = 0;
    /**
     * A villager's georama request is met (_SCHECK_REQUEST): request n of the town, 0 to 23.
     */
    virtual bool RequestMet(int town, int request) const = 0;
    /**
     * A villager, by the number the dialog framework gives them, is back in the town: their house
     * stands and they are in it (_CHECK_VILLAGER). Known only for the town the player is in; false
     * for any other.
     */
    virtual bool VillagerHome(int town, int villager) const = 0;
    /**
     * How many have joined the party, in the order they join: Toan (1), Xiao (2), Goro, Ruby,
     * Ungaga, Osmond.
     */
    virtual int PartySize() const = 0;

    /**
     * The dungeon being played (0 the Divine Beast Cave), or -1 outside one.
     */
    virtual int Dungeon() const { return -1; }

    /**
     * The floor being played, counted from 1 as the floor select counts them, or -1 outside a dungeon.
     */
    virtual int Floor() const { return -1; }

    /**
     * Whether a save is being played: in a town or a dungeon, not on the title, a movie or a loading screen. Scripts' calls that read or
     * change the save need one.
     */
    virtual bool InPlay() const { return true; }

    /**
     * Whether the player walks freely: in play, with no menu, talk, event, fishing or game over that the game's own code is in the middle
     * of. Scripts' calls that change the save need it, as code partway through a menu or an event doesn't expect the bag or the money
     * to change under it.
     */
    virtual bool FreePlay() const { return InPlay(); }

    /**
     * The character being played, 0 Toan to 5 Osmond.
     */
    virtual int ActiveCharacter() const { return 0; }

    /** The active character's action gauge, their stamina, 0 to 100, in a dungeon; none elsewhere (docs/COMBAT_FRAMEWORK.md, "Stamina"). */
    [[nodiscard]] virtual std::optional<double> Stamina() const { return std::nullopt; }

    /** Sets the active character's action gauge, 0 to 100, in a dungeon: false elsewhere. */
    virtual bool SetStamina(double stamina) {
        (void)stamina;
        return false;
    }

    /**
     * A character's life and water (0 Toan to 5 Osmond).
     */
    virtual Life CharacterLife(int character) const = 0;
    /**
     * Sets a character's life at once, 1 to its maximum (a gauge moving stops where it's set).
     */
    virtual void SetCharacterHp(int character, int hp) = 0;
    /**
     * Sets a character's water at once, 0 to its maximum.
     */
    virtual void SetCharacterWater(int character, double water) = 0;

    /**
     * A character's ailments (0 Toan to 5 Osmond), bits 1 << Ailment; 0 where no save is played.
     */
    virtual int Ailments(int character) const {
        (void) character;
        return 0;
    }

    /**
     * Cures a character's ailment as a cure item does, the freeze and stamina timer stopped where neither is left. Whether they had it.
     */
    virtual bool CureAilment(int character, Ailment ailment) {
        (void) character;
        (void) ailment;
        return false;
    }

    /**
     * Whether the character being played could be changed to character now, as the quick change would allow it; Allowed where it could.
     */
    virtual Switch SwitchRefusal(int character) const {
        (void) character;
        return Switch::NotInDungeon;
    }

    /**
     * Asks for the character being played to be changed to character (SwitchRefusal Allowed), by the game's own change, at the start of
     * the dungeon's next frame of play: game.party.active_changed says when it's made, pack (a pack's ID) whose call asked. The
     * character being played calls off a change asked and not yet made.
     */
    virtual void AskSwitch(int character, std::string_view pack) {
        (void) character;
        (void) pack;
    }

    /** The live monster in slot (0 to 15) on the dungeon floor, in play or not, or none: out of a dungeon, an empty place, or one whose life
        is gone. */
    [[nodiscard]] virtual std::optional<MonsterState> Monster(int slot) const {
        (void)slot;
        return std::nullopt;
    }

    /**
     * Sets the stats given on slot's live monster, checked by the caller: its life within its most (a most alone keeps its share of life,
     * at least 1). False where Monster(slot) has none.
     */
    virtual bool SetMonsterStats(int slot, const MonsterStats &stats) {
        (void)slot;
        (void)stats;
        return false;
    }

    /**
     * Shoves slot's live monster along the ground's direction (x, z), of length 1, at speed (game units a tick), slowing by a tenth of it
     * each tick, both scaled by its species' knockback as a blow's are, taken as it next moves (once it's in play and its stop has worn
     * off). False where Monster(slot) has none.
     */
    virtual bool KnockMonster(int slot, float x, float z, float speed) {
        (void)slot;
        (void)x;
        (void)z;
        (void)speed;
        return false;
    }

    /**
     * Gives slot's live monster a status for frames ticks, extending its timer, never shortening it: stop as retail's stop takes (as it
     * begins, poison, slowing and anger end and the monster stands), slow as a slowing hit takes it (not under a stop, poison or anger),
     * counted down by the port (combat::ScriptSlow); neither on a species that takes no status. None where Monster(slot) has none.
     */
    virtual std::optional<MonsterStatusResult> GiveMonsterStatus(int slot, MonsterStatus status, int frames) {
        (void)slot;
        (void)status;
        (void)frames;
        return std::nullopt;
    }

    /**
     * Plays one of the game's effects once at (x, y, z) on the dungeon floor, drawn only (it strikes nothing, makes no sound): explosion
     * the bomb's blast at scale (0.1 to 4), with its shock wave past 1 (game::SetScriptBomb: a bomb takes its place back); heal the
     * healing sparkles, which retail draws round the character being played wherever they start, a heal playing starting over; sparks
     * and guard a blow's and a guarded blow's hit marks, their scatter by scale, bouncing 10 below the point, the next of the sixteen in
     * turn; impact Osmond's bullet's hit. A blast or an impact with none of its places free (three, sixteen) cuts short the oldest.
     * False, playing nothing, unless a dungeon floor is under the player's control (GAME_TASK_PLAY: not as one is built), or for an
     * explosion on a floor without the bomb's picture.
     */
    virtual bool PlayBurst(Burst kind, float x, float y, float z, float scale) {
        (void)kind;
        (void)x;
        (void)y;
        (void)z;
        (void)scale;
        return false;
    }

    /**
     * Asks for a jump to a town or a dungeon the world map offers now, from a town's ground while the player walks freely (the caller's
     * phase): made at the town's next frame of walking as the Move menu makes one (vanilla:world.map_jump's reason script), dropped
     * where the player no longer walks freely then.
     */
    virtual Transition AskTransition(TransitionTo kind, int number) {
        (void)kind;
        (void)number;
        return Transition::NotInTown;
    }

    /**
     * Plays one of the game's sound effects by its table number (0 to kSoundEffects - 1), at volume (0 to 127; -1 the table's own), as
     * the game's own code plays one (SndSePlay). False, playing nothing, where the number names no sound here (an empty row, a number
     * past the end of the area's, the chapter's or the voices' table).
     */
    virtual bool PlaySound(int effect, int volume) {
        (void) effect;
        (void) volume;
        return false;
    }

    /**
     * The save being played as the player numbers saves, 1 up; 0 for none (a new game, the autosave until saved to a numbered save).
     */
    virtual int SaveSlot() const { return 0; }

    /**
     * The character being played (save/characters.hpp: its folder's number, 1 up); 0 for none, or one begun at New Game and not saved yet.
     */
    virtual int SaveCharacter() const { return 0; }

    /**
     * The weapon in a character's slot (0 Toan to 5 Osmond; slots 0 to kWeaponSlots - 1), or none where it's empty or no save is played.
     */
    virtual std::optional<WeaponCopy> Weapon(int character, int slot) const {
        (void) character;
        (void) slot;
        return std::nullopt;
    }

    /**
     * Gives a weapon (an item number of a weapon) to its owner as a treasure box does, into their first empty slot. The slot it went to,
     * or -1 where the owner has no room (ten held) or no save is played.
     */
    virtual int GiveWeapon(int item) {
        (void) item;
        return -1;
    }

    /**
     * Sets what differs between copy and the held weapon of its stats, durability (1 to its most), ABS (0 to abs_max), elements and
     * families, each within retail's caps (WeaponCopy; attack from 1), the rest left as they are; the element in use (the player's choice)
     * is dropped where the weapon and its attachments no longer give it, and the weapon in hand follows at once. Its item, level,
     * abs_max, synthesis and equipped aren't changed. False where the slot is empty or the weapon has no data.
     */
    virtual bool SetWeapon(int character, int slot, const WeaponCopy &copy) {
        (void) character;
        (void) slot;
        (void) copy;
        return false;
    }

    /**
     * Line message of the town's villager message file, the one the NPCs' own conversations come
     * from, as GameTextDecode writes it; empty where the file has no such line.
     */
    virtual std::string TalkLine(int message) const = 0;

    /**
     * A system message (meswin/system: a town's name is 10 for Norune, 12 for Matataki), as the
     * player's data and language have it; empty where there is none.
     */
    virtual std::string SystemText(int message) const = 0;

    /**
     * Opens the shop once the conversation it was chosen in has ended.
     */
    virtual void OpenShop(ShopSpec shop) = 0;
    /**
     * Shows the player receiving an item, as the towns' events do (Toan holding it up, the jingle and
     * the message naming it), once the conversation has ended. Shows only: GiveItem gives. False
     * where the town cannot show it, and the quest says so itself.
     */
    virtual bool ShowItemReceived(int item) = 0;
};

/**
 * One quest's progress, as a save keeps it.
 */
struct Progress {
    std::string                stage;
    std::map<std::string, int> vars;
};

class Definition;

/**
 * A quest as its rules and choices see it: its progress and the game.
 */
class Context {
public:
    Context(const Definition &quest, Progress &progress, IGame &game);

    const std::string &QuestId() const;
    IGame             &Game() const;
    const std::string &Stage() const;
    bool               AtStage(std::string_view stage) const;
    /**
     * Moves the quest to stage, which must be one of its stages.
     */
    void SetStage(std::string_view stage);
    /**
     * A number the quest keeps, 0 until set.
     */
    int  Var(std::string_view name) const;
    void SetVar(std::string_view name, int value);

private:
    const Definition *quest;
    Progress         *progress;
    IGame            *game;
};

class Scene;
using SceneFn = std::function<void(Scene &)>;

/**
 * A conversation choice of a quest's, being acted on: the quest's context and the conversation.
 */
class Scene : public Context {
public:
    Scene(const Definition &quest, Progress &progress, IGame &game, dialog::ISessionController &session);

    /**
     * A page of text, then back to the page under it. "{page}" splits it; %1... are args.
     */
    void Say(Text text, std::vector<std::string> args = {});
    /**
     * A line of the NPC's own (IGame::TalkLine), said as Say says text; fallback where the town's
     * message file has none.
     */
    void SayTalkLine(int message, Text fallback);
    /**
     * A question with choices of the quest's own (Choice); cancelling goes back.
     */
    void Ask(Text prompt, std::vector<dialog::ChoiceItem> choices, std::vector<std::string> args = {});
    /**
     * A choice for Ask: on_select runs as a Scene of the same quest.
     */
    dialog::ChoiceItem Choice(Text label, SceneFn on_select,
                              dialog::ChoiceColor color = dialog::ChoiceColor::White) const;
    /**
     * Back to the page under this one, or out of the conversation from the NPC's menu.
     */
    void Back();
    /**
     * Ends the conversation.
     */
    void Close();
    /**
     * Ends the conversation and opens the shop.
     */
    void OpenShop(ShopSpec shop);
    /**
     * A page of text, as Say says it, that ends the conversation once read.
     */
    void SayThenClose(Text text, std::vector<std::string> args = {});
    /**
     * Shows a UI scene (a pack's ui_scene) in the conversation's place until it closes; then `then` runs as a choice of the quest does,
     * and the page under it shows.
     */
    void ShowScene(std::string_view scene_id, SceneFn then = {});

    dialog::ISessionController &Session() const { return *session; }

private:
    dialog::ISessionController *session;
};

using Condition = std::function<bool(const Context &)>;

/**
 * Matches any map or NPC in an NpcMatch.
 */
inline constexpr int kAny = -1;

/**
 * Which NPCs a choice is for: kAny, or an empty key, matches any.
 */
struct NpcMatch {
    int         map_no = kAny;
    int         npc_id = kAny;
    std::string mes_file_key;

    bool Matches(const dialog::NpcContext &npc) const;
};

/**
 * How many items with trait T the player carries, each counted as IGame::ItemCount counts it.
 */
template <class T>
int ItemCountWith(const IGame &game) {
    int count = 0;
    for (const item::Def *item : item::With<T>()) {
        count += game.ItemCount(item->number);
    }
    return count;
}

/**
 * Conditions, for rules and choices.
 */
Condition AtStage(std::string_view stage);
Condition AtStages(std::initializer_list<std::string_view> stages);
Condition HasItem(int item, int count = 1);
/**
 * At least count of the item with an ID, looked up as the condition is checked so a quest can be
 * built before the items are registered. Never holds for an ID no item has.
 */
Condition HasItem(std::string_view id, int count = 1);

/**
 * At least count items with trait T between them, of any kind: HasItemWith<item::Fish>() for any fish.
 */
template <class T>
Condition HasItemWith(int count = 1) {
    return [count](const Context &ctx) { return ItemCountWith<T>(ctx.Game()) >= count; };
}

Condition HasMoney(int amount);
Condition FloorReached(int dungeon, int floor = 0);
Condition DungeonStarted(int dungeon);
Condition GameFlagSet(int flag);
Condition GameNumberAtLeast(int slot, int value);
Condition MapFlagSet(int map, int flag);
Condition PartPlaced(int town, int part);
Condition PartComplete(int town, int part);
Condition RequestMet(int town, int request);
Condition VillagerHome(int town, int villager);
/**
 * Character chara (0 Toan, 1 Xiao, 2 Goro...) has joined the party.
 */
Condition PartyMember(int chara);
Condition EventDone(int town, int part);
Condition VarAtLeast(std::string_view name, int value);
Condition PartySizeAtLeast(int count);
/** The dungeon being played is one of these. */
Condition InDungeon(std::vector<int> dungeons);
/** A dungeon's floor from first to last (from 1) is being played. */
Condition FloorBetween(int first, int last);
Condition All(std::vector<Condition> conditions);
Condition Any(std::vector<Condition> conditions);
Condition Not(Condition condition);

/**
 * Something retail does by itself that a quest takes over, doing it in its own way: while the quest
 * is registered, the host holds retail's version back for the NPCs the quest names.
 */
enum class Retail : uint8_t {
    MayorSupplies, /**< The Mayor of Norune's talk script hands out supplies the player has none of, unasked, until Gaffer's Buggy is built. */
};

/**
 * A quest, as Builder makes it.
 */
class Definition {
public:
    struct Rule {
        std::string from;
        Condition   when;
        std::string to;
    };

    struct Option {
        NpcMatch            npc;
        Condition           when;
        Text                label;
        dialog::ChoiceColor color = dialog::ChoiceColor::White;
        SceneFn             on_select;
    };

    struct Takeover {
        NpcMatch npc;
        Retail   behaviour;
    };

    const std::string &Id() const { return id; }

    const std::vector<std::string> &Stages() const { return stages; }

    const std::string &FirstStage() const { return stages.front(); }

    bool HasStage(std::string_view stage) const;

    const std::vector<Rule> &Rules() const { return rules; }

    const std::vector<Option> &Options() const { return options; }

    const std::vector<Takeover> &Takeovers() const { return takeovers; }

private:
    friend class Builder;

    std::string              id;
    std::vector<std::string> stages;
    std::vector<Rule>        rules;
    std::vector<Option>      options;
    std::vector<Takeover>    takeovers;
};

/**
 * Puts a quest together:
 *
 *   quest::Builder("lost_ring")
 *       .Stages({"hidden", "offered", "asked", "done"})
 *       .Advance("hidden", quest::FloorReached(0), "offered")
 *       .Option(villager, quest::AtStage("offered"), {"quest.lost_ring.ask", "Lost ring"}, Tell)
 *       .Build();
 */
class Builder {
public:
    explicit Builder(std::string id);

    /**
     * The quest's stages; it starts at the first.
     */
    Builder &Stages(std::initializer_list<std::string_view> stages);
    Builder &Stages(std::vector<std::string> stages);
    /**
     * A rule: at stage from, once when holds, the quest moves to stage to.
     */
    Builder &Advance(std::string_view from, Condition when, std::string_view to);
    /**
     * A choice the quest adds to the menu of the NPCs npc matches, while when holds.
     */
    Builder &Option(NpcMatch npc, Condition when, Text label, SceneFn on_select,
                    dialog::ChoiceColor color = dialog::ChoiceColor::White);
    /**
     * Holds retail's own behaviour back for the NPCs npc matches: the quest does it instead.
     */
    Builder &TakesOver(NpcMatch npc, Retail behaviour);

    /**
     * The quest; throws std::logic_error for one with no stages, or a rule or stage name that is not
     * one of its stages.
     */
    Definition Build();

private:
    Definition quest;
};

/**
 * Adds a quest to the ones the game knows, at its first stage or as a save already read keeps it.
 */
void Register(Definition quest);
/**
 * Forgets every quest and its progress (for tests).
 */
void              Clear();
const Definition *Find(std::string_view id);
const Progress   *FindProgress(std::string_view id);
/**
 * The registered quests' IDs, in the order they were registered (an NPC's menu's order).
 */
std::vector<std::string> Ids();

/**
 * Sets a registered quest's number to change(its value), from outside its rules and choices (what it
 * counts as it happens: fishing's catches). False for a quest that isn't registered.
 */
bool ChangeVar(std::string_view quest, std::string_view name, const std::function<int(int)> &change);

/**
 * Moves a registered quest to one of its stages from outside its rules and choices (a UI scene's action). False for a quest that isn't
 * registered or a stage it doesn't have, which changes nothing.
 */
bool ChangeStage(std::string_view quest, std::string_view stage);

/**
 * The game quests act on; until it is set, rules and choices do nothing.
 */
void   SetGame(IGame *game);
IGame *Game();

/**
 * Applies the rules until none moves a quest on.
 */
void Evaluate();
/**
 * The choices quests add for an NPC, after Evaluate: a Dialog option provider.
 */
void CollectOptions(const dialog::NpcContext &npc, std::vector<dialog::ChoiceItem> &out);
/**
 * Whether a registered quest takes behaviour over from retail for an NPC.
 */
bool TakesOver(const dialog::NpcContext &npc, Retail behaviour);

/**
 * A new game: every quest at its first stage, with no numbers.
 */
void ResetProgress();
/**
 * The progress of every quest, as JSON for the save's folder. A quest the save had that is no
 * longer registered (a mod taken out) is kept and written back as it was.
 */
std::string SaveJson();
/**
 * Progress from SaveJson's text; false, with every quest reset, for text that is not that.
 */
bool LoadJson(std::string_view json);

} // namespace dc::quest
