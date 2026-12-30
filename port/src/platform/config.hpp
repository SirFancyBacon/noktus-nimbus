#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "platform/settings.hpp"

namespace dc::platform {

/**
 * The shape of the picture: the window's own, or 4:3 as on the PS2.
 */
enum class ConfigAspect {
    Auto,
    FourThree,
};

/** video.hdr: what's sent to a display in HDR. */
enum class ConfigHdr {
    Off,
    Hdr10,
    ScRgb,
};

/** video.anti_aliasing: how Noktus smooths edges, at the picture's own size. */
enum class ConfigAntiAliasing {
    Off,
    Smaa,
    Taa,
    Fsr,  /**< AMD's FSR 3.1 at the picture's own size, where the GPU runs it: TAA elsewhere. */
};

/**
 * The game's own Options screen settings, which retail keeps in each save: here they hold for every
 * save, and the save's copy follows them. config.json keeps each in the section of the screen's page
 * that shows it: audio.sound, input.vibration, video.soft_focus, the rest under game.
 */
struct ConfigGameOptions {
    bool save_cursor_position = true;
    bool vibration = true;
    bool fast_messages = false;
    bool stereo = true;
    bool clock = true;
    bool fast_time = false;
    int  map = 2; /**< The dungeon map's density, 1 to 3; 0 hides it. */
    bool enemy_damage = true;
    bool player_damage = true;
    bool enemy_hp = true;
    bool names = true;
    bool soft_focus = true;

    bool operator==(const ConfigGameOptions &) const = default;
};

/**
 * The gain of the Options screen's 100% volume: the sound's full level was too loud to play at (the owner, 2026-11-28), so 100% plays at 80%
 * of it, and each lower step in proportion. audio.master_volume keeps its 0 to 1 the screen shows.
 */
constexpr float kFullVolumeGain = 0.8f;

/**
 * Every setting config.json holds: the host's, the game's Options screen's and the port's own.
 */
struct Config : HostSettings {
    /**
     * packs: each pack's settings as the player chose them (docs/DOCUMENTS.md, "Pack settings"), by the pack's ID and the setting's, each value
     * as JSON text; a setting left out takes its default. Written into the pack's documents as they're read at the next start.
     */
    std::map<std::string, std::map<std::string, std::string>> pack_settings;
    /**
     * input.pack_bindings: the keys the player chose for packs' actions (docs/SCRIPTING.md, `input.bind`) on the Mods page, by the action's
     * ID (pack:action), each a key, mouse button or gamepad button as input.bindings names them; an action left out is on the pack's own.
     */
    std::map<std::string, std::vector<std::string>> pack_key_bindings;
    bool debug_mode = false;
    bool qte_always_win = false;
    bool element_quick_select = false;
    bool swap_keeps_lock_on = false;
    bool autosave = true;
    bool text_wipe = false; /**< Enables the developer text comparison and tuning tool. */
    bool interpolation = true;
    ConfigAspect          aspect = ConfigAspect::Auto;
    float                 ui_scale = 1.0f;
    float render_scale = 1.0f;
    /**
     * video.render_height: a height the world is drawn at, picked from Render Resolution's named steps (720p, 1080p...), kept on any screen and held
     * to the window's; 0 takes video.render_scale, a share of the window's height.
     */
    int               render_height = 0;
    float             detail_distance = 0.0f;
    float             shadow_distance = 0.0f;
    int               anisotropy = 16; // the Quality row's High
    ConfigAntiAliasing anti_aliasing = ConfigAntiAliasing::Smaa; /**< The cheaper of the two, the owner's choice of 2026-11-16. */
    int               supersampling = 1; /**< video.supersampling: samples a pixel, 1 (off), 2 or 4: the picture drawn larger and filtered down. */
    ConfigHdr         hdr = ConfigHdr::Off;
    int               hdr_paper_white = 0; // nits; 0 takes what the system says
    int               hdr_peak = 0;        // nits; 0 takes what the system says
    bool              high_detail_meshes = true; /**< video.high_detail_meshes: the High Detail Meshes pack's models (the default, the owner's of 2026-12-09), or off, the game's own cards where they'd stand in; older files' video.vegetation reads as it. */
    bool              enhanced_cloth = true;      /**< video.cloth: false runs the PS2's cloth, true (the default, the owner's of 2026-12-02) also keeps it out of the body. */
    bool              pack_textures_game_size = false; /**< video.pack_textures: a pack's textures at the detail it gives them ("full"), or at the game's own size ("game"), for less GPU memory. */
    bool               planar_reflections = true;  /**< video.reflections: water reflects the scene mirrored in it (planar), or what's on the screen (screen). */
    int                shadow_quality = 2;         /**< video.shadow_quality: the sun's shadows, 0 to 3 ("low" to "ultra"): the map's size and how far they reach. */
    bool               grass = true;               /**< video.grass: ground grass grown on the towns' grass (roadmap GENERATED_VEGETATION); a Quality preset's (Low off). */
    int                vegetation_distance = 1;    /**< video.vegetation_distance: 0 near, 1 medium, 2 far: how far round the player grass is whole, and how far it reaches. */
    bool               surface_detail = true;      /**< video.surface_detail: the world's surfaces drawn with their normal and occlusion maps, or flat as the PS2 drew them. Not a Quality preset's. */
    bool               ambient_occlusion = true;   /**< video.ambient_occlusion: corners and where things meet darkened. */
    int                point_lights = 256;         /**< video.lights: the most lamps and fires lighting the scene, the nearest: 32, 64, 128 or 256. */
    bool               real_water = true;          /**< video.water: water as real water ("real"), or as the game drew it ("original"). */
    bool               glow = true;                /**< video.glow: light past white spreads around what gives it, and flames and lamps glow. */
    bool               quality_settled = true;     /**< video.quality_settled: false from a first start's pick of the Quality preset (options/quality_pick) until play has checked it. */
    bool               seven_one = false; /**< audio.sound "7.1": surround (HostSettings::surround) for 7.1 speakers rather than 5.1. */
    bool               cubic_interpolation = true; /**< audio.interpolation: a cubic between samples ("cubic", crisper; the owner's default of 2026-11-21), or the PS2's Gaussian ("ps2", its soft top). */
    float             mouse_camera_return = 0.2f; /**< Third-person vertical return after the mouse (or the Modern camera's stick) tilts it: 0 holds height, 1 is retail's rate. */
    bool              radial_dead_zone = true;    /**< input.dead_zone: true (radial) measures from the centre, false (axial) zeroes each stick axis on its own. */
    float             dead_zone_size = 0.15f;     /**< input.dead_zone_size: the share of a stick's travel the game doesn't read, 0 to 0.4 (retail's was about 0.29 at the default stick sensitivity). */
    bool              camera_modern = true;       /**< input.camera: "modern", the right stick turns and tilts the third-person cameras at a speed (input/stick_camera), or "original", the PS2's. */
    int               camera_speed_x = 5;         /**< input.camera_speed_x: how fast the Modern camera turns at the stick's full tilt, 1 to 10. */
    int               camera_speed_y = 5;         /**< input.camera_speed_y: how fast the Modern camera tilts at the stick's full tilt, 1 to 10. */
    bool              control_type_b = false;     /**< input.controls: "type_b", the field's modern button layout (input/controls: R1 attacks, L1 guards, R3 locks on...), or "type_a", the PS2's. */
    bool              camera_auto_turn = false;   /**< input.camera_auto_turn: the Modern camera swings behind a walking character as the PS2's does (the Original camera always does). */
    ConfigGameOptions options;
    bool              discord_rich_presence = true;
    /**
     * game.language: 0 asks at start-up, as retail does; 2 to 6 is the language to start in
     * (LanguageCode: English, Francais, Deutsch, Italiano, Espanol) and skips the language screen.
     */
    int language = 0;
    /**
     * video.text_shadow and video.glyph_shadow: how strong the shadow under the TrueType message text and
     * under the button symbols in it is, in percent in steps of 5. 0 casts none, 50 is the soft shadow
     * (the letters' default), 100 the deep one. The symbols' is lighter, because a solid shape stacks
     * the shadow where a thin stroke does not.
     */
    int text_shadow = 50;
    int glyph_shadow = 25;
    /**
     * video.name_shadow, video.floor_shadow and video.boss_shadow: the same shadow under the pictures of text the
     * localization draws in place of the disc's (localize_texture.hpp): the area name cards, the dungeon floor
     * labels and the bosses' names. Same scale as text_shadow; they take effect from the next area loaded.
     */
    int name_shadow = 50;
    int floor_shadow = 50;
    int boss_shadow = 50;

    Config() {}

    bool operator==(const Config &) const = default;
};

/**
 * The settings in effect.
 */
const Config &ConfigGet();

/**
 * How far from the player or the eye town houses, villagers and dungeon monsters keep their full
 * detail: video.detail_distance, or infinity where it is 0. Past it the game's own distances apply.
 */
float ConfigDetailDistance();

/**
 * How far from the eye a town part casts its shadow at full strength: video.shadow_distance, or
 * infinity where it is 0. Past it the game's own distances apply.
 */
float ConfigShadowDistance();

/**
 * Options' Quality row: four presets, Low to Ultra, each setting the anti-aliasing, anisotropic filter, the sun's shadows, ambient
 * occlusion, how many lights, reflections, water and glow together. High is the desktop's defaults. The picture's size (render resolution,
 * supersampling) and the game's own Soft Focus are left as they are.
 */
constexpr int kQualityPresets = 4;

/** Sets what preset 0 (Low) to kQualityPresets - 1 (Ultra) sets; any other number changes nothing. */
void ConfigApplyQualityPreset(Config &config, int preset);

/** The preset whose settings config has, or -1 where one of them has been changed by hand (Custom). */
int ConfigQualityPreset(const Config &config);

/**
 * Parses a JSON text (comments allowed) over the defaults: an object of the sections game, video,
 * audio, input and discord. Unknown keys and bad values are reported on stderr and leave the default in
 * place, as does a text that is not JSON; an empty text is the defaults.
 */
Config ConfigParse(std::string_view text, bool *cloth_switched = nullptr); // cloth_switched: a setting switched once as it's read (Enhanced cloth for a file without video.cloth_enhanced_once, the Y inverts for one without input.camera), to save at once

/**
 * The JSON text ConfigParse reads back as the same settings.
 */
std::string ConfigSerialize(const Config &config);

/**
 * Writes the current settings to <save root>/config.json, creating the save root if need be, and
 * says on stderr where it saved, or that it could not. Returns whether the file was written. The
 * text goes to config.json.tmp first and is renamed over config.json, so a crash leaves the old
 * file or the new one, never a part.
 */
bool ConfigSave();

/**
 * Loads <save root>/config.json and says on stderr where it loaded from. With no file there, keeps
 * the defaults and saves them as a new config.json. Returns whether a file was read.
 */
bool ConfigLoad();

/**
 * Applies a change of settings to the running game; before is what ConfigChange replaced. Each part
 * of the game that holds a setting adds its own and looks only at its own keys.
 */
using ConfigChangeHook = void (*)(const Config &before, const Config &after);

/**
 * Adds a change hook. Adding a hook twice runs it once. Hooks added or removed while a change is
 * being applied take part from the next change.
 */
void ConfigAddChangeHook(ConfigChangeHook hook);

/**
 * Removes a change hook added with ConfigAddChangeHook, under the same rule for a change being
 * applied.
 */
void ConfigRemoveChangeHook(ConfigChangeHook hook);

/**
 * The change hook that brings the window and presentation in line with the new settings.
 */
void ConfigDisplayChanged(const Config &before, const Config &after);

/**
 * What a settings screen calls with the settings it edited. They are taken as config.json would read
 * them back (a bad value is reported and becomes its default), become ConfigGet(), are saved (comments
 * in the file are not kept), and reach the running game through the change hooks, in the order they
 * were added; ConfigAppliesOnRestart names the settings that wait for the next start instead. Settings
 * equal to the current ones change nothing, but are saved if the last save failed. Returns whether the
 * settings are saved. A call from a change hook is refused and returns false. Main thread only, as are
 * the hooks. With Saving::Later they apply but aren't written: the next ConfigChange that saves writes
 * them, which a screen changing settings step by step does once, as it closes. Returns true then.
 */
enum class Saving : std::uint8_t { Now, Later };
bool ConfigChange(const Config &config, Saving saving = Saving::Now);

// A character's settings (save/character_settings.hpp, roadmap/NEW_GAME_SETTINGS.md): while one's are laid over the player's, the keys a
// character keeps (dotted, as config.json nests them: "game.element_quick_select", "packs.qol.party_pool") show the character's values,
// config.json keeps the player's own, and a change a settings screen makes to one of them is the character's, said to the hook.

/** The keys a character keeps of its own. */
void                            ConfigSetCharacterKeys(std::vector<std::string> keys);
const std::vector<std::string> &ConfigCharacterKeys();

/**
 * Lays a character's values over the player's: values is JSON text of an object by key; a character key it doesn't give shows the player's
 * own. Applied through ConfigChange (the change hooks run), saving nothing of the character's.
 */
void ConfigApplyCharacter(std::string_view values);

/** Back to the player's own values for every character key. */
void ConfigClearCharacter();

/** Whether a character's values are laid over the player's. */
bool ConfigCharacterActive();

/**
 * The character keys' values the character keeps, JSON text of an object by key (only those config.json holds): as they stand now, but a
 * held key's (ConfigSetHolds) as the character's own would be.
 */
std::string ConfigCharacterValues();

/** The character keys' values in play now, held ones as held: what the documents and the game read. */
std::string ConfigCharacterValuesInPlay();

/**
 * Settings packs hold (a pack's manifest's "holds", docs/DOCUMENTS.md): while a character's values are laid over the player's, these
 * character keys show the held value, laid over the character's own, never kept as the character's, and a change to one is undone. values
 * is JSON text of an object by key, holders each one's pack's name. Set once, as the packs are read; nothing is held at the title.
 */
void ConfigSetHolds(std::string_view values, std::map<std::string, std::string> holders);

/** The name of the pack holding a character key while a character is in play; empty for one not held, or at the title. */
std::string ConfigHeldBy(std::string_view key);

/** Told after a settings screen changes a character key while a character's values are laid over (not by ConfigApplyCharacter). */
using ConfigCharacterHook = void (*)();
void ConfigSetCharacterHook(ConfigCharacterHook hook);

/** Writes the settings if a change hasn't been written yet. Returns whether they're saved. */
bool ConfigFlush();

/**
 * Whether a change to the setting, by its config.json name ("game.debug_mode"), reaches the running
 * game only at the next start.
 */
bool ConfigAppliesOnRestart(std::string_view key);

} // namespace dc::platform
