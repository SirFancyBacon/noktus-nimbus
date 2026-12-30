#include "options/rows.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <deque>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>

#include "game/crowns.hpp"
#include "input/pack_actions.hpp"
#include "localize/localize.hpp"
#include "options/controller_layout.hpp"
#include "options/menu_option.hpp"
#include "platform/datapacks.hpp"
#include "platform/input.hpp"
#include "platform/pack_settings.hpp"
#include "platform/window.hpp"
#include "render/noktus_host.hpp"

namespace dc::options {

using namespace dc::localize;
using namespace dc::platform;

namespace {

constexpr int kMapOff = 3;

int Two(const Config & /*config*/) {
    return 2;
}

// A game option whose first choice is First.
template <bool ConfigGameOptions::*Field, bool First>
int GetOption(const Config &config) {
    return config.options.*Field == First ? 0 : 1;
}

template <bool ConfigGameOptions::*Field, bool First>
void SetOption(Config &config, int choice) {
    config.options.*Field = choice == 0 ? First : !First;
}

template <bool ConfigGameOptions::*Field, bool First>
constexpr Row GameRow(const char *key, const char *label, const char *names, int game_help) {
    return {.key = key,
            .label = label,
            .game_help = game_help,
            .count = Two,
            .get = GetOption<Field, First>,
            .set = SetOption<Field, First>,
            .names = names};
}

template <auto Field>
int GetOnOff(const Config &config) {
    return config.*Field ? 0 : 1;
}

template <auto Field>
void SetOnOff(Config &config, int choice) {
    config.*Field = choice == 0;
}

template <auto Field>
constexpr Row OnOffRow(const char *key, const char *label, const char *help) {
    return {.key = key,
            .label = label,
            .help = help,
            .count = Two,
            .get = GetOnOff<Field>,
            .set = SetOnOff<Field>,
            .names = "On|Off"};
}

// High Detail Meshes: the pack's models in place of the game's (its plants), On or Off at once. Its pack off in the launcher's Mods page
// (no vegetation.json read), it changes nothing, and says so.
constexpr Row HighDetailMeshesRow() {
    Row row = OnOffRow<&Config::high_detail_meshes>(
        "video.high_detail_meshes", "High Detail Meshes",
        "\"High Detail Meshes\"\nPlants of real leaves\nin place of the PS2's\nflat ones. Needs the\npack on in the\nlauncher's Mods page.");
    row.unavailable = [] { return !game::crowns::HasRules(); };
    row.unavailable_text = "Pack Off";
    return row;
}

template <auto Field>
constexpr Row NamedRow(const char *key, const char *label, const char *help, const char *names) {
    return {.key = key,
            .label = label,
            .help = help,
            .count = Two,
            .get = [](const Config &config) { return config.*Field ? 1 : 0; },
            .set = [](Config &config, int choice) { config.*Field = choice == 1; },
            .names = names};
}

constexpr Row SettingRow(const char *key, const char *label, const char *help, int (*count)(const Config &),
                         int (*get)(const Config &), void (*set)(Config &, int), std::string (*text)(const Config &),
                         const char *names = nullptr, void (*restore)(Config &, const Config &) = nullptr) {
    return {.key = key,
            .label = label,
            .help = help,
            .count = count,
            .get = get,
            .set = set,
            .text = text,
            .names = names,
            .restore = restore};
}

constexpr Row ActionRow(const char *key, const char *label, const char *help, void (*activate)()) {
    return {.key = key, .label = label, .help = help, .activate = activate};
}

std::string ChoiceName(const char *names, int choice) {
    std::string_view rest = names;
    for (int i = 0; i < choice; ++i) {
        rest = rest.substr(rest.find('|') + 1);
    }
    return std::string(rest.substr(0, rest.find('|')));
}

int Nearest(std::span<const double> choices, double value) {
    int best = 0;
    for (int i = 1; i < std::ssize(choices); ++i) {
        if (std::abs(choices[i] - value) < std::abs(choices[best] - value)) {
            best = i;
        }
    }
    return best;
}

std::string Hundredths(float value) {
    return value > 10.0f ? std::format("{:.2g}", value) : std::format("{:.2f}", value);
}

constexpr OptionResolution kWindowSizes[] = {
    {1024, 768 },
    {1280, 720 },
    {1280, 960 },
    {1366, 768 },
    {1440, 1080},
    {1600, 900 },
    {1920, 1080},
    {2560, 1440},
    {3840, 2160},
};

std::vector<OptionResolution> g_sizes;

// SDL asks the system for a display's modes at every call, which on X11 held the game's thread up about 60 ms: each time Options opened, and at each
// display setting changed in it. So they're kept, and only asked for again after a display or the window's monitor changes.
std::optional<std::vector<DisplayModeSize>> g_display_modes;

void ForgetDisplayModes(const SDL_Event &event) {
    if ((event.type >= SDL_EVENT_DISPLAY_FIRST && event.type <= SDL_EVENT_DISPLAY_LAST) || event.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED) {
        g_display_modes.reset();
    }
}

const std::vector<DisplayModeSize> &DisplayModes() {
    if (!g_display_modes) {
        g_display_modes = WindowDisplayModes();
    }
    return *g_display_modes;
}

bool Desktop(const Config &config) {
    return config.window_width == 0 && config.window_height == 0;
}

int MapCount(const Config & /*config*/) {
    return 4;
}

int MapChoice(const Config &config) {
    return config.options.map == 0 ? kMapOff : config.options.map - 1;
}

void SetMap(Config &config, int choice) {
    config.options.map = choice == kMapOff ? 0 : choice + 1;
}

int Fullscreen(const Config &config) {
    return config.fullscreen || Desktop(config) ? 1 : 0;
}

// In fullscreen the window is the screen's own size: the row shows it, and Render Resolution sets the size the world is drawn at.
bool ScreenSized(const Config &config) {
    return Fullscreen(config) == 1;
}

int ResolutionCount(const Config &config) {
    return ScreenSized(config) ? 1 : static_cast<int>(std::ssize(g_sizes));
}

int ResolutionChoice(const Config &config) {
    if (ScreenSized(config)) {
        return 0;
    }
    double area = static_cast<double>(config.window_width) * config.window_height;
    int    best = 0;
    for (int i = 0; i < std::ssize(g_sizes); ++i) {
        const OptionResolution &size = g_sizes[i];
        if (size.width == config.window_width && size.height == config.window_height) {
            return i;
        }
        double here = static_cast<double>(size.width) * size.height;
        double there = static_cast<double>(g_sizes[best].width) * g_sizes[best].height;
        if (std::abs(here - area) < std::abs(there - area)) {
            best = i;
        }
    }
    return best;
}

void SetResolution(Config &config, int choice) {
    if (ScreenSized(config)) {
        return;
    }
    config.window_width = g_sizes[choice].width;
    config.window_height = g_sizes[choice].height;
}

std::string ResolutionText(const Config &config) {
    int width = 0;
    int height = 0;
    if (ScreenSized(config) && WindowDisplaySize(width, height, false)) {
        return std::format("{} x {}", width, height);
    }
    return Desktop(config) ? "Desktop" : std::format("{} x {}", config.window_width, config.window_height);
}

// A window left from Desktop takes the largest size that fits beside the desktop's panels.
void SetFullscreen(Config &config, int choice) {
    config.fullscreen = choice == 1;
    if (choice == 1 || !Desktop(config)) {
        return;
    }
    int              width = 0;
    int              height = 0;
    bool             known = WindowDisplaySize(width, height, true);
    OptionResolution window = known ? kWindowSizes[0] : OptionResolution{1280, 960};
    for (const OptionResolution &size : kWindowSizes) {
        if (known && size.width <= width && size.height <= height &&
            size.width * size.height > window.width * window.height) {
            window = size;
        }
    }
    config.window_width = window.width;
    config.window_height = window.height;
}

void RestoreFullscreen(Config &config, const Config &defaults) {
    config.fullscreen = defaults.fullscreen;
}

constexpr ConfigPresentMode kPresentModes[] = {ConfigPresentMode::Fifo, ConfigPresentMode::Mailbox,
                                               ConfigPresentMode::Immediate};

int PresentModeCount(const Config & /*config*/) {
    return static_cast<int>(std::size(kPresentModes));
}

int PresentModeChoice(const Config &config) {
    return static_cast<int>(std::ranges::find(kPresentModes, config.present_mode) - std::begin(kPresentModes));
}

void SetPresentMode(Config &config, int choice) {
    config.present_mode = kPresentModes[choice];
}

constexpr ConfigFpsDetail kFpsDetails[] = {ConfigFpsDetail::Fps, ConfigFpsDetail::Ticks, ConfigFpsDetail::All};

int FpsDetailCount(const Config & /*config*/) {
    return static_cast<int>(std::size(kFpsDetails));
}

int FpsDetailChoice(const Config &config) {
    return static_cast<int>(std::ranges::find(kFpsDetails, config.fps_detail) - std::begin(kFpsDetails));
}

void SetFpsDetail(Config &config, int choice) {
    config.fps_detail = kFpsDetails[choice];
}

constexpr double kMaxFps[] = {0, 30, 60, 75, 90, 120, 144, 165, 240};

int MaxFpsCount(const Config & /*config*/) {
    return static_cast<int>(std::size(kMaxFps));
}

int MaxFpsChoice(const Config &config) {
    return Nearest(kMaxFps, config.max_fps);
}

void SetMaxFps(Config &config, int choice) {
    config.max_fps = kMaxFps[choice];
}

std::string MaxFpsText(const Config &config) {
    if (config.max_fps > 0.0) {
        return std::format("{}", config.max_fps);
    }
    // With V-Sync on, each frame waits for the display, so no limit of the game's is the display's refresh rate.
    return config.present_mode == ConfigPresentMode::Fifo ? "Refresh Rate" : "Unlimited";
}

constexpr int kAnisotropy[] = {0, 2, 4, 8, 16};

int AnisotropyCount(const Config & /*config*/) {
    return static_cast<int>(std::size(kAnisotropy));
}

int AnisotropyChoice(const Config &config) {
    return std::max(0, static_cast<int>(std::ranges::find(kAnisotropy, config.anisotropy) - std::begin(kAnisotropy)));
}

void SetAnisotropy(Config &config, int choice) {
    config.anisotropy = kAnisotropy[choice];
}

constexpr ConfigAntiAliasing kAntiAliasing[] = {ConfigAntiAliasing::Off, ConfigAntiAliasing::Smaa, ConfigAntiAliasing::Taa, ConfigAntiAliasing::Fsr};

// FSR, last, only where the GPU runs it.
int AntiAliasingCount(const Config & /*config*/) {
    return static_cast<int>(std::size(kAntiAliasing)) - (render::NoktusFsrAvailable() ? 0 : 1);
}

// A setting the row doesn't offer is drawn as what it's drawn as: FSR where the GPU can't as TAA, anything else as off.
int AntiAliasingChoice(const Config &config) {
    const ConfigAntiAliasing drawn = config.anti_aliasing == ConfigAntiAliasing::Fsr && !render::NoktusFsrAvailable() ? ConfigAntiAliasing::Taa : config.anti_aliasing;
    const auto found = std::ranges::find(kAntiAliasing, drawn);
    return found == std::end(kAntiAliasing) ? 0 : static_cast<int>(found - std::begin(kAntiAliasing));
}

void SetAntiAliasing(Config &config, int choice) {
    config.anti_aliasing = kAntiAliasing[choice];
}

constexpr int kSupersampling[] = {1, 2, 4};

// As far as the GPU's memory has room for at the window's size, with the anti-aliasing chosen: past that, more samples run it out.
int SupersamplingCount(const Config &config) {
    const render::NoktusAntiAliasing anti_aliasing = config.anti_aliasing == ConfigAntiAliasing::Fsr    ? render::NoktusAntiAliasing::Fsr
                                                     : config.anti_aliasing == ConfigAntiAliasing::Taa  ? render::NoktusAntiAliasing::Taa
                                                     : config.anti_aliasing == ConfigAntiAliasing::Smaa ? render::NoktusAntiAliasing::Smaa
                                                                                                        : render::NoktusAntiAliasing::Off;
    const int most = render::NoktusMostSupersampling(anti_aliasing);
    return static_cast<int>(std::ranges::find(kSupersampling, most) - std::begin(kSupersampling)) + 1;
}

// A setting past what's offered is drawn as the most offered, which is what the picture is drawn at.
int SupersamplingChoice(const Config &config) {
    const auto found = std::ranges::find(kSupersampling, config.supersampling);
    const int  choice = found == std::end(kSupersampling) ? 0 : static_cast<int>(found - std::begin(kSupersampling));
    return std::min(choice, SupersamplingCount(config) - 1);
}

void SetSupersampling(Config &config, int choice) {
    config.supersampling = kSupersampling[choice];
}

int HdrChoice(const Config &config) {
    return static_cast<int>(config.hdr);
}

void SetHdr(Config &config, int choice) {
    config.hdr = static_cast<ConfigHdr>(choice);
}

constexpr double kPaperWhite[] = {0, 80, 100, 120, 150, 200, 250, 300, 400, 500};
constexpr double kPeak[] = {0, 400, 600, 800, 1000, 1500, 2000, 4000};

std::string NitsText(int nits) {
    return nits > 0 ? std::format("{} nits", nits) : "Auto";
}

int PaperWhiteCount(const Config & /*config*/) {
    return static_cast<int>(std::size(kPaperWhite));
}

int PaperWhiteChoice(const Config &config) {
    return Nearest(kPaperWhite, config.hdr_paper_white);
}

void SetPaperWhite(Config &config, int choice) {
    config.hdr_paper_white = static_cast<int>(kPaperWhite[choice]);
}

std::string PaperWhiteText(const Config &config) {
    return NitsText(config.hdr_paper_white);
}

int PeakCount(const Config & /*config*/) {
    return static_cast<int>(std::size(kPeak));
}

int PeakChoice(const Config &config) {
    return Nearest(kPeak, config.hdr_peak);
}

void SetPeak(Config &config, int choice) {
    config.hdr_peak = static_cast<int>(kPeak[choice]);
}

std::string PeakText(const Config &config) {
    return NitsText(config.hdr_peak);
}

int Aspect(const Config &config) {
    return config.aspect == ConfigAspect::FourThree ? 1 : 0;
}

void SetAspect(Config &config, int choice) {
    config.aspect = choice == 1 ? ConfigAspect::FourThree : ConfigAspect::Auto;
}

// 50% to 200% in tenths.
int UiScaleCount(const Config & /*config*/) {
    return 16;
}

// The steps for the window's height in pixels, which ListResolutions keeps: a share of it, or a named height (720p, 1080p...), kept as that height.
std::vector<OptionRenderStep> g_render_steps = OptionRenderSteps(0);
int                           g_render_window_height = 0;

int WindowPixelHeight() {
    int width = 0;
    int height = 0;
    return WindowHandle() != nullptr && SDL_GetWindowSizeInPixels(WindowHandle(), &width, &height) ? height : 0;
}

// The share it draws at: a named height's by the window's, never past the whole.
float RenderShare(const Config &config) {
    if (config.render_height > 0 && g_render_window_height > 0) {
        return std::min(1.0f, static_cast<float>(config.render_height) / static_cast<float>(g_render_window_height));
    }
    return config.render_scale;
}

int RenderScaleCount(const Config & /*config*/) { return static_cast<int>(std::ssize(g_render_steps)); }

int RenderScaleChoice(const Config &config) {
    const float share = RenderShare(config);
    int         best = 0;
    for (int i = 0; i < std::ssize(g_render_steps); ++i) {
        const OptionRenderStep &step = g_render_steps[i];
        if (config.render_height > 0 && step.height == config.render_height) {
            return i;
        }
        if (std::abs(step.scale - share) < std::abs(g_render_steps[best].scale - share)) {
            best = i;
        }
    }
    return best;
}

void SetRenderScale(Config &config, int choice) {
    const OptionRenderStep &step = g_render_steps[choice];
    config.render_scale = std::round(step.scale * 1000.0f) / 1000.0f;
    config.render_height = step.height;
}

// "1080p (45%)" for a named height, "70% (1680p)" for a share; the size it gives when the window's height is known.
std::string RenderScaleText(const Config &config) {
    const float share = RenderShare(config);
    const int   percent = static_cast<int>(std::lround(share * 100.0f));
    if (config.render_height > 0) {
        const int height = g_render_window_height > 0 ? std::min(config.render_height, g_render_window_height) : config.render_height;
        return g_render_window_height > 0 ? std::format("{}p ({}%)", height, percent) : std::format("{}p", height);
    }
    return g_render_window_height > 0 ? std::format("{}% ({}p)", percent, static_cast<int>(std::lround(share * static_cast<float>(g_render_window_height))))
                                      : std::format("{}%", percent);
}

int UiScaleChoice(const Config &config) {
    return std::clamp(static_cast<int>(std::lround(config.ui_scale * 10.0f)) - 5, 0, 15);
}

void SetUiScale(Config &config, int choice) {
    config.ui_scale = (choice + 5) / 10.0f;
}

std::string UiScaleText(const Config &config) {
    return std::format("{:.0f}%", config.ui_scale * 100.0f);
}

// 0% to 100% in fives.
int VolumeCount(const Config & /*config*/) {
    return 21;
}

int VolumeChoice(const Config &config) {
    return static_cast<int>(std::lround(config.master_volume * 20.0f));
}

void SetVolume(Config &config, int choice) {
    config.master_volume = choice / 20.0f;
}

std::string VolumeText(const Config &config) {
    return std::format("{:.0f}%", config.master_volume * 100.0f);
}

// Hundredths up to 0.99, then tenths up to 10.
int MouseSensitivityCount(const Config & /*config*/) {
    return 190;
}

int MouseSensitivityChoice(const Config &config) {
    float value = std::clamp(config.mouse_sensitivity, 0.01f, 10.0f);
    if (value < 0.995f) {
        return std::clamp(static_cast<int>(std::lround(value * 100.0f)) - 1, 0, 98);
    }
    return std::clamp(99 + static_cast<int>(std::lround((value - 1.0f) * 10.0f)), 99, 189);
}

void SetMouseSensitivity(Config &config, int choice) {
    config.mouse_sensitivity = choice < 99 ? (choice + 1) / 100.0f : 1.0f + (choice - 99) / 10.0f;
}

std::string MouseSensitivityText(const Config &config) {
    return Hundredths(config.mouse_sensitivity);
}

void RestoreMouseSensitivity(Config &config, const Config &defaults) {
    config.mouse_sensitivity = defaults.mouse_sensitivity;
}

constexpr float       kCameraReturnRates[] = {0.0f, 0.05f, 0.2f, 0.5f, 1.0f};
constexpr const char *kCameraReturnNames[] = {"Off", "Very Slow", "Slow", "Moderate", "Retail"};

int CameraReturnChoice(const Config &config) {
    for (int choice = 0; choice < 5; ++choice) {
        if (config.mouse_camera_return == kCameraReturnRates[choice]) {
            return choice;
        }
    }
    return 5;
}

int CameraReturnCount(const Config &config) {
    return CameraReturnChoice(config) == 5 ? 6 : 5;
}

void SetCameraReturn(Config &config, int choice) {
    if (choice >= 0 && choice < 5) {
        config.mouse_camera_return = kCameraReturnRates[choice];
    }
}

std::string CameraReturnText(const Config &config) {
    int choice = CameraReturnChoice(config);
    return choice < 5 ? kCameraReturnNames[choice] : std::format("{:.4g}%", config.mouse_camera_return * 100.0f);
}

void RestoreCameraReturn(Config &config, const Config &defaults) {
    config.mouse_camera_return = defaults.mouse_camera_return;
}

constexpr const char *kZoomResetBindings[] = {"Mouse3", "Mouse4", "Mouse5", "Home", ""};
constexpr const char *kZoomResetNames[] = {"Middle Mouse", "Mouse4", "Mouse5", "Home", "Disabled"};

const std::vector<std::string> &ZoomResetBindings(const Config &config) {
    static const std::vector<std::string> defaults = {"Mouse3"};
    auto                                  binding = std::ranges::find(config.key_bindings, std::string{"zoom_reset"}, &ConfigKeyBinding::action);
    return binding == config.key_bindings.end() ? defaults : binding->keys;
}

int ZoomResetChoice(const Config &config) {
    const auto &keys = ZoomResetBindings(config);
    if (keys.empty()) {
        return 4;
    }
    for (int choice = 0; choice < 4; ++choice) {
        if (keys.size() == 1 && keys.front() == kZoomResetBindings[choice]) {
            return choice;
        }
    }
    return 5; // The file's custom binding remains a selectable choice until explicitly changed.
}

int ZoomResetCount(const Config &config) {
    return ZoomResetChoice(config) == 5 ? 6 : 5;
}

void SetZoomReset(Config &config, int choice) {
    if (choice < 0 || choice >= 5) {
        return;
    }
    auto                     binding = std::ranges::find(config.key_bindings, std::string{"zoom_reset"}, &ConfigKeyBinding::action);
    std::vector<std::string> keys;
    if (choice < 4) {
        keys.emplace_back(kZoomResetBindings[choice]);
    }
    if (binding == config.key_bindings.end()) {
        config.key_bindings.push_back({.action = "zoom_reset", .keys = std::move(keys)});
    } else {
        binding->keys = std::move(keys);
    }
}

std::string ZoomResetText(const Config &config) {
    int choice = ZoomResetChoice(config);
    if (choice < 5) {
        return kZoomResetNames[choice];
    }
    std::string text;
    for (const auto &key : ZoomResetBindings(config)) {
        if (!text.empty()) {
            text += ", ";
        }
        text += key;
    }
    return text;
}

void RestoreZoomReset(Config &config, const Config &defaults) {
    auto binding = std::ranges::find(config.key_bindings, std::string{"zoom_reset"}, &ConfigKeyBinding::action);
    if (binding != config.key_bindings.end()) {
        config.key_bindings.erase(binding);
    }
    auto default_binding = std::ranges::find(defaults.key_bindings, std::string{"zoom_reset"}, &ConfigKeyBinding::action);
    if (default_binding != defaults.key_bindings.end()) {
        config.key_bindings.push_back(*default_binding);
    }
}

// 0.50 to 2.50 in twentieths.
int StickSensitivityCount(const Config & /*config*/) {
    return 41;
}

int StickSensitivityChoice(const Config &config) {
    return static_cast<int>(std::lround((std::clamp(config.stick_sensitivity, 0.5f, 2.5f) - 0.5f) * 20.0f));
}

void SetStickSensitivity(Config &config, int choice) {
    config.stick_sensitivity = 0.5f + choice / 20.0f;
}

std::string StickSensitivityText(const Config &config) {
    return Hundredths(config.stick_sensitivity);
}

void RestoreStickSensitivity(Config &config, const Config &defaults) {
    config.stick_sensitivity = defaults.stick_sensitivity;
}

// The Modern camera's speeds, 1 to 10.
int CameraSpeedCount(const Config & /*config*/) {
    return 10;
}

int CameraSpeedXChoice(const Config &config) {
    return std::clamp(config.camera_speed_x, 1, 10) - 1;
}

void SetCameraSpeedX(Config &config, int choice) {
    config.camera_speed_x = choice + 1;
}

std::string CameraSpeedXText(const Config &config) {
    return std::to_string(std::clamp(config.camera_speed_x, 1, 10));
}

void RestoreCameraSpeedX(Config &config, const Config &defaults) {
    config.camera_speed_x = defaults.camera_speed_x;
}

int CameraSpeedYChoice(const Config &config) {
    return std::clamp(config.camera_speed_y, 1, 10) - 1;
}

void SetCameraSpeedY(Config &config, int choice) {
    config.camera_speed_y = choice + 1;
}

std::string CameraSpeedYText(const Config &config) {
    return std::to_string(std::clamp(config.camera_speed_y, 1, 10));
}

void RestoreCameraSpeedY(Config &config, const Config &defaults) {
    config.camera_speed_y = defaults.camera_speed_y;
}

// 0% to 40% of the stick's travel, by 1%.
int DeadZoneSizeCount(const Config & /*config*/) {
    return 41;
}

int DeadZoneSizeChoice(const Config &config) {
    return static_cast<int>(std::lround(std::clamp(config.dead_zone_size, 0.0f, 0.4f) * 100.0f));
}

void SetDeadZoneSize(Config &config, int choice) {
    config.dead_zone_size = static_cast<float>(choice) / 100.0f;
}

std::string DeadZoneSizeText(const Config &config) {
    return std::format("{}%", DeadZoneSizeChoice(config));
}

void RestoreDeadZoneSize(Config &config, const Config &defaults) {
    config.dead_zone_size = defaults.dead_zone_size;
}

int GyroCount(const Config & /*config*/) {
    return 4;
}

int GyroChoice(const Config &config) {
    return static_cast<int>(config.gyro);
}

void SetGyro(Config &config, int choice) {
    config.gyro = static_cast<ConfigGyro>(choice);
}

int GlyphDeviceCount(const Config & /*config*/) {
    return 10;
}

int GlyphDeviceChoice(const Config &config) {
    return static_cast<int>(config.glyph_device);
}

void SetGlyphDevice(Config &config, int choice) {
    config.glyph_device = static_cast<ConfigGlyphDevice>(choice);
}

// 0.10 to 2.00 in twentieths.
int GyroSensitivityCount(const Config & /*config*/) {
    return 39;
}

int GyroSensitivityChoice(const Config &config) {
    return static_cast<int>(std::lround((std::clamp(config.gyro_sensitivity, 0.1f, 2.0f) - 0.1f) * 20.0f));
}

void SetGyroSensitivity(Config &config, int choice) {
    config.gyro_sensitivity = 0.1f + choice / 20.0f;
}

std::string GyroSensitivityText(const Config &config) {
    return Hundredths(config.gyro_sensitivity);
}

void RestoreGyroSensitivity(Config &config, const Config &defaults) {
    config.gyro_sensitivity = defaults.gyro_sensitivity;
}

// Ask, then the five languages of the language screen (LanguageCode 2 to 6).
int LanguageChoice(const Config &config) {
    return config.language >= 2 && config.language <= 6 ? config.language - 1 : 0;
}

void SetLanguage(Config &config, int choice) {
    config.language = choice == 0 ? 0 : choice + 1;
}

int LanguageCount(const Config & /*config*/) {
    return 6;
}

int ShadowCount(const Config & /*config*/) {
    return 21;
}

int TextShadowChoice(const Config &config) {
    return std::clamp(config.text_shadow / 5, 0, 20);
}

void SetTextShadow(Config &config, int choice) {
    config.text_shadow = choice * 5;
}

std::string TextShadowText(const Config &config) {
    return std::format("{}%", config.text_shadow);
}

int GlyphShadowChoice(const Config &config) {
    return std::clamp(config.glyph_shadow / 5, 0, 20);
}

void SetGlyphShadow(Config &config, int choice) {
    config.glyph_shadow = choice * 5;
}

std::string GlyphShadowText(const Config &config) {
    return std::format("{}%", config.glyph_shadow);
}

int Three(const Config & /*config*/) {
    return 3;
}

int Four(const Config & /*config*/) {
    return 4;
}

int SoundChoice(const Config &config) {
    if (config.surround) {
        return config.seven_one ? 3 : 2;
    }
    return config.options.stereo ? 1 : 0;
}

void SetSound(Config &config, int choice) {
    config.options.stereo = choice != 0;
    config.surround = choice >= 2;
    config.seven_one = choice == 3;
}

template <int Config::*Member>
int PictureShadowChoice(const Config &config) {
    return std::clamp(config.*Member / 5, 0, 20);
}

template <int Config::*Member>
void SetPictureShadow(Config &config, int choice) {
    config.*Member = choice * 5;
}

template <int Config::*Member>
std::string PictureShadowText(const Config &config) {
    return std::format("{}%", config.*Member);
}

constexpr Row kGameRows[] = {
    GameRow<&ConfigGameOptions::save_cursor_position, true>("game.save_cursor_position", "Save Cursor Position",
                                                            "On|Off", 0x15E),
    GameRow<&ConfigGameOptions::clock, true>("game.clock", "Clock", "On|Off", 0x162),
    GameRow<&ConfigGameOptions::fast_time, false>("game.time_speed", "Time Speed", "Normal|Fast", 0x163),
    Row{.key = "game.map",
        .label = "Dungeon Map",
        .game_help = 0x164,
        .count = MapCount,
        .get = MapChoice,
        .set = SetMap,
        .names = "1|2|3|Off"},
    GameRow<&ConfigGameOptions::enemy_damage, true>("game.enemy_damage", "Enemy Damage", "On|Off", 0x165),
    GameRow<&ConfigGameOptions::player_damage, true>("game.player_damage", "Party Damage", "On|Off", 0x166),
    GameRow<&ConfigGameOptions::enemy_hp, true>("game.enemy_hp", "Enemy HP", "On|Off", 0x167),
    GameRow<&ConfigGameOptions::names, true>("game.names", "Names", "On|Off", 0x168),
    OnOffRow<&Config::discord_rich_presence>("discord.rich_presence", "Enable Discord",
                                             "\"Discord Rich Presence\"\nShows what you are\nplaying on Discord."),
    OnOffRow<&Config::element_quick_select>("game.element_quick_select", "Element Quick Select",
                                            "\"Element Quick Select\"\nD-pad Up in a dungeon\npicks the element."),
    OnOffRow<&Config::swap_keeps_lock_on>("game.swap_keeps_lock_on", "Swap Keeps Lock-On",
                                          "\"Swap Keeps Lock-On\"\nSwitching characters\nkeeps the enemy\nlocked on."),
    OnOffRow<&Config::autosave>("game.autosave", "Autosave", "\"Autosave\"\nSaves on arriving in a\ntown or dungeon floor.")
};

constexpr Row kRenderScaleRow =
    SettingRow("video.render_scale", "Render Resolution",
               "\"Render Resolution\"\nThe game's internal image\nsize. Lower values improve\nspeed and battery life.",
               RenderScaleCount, RenderScaleChoice, SetRenderScale, RenderScaleText);

// The Quality page's own rows (Noktus's step 12): what the picture costs, Low to Ultra.
int VegetationDistanceChoice(const Config &config) {
    return std::clamp(config.vegetation_distance, 0, 2);
}

void SetVegetationDistance(Config &config, int choice) {
    config.vegetation_distance = choice;
}

int ShadowQualityChoice(const Config &config) {
    return std::clamp(config.shadow_quality, 0, 3);
}

void SetShadowQuality(Config &config, int choice) {
    config.shadow_quality = choice;
}

// The preset, or Custom (a fifth choice only while none matches, so stepping through the presets passes it by).
int QualityCount(const Config &config) {
    return ConfigQualityPreset(config) >= 0 ? kQualityPresets : kQualityPresets + 1;
}

int QualityChoice(const Config &config) {
    const int preset = ConfigQualityPreset(config);
    return preset >= 0 ? preset : kQualityPresets;
}

void SetQuality(Config &config, int choice) {
    ConfigApplyQualityPreset(config, choice);
}

constexpr int kPointLights[] = {32, 64, 128, 256};

// A number of lights the row doesn't offer is drawn as the most, which is what's lit.
int PointLightsChoice(const Config &config) {
    const auto found = std::ranges::find(kPointLights, config.point_lights);
    return found == std::end(kPointLights) ? static_cast<int>(std::size(kPointLights)) - 1 : static_cast<int>(found - std::begin(kPointLights));
}

void SetPointLights(Config &config, int choice) {
    config.point_lights = kPointLights[choice];
}

constexpr Row kDisplayRows[] = {
    SettingRow("video.fullscreen", "Window Mode", "\"Window Mode\"\nPlay in a window or\non the whole screen.", Two,
               Fullscreen, SetFullscreen, nullptr, "Windowed|Fullscreen", RestoreFullscreen),
    SettingRow("video.width", "Resolution",
               "\"Resolution\"\nThe window's size.\nFullscreen and Desktop\nuse the whole monitor.", ResolutionCount,
               ResolutionChoice, SetResolution, ResolutionText),
    kRenderScaleRow,
    SettingRow("video.present_mode", "V-Sync", "\"V-Sync\"\nOn: no tearing.\nFast: no tearing, less\ndelay. Off: may tear.",
               PresentModeCount, PresentModeChoice, SetPresentMode, nullptr, "On|Fast|Off"),
    SettingRow("video.max_fps", "Frame Limit", "\"Frame Limit\"\nThe most frames drawn\nin a second.", MaxFpsCount,
               MaxFpsChoice, SetMaxFps, MaxFpsText),
    SettingRow("video.aspect", "Aspect Ratio",
               "\"Aspect Ratio\"\nWide: the world fills\nthe window. 4:3: the\nPS2's picture.", Two, Aspect, SetAspect,
               nullptr, "Wide|4:3"),
    SettingRow("video.ui_scale", "Interface Size",
               "\"Interface Size\"\nThe size of the HUD\nand menus, from when\nOptions closes.", UiScaleCount,
               UiScaleChoice, SetUiScale, UiScaleText),
    OnOffRow<&Config::interpolation>("video.interpolation", "Smooth Motion",
                                     "\"Smooth Motion\"\nDraws frames between\nthe game's steps."),
    OnOffRow<&Config::show_fps>("video.show_fps", "FPS Counter", "\"FPS Counter\"\nShows the frame rate\nin the corner."),
    SettingRow("video.fps_detail", "FPS Info", "\"FPS Info\"\nWhat the counter shows:\nthe frame rate alone,\nwith ticks, or all.",
               FpsDetailCount, FpsDetailChoice, SetFpsDetail, nullptr, "FPS|FPS+Ticks|All"),
    SettingRow("video.anisotropy", "Anisotropic Filter",
               "\"Anisotropic Filter\"\nSharper textures on\nsurfaces seen at a\nslant.", AnisotropyCount,
               AnisotropyChoice, SetAnisotropy, nullptr, "Off|2x|4x|8x|16x"),
    SettingRow("video.anti_aliasing", "Anti-Aliasing",
               "\"Anti-Aliasing\"\nSmooths jagged edges.\nSMAA: each frame alone.\nTAA: many frames.\nFSR: AMD's, sharper.",
               AntiAliasingCount, AntiAliasingChoice, SetAntiAliasing, nullptr, "Off|SMAA|TAA|FSR"),
    SettingRow("video.supersampling", "Supersampling",
               "\"Supersampling\"\nDraws the picture larger\nand shrinks it to fit.\nSmoothest, but costly.\nAs far as GPU memory allows.",
               SupersamplingCount, SupersamplingChoice, SetSupersampling, nullptr, "Off|2x|4x"),
    GameRow<&ConfigGameOptions::soft_focus, true>("video.soft_focus", "Soft Focus", "On|Off", 0x169),
    NamedRow<&Config::planar_reflections>("video.reflections", "Reflections",
                                          "\"Reflections\"\nOn water. Planar: the\nscene seen in it, at a\ncost. Screen: what's on\nthe screen, cheaper.",
                                          "Screen|Planar"),
    NamedRow<&Config::enhanced_cloth>("video.cloth", "Physics",
                                      "\"Physics\"\nOriginal: the PS2's.\nEnhanced: cloth sways\nin the wind, clear of\nthe body, and feet\nstand on slopes.",
                                      "Original|Enhanced"),
    NamedRow<&Config::pack_textures_game_size>("video.pack_textures", "Pack Textures",
                                               "\"Pack Textures\"\nFull: a mod's textures\nin all their detail.\nGame Size: the PS2's,\nfor less GPU memory.\nFrom the next area.",
                                               "Full|Game Size"),
    SettingRow("video.hdr", "HDR", "\"HDR\"\nNeeds HDR on in your\nsystem's display\nsettings.", Three, HdrChoice, SetHdr,
               nullptr, "Off|HDR10|scRGB"),
    ActionRow("video.hdr_calibrate", "Calibrate HDR",
              "\"Calibrate HDR\"\nSets Peak Brightness\nand Paper White by\neye, with HDR on.", BeginHdrCalibration),
    SettingRow("video.hdr_paper_white", "Paper White",
               "\"Paper White\"\nHow bright the game's\nwhite is. Auto uses\nyour system's setting.", PaperWhiteCount,
               PaperWhiteChoice, SetPaperWhite, PaperWhiteText),
    SettingRow("video.hdr_peak", "Peak Brightness",
               "\"Peak Brightness\"\nThe brightest your\ndisplay can show.\nAuto asks the system.", PeakCount, PeakChoice,
               SetPeak, PeakText),
};

// The last rows of kDisplayRows. Windows is the only place HDR has been tried.
constexpr std::size_t kHdrRows = 4;

// The desktop's Display keeps the window and what it's sent; what the picture costs is on Quality. Both are picked from kDisplayRows, HDR's rows last.
constexpr Row kDesktopDisplayRows[] = {
    kDisplayRows[0],  // Window Mode
    kDisplayRows[1],  // Resolution
    kDisplayRows[3],  // V-Sync
    kDisplayRows[4],  // Frame Limit
    kDisplayRows[5],  // Aspect Ratio
    kDisplayRows[6],  // Interface Size
    kDisplayRows[7],  // Smooth Motion
    kDisplayRows[8],  // FPS Counter
    kDisplayRows[9],  // FPS Info
    kDisplayRows[15], // Cloth
    HighDetailMeshesRow(),
    kDisplayRows[16], // Pack Textures
    kDisplayRows[17], // HDR
    kDisplayRows[18], // Calibrate HDR
    kDisplayRows[19], // Paper White
    kDisplayRows[20], // Peak Brightness
};
static_assert(std::size(kDisplayRows) == 21, "kDesktopDisplayRows and kQualityRows pick from kDisplayRows by place");

constexpr Row kQualityRows[] = {
    SettingRow("video.quality", "Quality", "\"Quality\"\nSets the rows below,\nbut not the picture's\nsize or Soft Focus.\nCustom: one changed.",
               QualityCount, QualityChoice, SetQuality, nullptr, "Low|Medium|High|Ultra|Custom"),
    kDisplayRows[2],  // Render Resolution
    kDisplayRows[11], // Anti-Aliasing
    kDisplayRows[12], // Supersampling
    kDisplayRows[10], // Anisotropic Filter
    SettingRow("video.shadow_quality", "Shadows", "\"Shadows\"\nThe sun's shadows: how\nsharp, and how far\nthey reach.", Four,
               ShadowQualityChoice, SetShadowQuality, nullptr, "Low|Medium|High|Ultra"),
    OnOffRow<&Config::ambient_occlusion>("video.ambient_occlusion", "Ambient Occlusion",
                                         "\"Ambient Occlusion\"\nDarkens corners and\nwhere things meet."),
    OnOffRow<&Config::surface_detail>("video.surface_detail", "Surface Detail",
                                      "\"Surface Detail\"\nBumps and creases from\nthe game's own art, in\ntowns and dungeons.\nOff: as the PS2 drew."),
    OnOffRow<&Config::grass>("video.grass", "Grass", "\"Grass\"\nReal grass on the\ntowns' fields, swaying\nin the wind and parting\nwhere you walk."),
    SettingRow("video.vegetation_distance", "Grass Distance",
               "\"Grass Distance\"\nHow far round you the\ngrass is full, and how\nfar off it reaches.", Three, VegetationDistanceChoice,
               SetVegetationDistance, nullptr, "Near|Medium|Far"),
    SettingRow("video.lights", "Lights", "\"Lights\"\nHow many lamps and\nfires light the scene,\nthe nearest first.", Four,
               PointLightsChoice, SetPointLights, nullptr, "32|64|128|256"),
    kDisplayRows[14], // Reflections
    NamedRow<&Config::real_water>("video.water", "Water",
                                  "\"Water\"\nOriginal: the PS2's.\nReal: clearer by depth,\nwith small waves.", "Original|Real"),
    OnOffRow<&Config::glow>("video.glow", "Glow", "\"Glow\"\nBright light spreads,\nand flames and lamps\nglow."),
    kDisplayRows[13], // Soft Focus
};

std::span<const Row> DisplayRows() {
#ifdef _WIN32
    return kDesktopDisplayRows;
#else
    return std::span(kDesktopDisplayRows).first(std::size(kDesktopDisplayRows) - kHdrRows);
#endif
}

constexpr Row kAudioRows[] = {
    SettingRow("audio.master_volume", "Volume", "\"Volume\"\nHow loud the game is.", VolumeCount, VolumeChoice,
               SetVolume, VolumeText),
    SettingRow("audio.sound", "Sound", "\"Sound\"\nMono, stereo, or\nsurround for 5.1 or\n7.1 speakers.", Four, SoundChoice,
               SetSound, nullptr, "Mono|Stereo|5.1|7.1"),
    NamedRow<&Config::soundtrack>("audio.soundtrack", "Soundtrack",
                                  "\"Soundtrack\"\nPS2: the game's music.\nCustom: your own\nrecordings, from the\nnext song.",
                                  "PS2|Custom"),
    NamedRow<&Config::cubic_interpolation>("audio.interpolation", "Interpolation",
                                           "\"Interpolation\"\nPS2: soft, as on the\nconsole.\nCubic: crisper highs.", "PS2|Cubic"),
};

constexpr Row kControlRows[] = {
    GameRow<&ConfigGameOptions::vibration, true>("input.vibration", "Vibration", "On|Off", 0x15F),
    SettingRow("input.mouse_sensitivity", "Mouse Sensitivity", "\"Mouse Sensitivity\"\nHow fast the mouse\nturns the camera.",
               MouseSensitivityCount, MouseSensitivityChoice, SetMouseSensitivity, MouseSensitivityText, nullptr,
               RestoreMouseSensitivity),
    OnOffRow<&Config::mouse_invert_y>("input.mouse_invert_y", "Invert Mouse Y",
                                      "\"Invert Mouse Y\"\nMoving the mouse up\nlooks down."),
    SettingRow("input.mouse_camera_return", "Vertical Return",
               "\"Vertical Return\"\nHow quickly the camera\nreturns to normal height\nafter you tilt it.",
               CameraReturnCount, CameraReturnChoice, SetCameraReturn, CameraReturnText, nullptr, RestoreCameraReturn),
    OnOffRow<&Config::mouse_zoom>("input.mouse_zoom", "Mouse Wheel Zoom",
                                  "\"Mouse Wheel Zoom\"\nScroll to move closer\nor farther from your\ncharacter."),
    SettingRow("input.bindings.zoom_reset", "Reset Zoom", "\"Reset Zoom\"\nRestores the normal\ncamera distance.",
               ZoomResetCount, ZoomResetChoice, SetZoomReset, ZoomResetText, nullptr, RestoreZoomReset),
    NamedRow<&Config::control_type_b>("input.controls", "Button Layout",
                                      "\"Button Layout\"\nType A: the PS2's.\nType B: R1 attacks, L1\nguards, R3 locks on,\nCross interacts.",
                                      "Type A|Type B"),
    ActionRow("input.controller_layout", "Controller Layout",
              "\"Controller Layout\"\nWhat each button does,\non the pad you use.", BeginControllerLayout),
    NamedRow<&Config::camera_modern>("input.camera", "Camera",
                                     "\"Camera\"\nModern: the right\nstick turns and tilts\nthe camera at a speed.\nOriginal: the PS2's.",
                                     "Original|Modern"),
    SettingRow("input.camera_speed_x", "Camera Speed X", "\"Camera Speed X\"\nHow fast the right\nstick turns the camera.\nModern camera.",
               CameraSpeedCount, CameraSpeedXChoice, SetCameraSpeedX, CameraSpeedXText, nullptr, RestoreCameraSpeedX),
    SettingRow("input.camera_speed_y", "Camera Speed Y", "\"Camera Speed Y\"\nHow fast the right\nstick tilts the camera.\nModern camera.",
               CameraSpeedCount, CameraSpeedYChoice, SetCameraSpeedY, CameraSpeedYText, nullptr, RestoreCameraSpeedY),
    OnOffRow<&Config::camera_auto_turn>("input.camera_auto_turn", "Camera Auto-Turn",
                                        "\"Camera Auto-Turn\"\nThe camera swings\nbehind you as you walk.\nModern camera."),
    SettingRow("input.stick_sensitivity", "Stick Sensitivity",
               "\"Stick Sensitivity\"\nHow far a gamepad's\nstick has to tilt.", StickSensitivityCount,
               StickSensitivityChoice, SetStickSensitivity, StickSensitivityText, nullptr, RestoreStickSensitivity),
    OnOffRow<&Config::stick_invert_x>("input.stick_invert_x", "Invert Stick X",
                                      "\"Invert Stick X\"\nFlips the camera's\nleft and right."),
    OnOffRow<&Config::stick_invert_y>("input.stick_invert_y", "Invert Stick Y",
                                      "\"Invert Stick Y\"\nFlips the camera's\nup and down."),
    NamedRow<&Config::radial_dead_zone>("input.dead_zone", "Dead Zone",
                                        "\"Dead Zone\"\nAxial: each axis on\nits own. Radial:\nfrom the centre.",
                                        "Axial|Radial"),
    SettingRow("input.dead_zone_size", "Dead Zone Size", "\"Dead Zone Size\"\nTilt ignored around\na stick's centre.",
               DeadZoneSizeCount, DeadZoneSizeChoice, SetDeadZoneSize, DeadZoneSizeText, nullptr, RestoreDeadZoneSize),
    SettingRow("input.gyro", "Gyro", "\"Gyro\"\nWhen tilting the pad\nturns the camera.", GyroCount, GyroChoice, SetGyro,
               nullptr, "Off|Always|First Person|While Held"),
    SettingRow("input.gyro_sensitivity", "Gyro Sensitivity", "\"Gyro Sensitivity\"\nHow fast tilting\nturns the camera.",
               GyroSensitivityCount, GyroSensitivityChoice, SetGyroSensitivity, GyroSensitivityText, nullptr,
               RestoreGyroSensitivity),
    OnOffRow<&Config::gyro_invert_x>("input.gyro_invert_x", "Invert Gyro X",
                                     "\"Invert Gyro X\"\nFlips the gyro's\nleft and right."),
    OnOffRow<&Config::gyro_invert_y>("input.gyro_invert_y", "Invert Gyro Y",
                                     "\"Invert Gyro Y\"\nFlips the gyro's\nup and down."),
};

constexpr Row kAccessibilityRows[] = {
    OnOffRow<&Config::qte_always_win>("game.qte_always_win", "Always Win QTEs",
                                      "\"Always Win QTEs\"\nButton prompts always\nend in a perfect."),
};

constexpr Row kTextRows[] = {
    Row{.key = "game.language",
        .label = "Language",
        .help = "\"Language\"\nThe language of the game;\nAsk shows the language\nscreen at start-up.",
        .count = LanguageCount,
        .get = LanguageChoice,
        .set = SetLanguage,
        .names = "Ask|English|Francais|Deutsch|Italiano|Espanol"},
    GameRow<&ConfigGameOptions::fast_messages, false>("game.message_speed", "Message Speed", "Normal|Fast", 0x160),
    NamedRow<&Config::glyphs_new>("input.glyphs", "Button Symbols",
                                  "\"Button Symbols\"\nNew: redrawn symbols\nfor your controller.\nOriginal: the PS2's.",
                                  "Original|New"),
    SettingRow("input.glyph_device", "Symbols Shown",
               "\"Symbols Shown\"\nAuto: the device you\nuse. Or always show one\nof the others.", GlyphDeviceCount,
               GlyphDeviceChoice, SetGlyphDevice, nullptr, "Auto|PS3|PS4|PS5|PS5 Colored|Xbox|Switch|Steam Deck|Steam Controller|Keyboard"),
    SettingRow("video.text_shadow", "Text Shadow",
               "\"Text Shadow\"\nHow dark the shadow\nunder the letters is.\n50% is the soft one.", ShadowCount,
               TextShadowChoice, SetTextShadow, TextShadowText),
    SettingRow("video.glyph_shadow", "Symbol Shadow",
               "\"Symbol Shadow\"\nHow dark the shadow\nunder the button\nsymbols is.", ShadowCount,
               GlyphShadowChoice, SetGlyphShadow, GlyphShadowText),
    SettingRow("video.name_shadow", "Area Name Shadow",
               "\"Area Name Shadow\"\nHow dark the shadow\nunder the area names\nis, from the next area.", ShadowCount,
               PictureShadowChoice<&Config::name_shadow>, SetPictureShadow<&Config::name_shadow>,
               PictureShadowText<&Config::name_shadow>),
    SettingRow("video.floor_shadow", "Floor Label Shadow",
               "\"Floor Label Shadow\"\nHow dark the shadow\nunder the dungeon floor\nlabels is.", ShadowCount,
               PictureShadowChoice<&Config::floor_shadow>, SetPictureShadow<&Config::floor_shadow>,
               PictureShadowText<&Config::floor_shadow>),
    SettingRow("video.boss_shadow", "Boss Name Shadow",
               "\"Boss Name Shadow\"\nHow dark the shadow\nunder the bosses'\nnames is.", ShadowCount,
               PictureShadowChoice<&Config::boss_shadow>, SetPictureShadow<&Config::boss_shadow>,
               PictureShadowText<&Config::boss_shadow>),
};

// Strings the binding rows point at. A deque never moves what it holds, so the c_str pointers the
// rows keep stay valid as more are added.
const char *Keep(std::string text) {
    static std::deque<std::string> store;
    return store.emplace_back(std::move(text)).c_str();
}

std::string ActionName(std::string_view action) {
    static constexpr struct {
        std::string_view action;
        const char      *name;
    } kNames[] = {
        {.action = "up",             .name = "Up"               },
        {.action = "down",           .name = "Down"             },
        {.action = "left",           .name = "Left"             },
        {.action = "right",          .name = "Right"            },
        {.action = "cross",          .name = "Cross"            },
        {.action = "circle",         .name = "Circle"           },
        {.action = "square",         .name = "Square"           },
        {.action = "triangle",       .name = "Triangle"         },
        {.action = "l1",             .name = "L1"               },
        {.action = "r1",             .name = "R1"               },
        {.action = "l2",             .name = "L2"               },
        {.action = "r2",             .name = "R2"               },
        {.action = "l3",             .name = "L3"               },
        {.action = "r3",             .name = "R3"               },
        {.action = "start",          .name = "Start"            },
        {.action = "select",         .name = "Select"           },
        {.action = "lx-",            .name = "Left Stick Left"  },
        {.action = "lx+",            .name = "Left Stick Right" },
        {.action = "ly-",            .name = "Left Stick Up"    },
        {.action = "ly+",            .name = "Left Stick Down"  },
        {.action = "rx-",            .name = "Right Stick Left" },
        {.action = "rx+",            .name = "Right Stick Right"},
        {.action = "ry-",            .name = "Right Stick Up"   },
        {.action = "ry+",            .name = "Right Stick Down" },
        {.action = "fps_toggle",     .name = "Toggle FPS"       },
        {.action = "developer_menu", .name = "Developer Menu"   },
        {.action = "debug_menu",     .name = "Debug Menu"       },
        {.action = "walk",           .name = "Walk"             },
        {.action = "gyro_hold",      .name = "Gyro Hold"        },
        {.action = "zoom_reset",     .name = "Reset Zoom"       },
    };

    for (const auto &entry : kNames) {
        if (entry.action == action) {
            return entry.name;
        }
    }
    return std::string(action);
}

int One(const Config & /*config*/) {
    return 1;
}

int Zero(const Config & /*config*/) {
    return 0;
}

void NoopSet(Config & /*config*/, int /*choice*/) {}

void RemoveBinding(Config &config, std::string_view action) {
    std::erase_if(config.key_bindings, [&](const ConfigKeyBinding &binding) {
        return std::string_view(binding.action) == action;
    });
}

// One row per action, in the order the game reads them. The whole-axis actions (lx ly rx ry) only
// take MouseX/MouseY, so a key cannot go on them, Reset Zoom is edited by its own Controls row, and
// Dark Cloud 2's mode debug menu and quick loadout have nothing to do in this game.
std::span<const Row> BindingRows() {
    static const std::vector<Row> rows = [] {
        std::vector<Row> list;
        for (const InputActionInfo &info : InputActions()) {
            if (info.whole_axis || info.action == "zoom_reset" || info.action == "mode_debug_menu" || info.action == "quick_loadout") {
                continue;
            }
            Row row;
            row.key = Keep("input.bindings." + std::string(info.action));
            row.label = Keep(ActionName(info.action));
            row.help = Keep("\"" + ActionName(info.action) + "\"\nPress confirm, then a\nkey or mouse button, to\nrebind it.");
            row.count = One;
            row.get = Zero;
            row.set = NoopSet;
            row.action = Keep(std::string(info.action));
            list.push_back(row);
        }
        return list;
    }();
    return rows;
}

// ---- the Mods page: the loaded packs' settings (docs/DOCUMENTS.md, "Pack settings") ----

const noktus::packs::Setting *SettingOf(const Row &row) {
    const auto &packs = platform::datapacks::Settings();
    if (row.pack < 0 || std::cmp_greater_equal(row.pack, packs.size()) || row.setting < 0 ||
        std::cmp_greater_equal(row.setting, packs[static_cast<std::size_t>(row.pack)].settings.size())) {
        return nullptr;
    }
    return &packs[static_cast<std::size_t>(row.pack)].settings[static_cast<std::size_t>(row.setting)];
}

const std::string &PackIdOf(const Row &row) {
    return platform::datapacks::Settings()[static_cast<std::size_t>(row.pack)].id;
}

// The player's choice for a pack's setting, where the setting takes it; else its default.
nlohmann::json Chosen(const Row &row, const noktus::packs::Setting &setting, const Config &config) {
    if (const auto pack = config.pack_settings.find(PackIdOf(row)); pack != config.pack_settings.end()) {
        if (const auto found = pack->second.find(setting.id); found != pack->second.end()) {
            nlohmann::json value = nlohmann::json::parse(found->second, nullptr, false);
            if (noktus::packs::SettingAccepts(setting, value)) {
                return value;
            }
        }
    }
    return setting.fallback;
}

constexpr int kMostNumberSteps = 1000;

int SettingCount(const noktus::packs::Setting &setting) {
    switch (setting.type) {
        case noktus::packs::Setting::Type::Switch:
            return 2;
        case noktus::packs::Setting::Type::Choice:
            return static_cast<int>(setting.choices.size());
        case noktus::packs::Setting::Type::Number:
            return std::min(kMostNumberSteps, static_cast<int>(std::floor((setting.most - setting.least) / setting.step + 1e-6)) + 1);
    }
    return 0;
}

// A switch's On first, as the game's own switches show.
int SettingIndex(const noktus::packs::Setting &setting, const nlohmann::json &value) {
    switch (setting.type) {
        case noktus::packs::Setting::Type::Switch:
            return value.get<bool>() ? 0 : 1;
        case noktus::packs::Setting::Type::Choice:
            return static_cast<int>(std::ranges::find(setting.choices, value.get<std::string>(), &noktus::packs::Setting::Choice::id) - setting.choices.begin());
        case noktus::packs::Setting::Type::Number:
            return static_cast<int>(std::lround((value.get<double>() - setting.least) / setting.step));
    }
    return 0;
}

nlohmann::json SettingAt(const noktus::packs::Setting &setting, int index) {
    switch (setting.type) {
        case noktus::packs::Setting::Type::Switch:
            return index == 0;
        case noktus::packs::Setting::Type::Choice:
            return setting.choices[static_cast<std::size_t>(std::clamp(index, 0, SettingCount(setting) - 1))].id;
        case noktus::packs::Setting::Type::Number: {
            // Snapped to a millionth, so a step of 0.1 shows and keeps 0.3, not its float error.
            const double value = std::round((setting.least + (setting.step * std::clamp(index, 0, SettingCount(setting) - 1))) * 1e6) / 1e6;
            return std::round(value) == value ? nlohmann::json(static_cast<long long>(value)) : nlohmann::json(value);
        }
    }
    return {};
}

// A pack's own name for what the game font can draw where the pack gives no text: its ID, words apart.
std::string Readable(std::string id) {
    std::ranges::replace(id, '_', ' ');
    return id;
}

std::string StringsKey(const Row &row, const noktus::packs::Setting &setting) {
    return std::format("pack.{}.setting.{}", PackIdOf(row), setting.id);
}

bool Always() {
    return true;
}

// The Mods page and the packs' pages, made again when the packs are: on the Mods page a row for each loaded pack with settings, by its name,
// that opens its page (Pages() puts them after the tabs, so the first is page `first`); or a row saying no pack has any. On a pack's page,
// a row a setting.
struct ModsMade {
    std::vector<Row>              list;
    std::vector<std::vector<Row>> packs;
    std::vector<std::string>      names; /**< Each pack's page's heading. */
};

// A pack's action's row, on its page: rebound as a key binding is (input::pack_actions).
Row PackActionRow(const input::pack_actions::Action &action) {
    Row row;
    row.key = Keep("packs." + action.id);
    row.label = Keep(Readable(action.label));
    row.help = "\"Mods\"\nPress confirm, then a\nkey or button, to\nrebind this action.";
    row.count = One;
    row.get = Zero;
    row.set = NoopSet;
    row.pack_action = Keep(action.id);
    return row;
}

const ModsMade &Mods(int first) {
    static ModsMade      made;
    static std::uint64_t built = ~std::uint64_t{0};
    static int           built_first = -1;
    static std::uint64_t built_actions = ~std::uint64_t{0};
    if (built == platform::datapacks::Generation() && built_actions == input::pack_actions::Generation() && built_first == first) {
        return made;
    }
    built = platform::datapacks::Generation();
    built_actions = input::pack_actions::Generation();
    built_first = first;
    made = {};
    // A pack's page: its settings, then the actions its scripts bound; a pack with actions and no settings has one too.
    const auto add_page = [&](const std::string &id, const std::string &name) -> std::vector<Row> & {
        Row entry;
        entry.key = Keep("packs." + id);
        entry.label = Keep(Readable(name)); // a folder's name may hold _, which the game font can't draw
        entry.help = "\"Mods\"\nOpens this pack's\nsettings.";
        entry.enters = first + static_cast<int>(made.packs.size());
        made.list.push_back(entry);
        made.names.push_back(Readable(name));
        return made.packs.emplace_back();
    };
    const auto add_actions = [](std::vector<Row> &rows, std::string_view id) {
        for (const input::pack_actions::Action &action : input::pack_actions::Actions()) {
            if (action.pack == id) {
                rows.push_back(PackActionRow(action));
            }
        }
    };
    const auto &packs = platform::datapacks::Settings();
    for (std::size_t pack = 0; pack < packs.size(); pack++) {
        std::vector<Row> &rows = add_page(packs[pack].id, packs[pack].name);
        for (std::size_t setting = 0; setting < packs[pack].settings.size(); setting++) {
            Row row;
            row.key = Keep(std::format("packs.{}.{}", packs[pack].id, packs[pack].settings[setting].id));
            row.label = Keep(Readable(packs[pack].settings[setting].id));
            row.pack = static_cast<int>(pack);
            row.setting = static_cast<int>(setting);
            rows.push_back(row);
        }
        add_actions(rows, packs[pack].id);
    }
    for (const input::pack_actions::Action &action : input::pack_actions::Actions()) {
        const bool listed = std::ranges::any_of(made.list, [&](const Row &entry) { return std::string_view(entry.key) == "packs." + action.pack; });
        if (!listed) {
            add_actions(add_page(action.pack, action.pack), action.pack);
        }
    }
    if (made.list.empty()) {
        Row none;
        none.key = "mods.none";
        none.label = "No pack has settings";
        none.help = "\"Mods\"\nPacks are turned on and\noff in the launcher.";
        none.count = One;
        none.get = Zero;
        none.set = NoopSet;
        none.unavailable = Always;
        none.unavailable_text = "";
        made.list.push_back(none);
    }
    return made;
}

} // namespace

int RowCount(const Row &row, const Config &config) {
    if (const noktus::packs::Setting *setting = SettingOf(row)) {
        return SettingCount(*setting);
    }
    return row.count != nullptr ? row.count(config) : 0;
}

int RowGet(const Row &row, const Config &config) {
    if (const noktus::packs::Setting *setting = SettingOf(row)) {
        return SettingIndex(*setting, Chosen(row, *setting, config));
    }
    return row.get != nullptr ? row.get(config) : 0;
}

void RowSet(const Row &row, Config &config, int choice) {
    if (const noktus::packs::Setting *setting = SettingOf(row)) {
        config.pack_settings[PackIdOf(row)][setting->id] = SettingAt(*setting, choice).dump();
    } else if (row.set != nullptr) {
        row.set(config, choice);
    }
}

std::string RowLabel(const Row &row) {
    if (const noktus::packs::Setting *setting = SettingOf(row)) {
        return LocalizeText(StringsKey(row, *setting), row.label);
    }
    return LocalizeText("options." + std::string(row.key) + ".label", row.label);
}

namespace {

// What the row's own help says.
std::string OwnHelp(const Row &row) {
    if (const noktus::packs::Setting *setting = SettingOf(row)) {
        return LocalizeText(StringsKey(row, *setting) + ".help", "\"" + std::string(row.label) + "\"");
    }
    if (row.enters >= 0) {
        return LocalizeText("options.mods.pack.help", row.help);
    }
    if (row.pack_action != nullptr) {
        return LocalizeText("options.mods.action.help", row.help);
    }
    return row.help != nullptr ? LocalizeText("options." + std::string(row.key) + ".help", row.help) : std::string();
}

// A held row's help (RowHeld): the pack holding it, under what the row says.
std::string WithHolder(const Row &row, std::string help) {
    if (!RowHeld(row)) {
        return help;
    }
    std::string line = LocalizeText("options.held", "Held by {pack}.");
    if (const std::size_t at = line.find("{pack}"); at != std::string::npos) {
        line.replace(at, 6, ConfigHeldBy(row.key));
    }
    return help.empty() ? line : help + "\n" + line;
}

} // namespace

std::string RowHelp(const Row &row) {
    return WithHolder(row, OwnHelp(row));
}

namespace {

bool g_pages_held = false;
// The New Game window (SetCharacterPages): the screen showing only a new character's options, on a page of their own.
bool              g_character_pages = false;
std::vector<Row>  g_character_rows;
std::vector<Page> g_character_page;

std::span<const Page> AllPages();

} // namespace

void HoldPages(bool held) {
    g_pages_held = held;
}

void SetCharacterPages(bool shown) {
    g_character_pages = false;
    g_character_rows.clear();
    g_character_page.clear();
    if (!shown) {
        return;
    }
    // A row for each option a character keeps, the game's then the packs', as Options shows it.
    const std::span<const Page> pages = AllPages();
    for (const std::string &key : ConfigCharacterKeys()) {
        for (const Page &page : pages) {
            const auto row = std::ranges::find_if(page.rows, [&key](const Row &each) { return each.key != nullptr && key == each.key; });
            if (row != page.rows.end()) {
                g_character_rows.push_back(*row);
                break;
            }
        }
    }
    g_character_page.push_back({"Character", "\"Character\"\nThis game's own options.\nChange them later in\nOptions.", g_character_rows});
    g_character_pages = true;
}

bool CharacterPagesShown() {
    return g_character_pages;
}

std::span<const Page> Pages() {
    return g_character_pages ? std::span<const Page>(g_character_page) : AllPages();
}

namespace {

std::span<const Page> AllPages() {
    static std::vector<Page>  pages;
    static std::uint64_t      built = ~std::uint64_t{0};
    static std::uint64_t      built_actions = ~std::uint64_t{0};
    // The Mods page's rows are the packs' settings and actions: made again when they are, but not while the screen shows them.
    if (!pages.empty() && (g_pages_held || (built == platform::datapacks::Generation() && built_actions == input::pack_actions::Generation()))) {
        return pages;
    }
    built = platform::datapacks::Generation();
    built_actions = input::pack_actions::Generation();
    pages = {
        {"Game",          "\"Game\"\nHow the game plays.",                           kGameRows         },
        {"Display",       "\"Display\"\nThe window and screen.",                     DisplayRows()     },
        {"Quality",       "\"Quality\"\nHow the picture is\ndrawn, and its cost.",       kQualityRows      },
        {"Audio",         "\"Audio\"\nSound and music.",                             kAudioRows        },
        {"Controls",      "\"Controls\"\nMouse, gamepad and gyro.",                  kControlRows      },
        {"Text",          "\"Text\"\nLanguage, lettering and\nsymbols.",             kTextRows         },
        {"Accessibility", "\"Accessibility\"\nHelp with harder parts\nof the game.", kAccessibilityRows},
        {"Bindings",      "\"Bindings\"\nWhat each key and\nmouse button does.",     BindingRows()     },
    };
    // The tabs, then each pack's page, entered from its row on the Mods page.
    const int  mods = static_cast<int>(pages.size());
    const auto &made = Mods(mods + 1);
    pages.push_back({"Mods", "\"Mods\"\nSettings of the packs\nthat are on.", made.list});
    for (std::size_t pack = 0; pack < made.packs.size(); pack++) {
        pages.push_back({.name = Keep(made.names[pack]),
                         .help = "\"Mods\"\nThis pack's settings.\nThose marked * apply\nat the next start.",
                         .rows = made.packs[pack],
                         .parent = mods});
    }
    return pages;
}

} // namespace

int TabCount() {
    const auto pages = Pages();
    return static_cast<int>(std::ranges::count(pages, -1, &Page::parent));
}

// The Options screen's own text is looked up by key, in the language the game is in (localize.hpp); the
// English here is what it shows where the language has none. A setting's strings are options.<its
// config.json name>.label, .help and .choice.<n>, and a page's is options.page.<name>.
namespace {

// A value a row works out itself ("Desktop", "Unlimited") by its English: options.<name>.value.<English>.
std::string ValueText(const Row &row, const std::string &english) {
    return LocalizeText("options." + std::string(row.key) + ".value." + english, english);
}

std::string ChoiceText(const Row &row, int choice) {
    if (const noktus::packs::Setting *setting = SettingOf(row)) {
        // A switch On or Off as the game's own switches; a choice by the pack's strings; a number as it is.
        const nlohmann::json value = SettingAt(*setting, choice);
        switch (setting->type) {
            case noktus::packs::Setting::Type::Switch:
                return LocalizeText("options.packs.choice." + std::to_string(choice), choice == 0 ? "On" : "Off");
            case noktus::packs::Setting::Type::Choice:
                return LocalizeText(StringsKey(row, *setting) + ".choice." + value.get<std::string>(), Readable(value.get<std::string>()));
            case noktus::packs::Setting::Type::Number:
                return value.dump();
        }
    }
    return LocalizeText("options." + std::string(row.key) + ".choice." + std::to_string(choice),
                        ChoiceName(row.names, choice));
}

} // namespace

std::string PageKey(const char *name) {
    std::string key = "options.page.";
    for (const char letter : std::string_view(name)) {
        key += static_cast<char>(letter >= 'A' && letter <= 'Z' ? letter - 'A' + 'a' : letter);
    }
    return key;
}

std::vector<std::pair<std::string, std::string>> RowStrings() {
    std::vector<std::pair<std::string, std::string>> out;
    // Rows may share a key (the key-binding rows share one help); the same text twice is listed once, and two
    // texts under one key are both kept for the tests to find.
    auto add = [&](std::string key, std::string english) {
        for (const auto &[have_key, have_english] : out) {
            if (have_key == key && have_english == english) {
                return;
            }
        }
        out.emplace_back(std::move(key), std::move(english));
    };
    auto add_row = [&](const Row &row) {
        // A pack's own rows' text is the pack's (its lang/ files), and its name its own.
        if (std::string_view(row.key).starts_with("packs.")) {
            return;
        }
        const std::string prefix = "options." + std::string(row.key);
        add(prefix + ".label", row.label);
        if (row.help != nullptr) {
            add(prefix + ".help", row.help);
        }
        if (row.unavailable_text != nullptr && *row.unavailable_text != '\0') {
            add(prefix + ".unavailable", row.unavailable_text);
        }
        if (row.names != nullptr) {
            // Every name the row has, though some show only at times (Custom, or what the GPU has room for).
            const int count = static_cast<int>(std::ranges::count(std::string_view(row.names), '|')) + 1;
            for (int choice = 0; choice < count; ++choice) {
                add(prefix + ".choice." + std::to_string(choice), ChoiceName(row.names, choice));
            }
        }
    };
    for (const Page &page : Pages()) {
        if (page.parent < 0) {
            add(PageKey(page.name), page.name);
            add(PageKey(page.name) + ".help", page.help);
        }
        for (const Row &row : page.rows) {
            add_row(row);
        }
    }
    // A pack's row on the Mods page and its page, whose names are the pack's own: their help, whether or not a pack shows.
    add("options.mods.pack.help", "\"Mods\"\nOpens this pack's\nsettings.");
    // The New Game window's page (SetCharacterPages), not among the screen's own.
    add("options.page.character", "Character");
    add("options.page.character.help", "\"Character\"\nThis game's own options.\nChange them later in\nOptions.");
    // A setting a pack holds while a character is in play (RowHeld), under the row's help.
    add("options.held", "Held by {pack}.");
    add("options.mods.pack_page.help", "\"Mods\"\nThis pack's settings.\nThose marked * apply\nat the next start.");
    // A pack's action's row on its page, whose label is the pack's: its help and the mark of a key the game uses too.
    add("options.mods.action.help", "\"Mods\"\nPress confirm, then a\nkey or button, to\nrebind this action.");
    add("options.mods.action.shared", "(shared)");
    // Translated everywhere, whether or not this platform shows them.
    for (const Row &row : std::span(kDisplayRows).last(kHdrRows)) {
        add_row(row);
    }
    // The Mods page's own: a pack's switch On and Off, and the row saying no pack has settings, whether or not it shows.
    add("options.packs.choice.0", "On");
    add("options.packs.choice.1", "Off");
    add("options.mods.none.label", "No pack has settings");
    add("options.mods.none.help", "\"Mods\"\nPacks are turned on and\noff in the launcher.");
    add("options.video.width.value.Desktop", "Desktop");
    add("options.video.max_fps.value.Unlimited", "Unlimited");
    add("options.video.max_fps.value.Refresh Rate", "Refresh Rate");
    add("options.video.hdr_paper_white.value.Auto", "Auto");
    add("options.video.hdr_peak.value.Auto", "Auto");
    return out;
}

bool RowHeld(const Row &row) {
    return row.key != nullptr && !ConfigHeldBy(row.key).empty();
}

bool RowUnavailable(const Row &row) {
    return (row.unavailable != nullptr && row.unavailable()) || RowHeld(row);
}

std::string RowValue(const Row &row, const Config &config) {
    if (row.action != nullptr) {
        return InputBindingLabel(row.action);
    }
    if (row.pack_action != nullptr) {
        // The keys it's on, and whether the game uses one too (only the player can have chosen that).
        const input::pack_actions::Action *action = input::pack_actions::Find(row.pack_action);
        if (action == nullptr) {
            return {};
        }
        std::string value = input::pack_actions::Label(*action);
        if (input::pack_actions::Shared(*action)) {
            value += " " + LocalizeText("options.mods.action.shared", "(shared)");
        }
        return value;
    }
    if (row.unavailable != nullptr && row.unavailable()) {
        return LocalizeText("options." + std::string(row.key) + ".unavailable", row.unavailable_text);
    }
    std::string value = row.text != nullptr ? ValueText(row, row.text(config)) : ChoiceText(row, RowGet(row, config));
    // A pack's live setting applies at once, and a character's as the character's game starts (docs/DOCUMENTS.md, "Pack settings").
    const noktus::packs::Setting *setting = std::string_view(row.key).starts_with("packs.") ? SettingOf(row) : nullptr;
    if (ConfigAppliesOnRestart(row.key) && !(setting != nullptr && (setting->live || setting->character))) {
        value += " *";
    }
    return value;
}

bool StepRow(const Row &row, Config &config, int direction, bool wrap) {
    const bool own = row.count != nullptr && row.get != nullptr && row.set != nullptr;
    if ((!own && SettingOf(row) == nullptr) || direction == 0 || RowUnavailable(row)) {
        return false;
    }
    const int count = RowCount(row, config);
    if (count <= 0) {
        return false;
    }
    const int choice = std::clamp(RowGet(row, config), 0, count - 1);
    direction = direction > 0 ? 1 : -1;
    const int next = wrap ? (choice + direction + count) % count : std::clamp(choice + direction, 0, count - 1);
    if (next == choice) {
        return false;
    }
    RowSet(row, config, next);
    return true;
}

void ResetPage(const Page &page, Config &config) {
    const Config defaults;
    for (const Row &row : page.rows) {
        if (row.action != nullptr) {
            RemoveBinding(config, row.action);
        } else if (row.pack_action != nullptr) {
            config.pack_key_bindings.erase(row.pack_action); // back on the pack's own keys
        } else if (row.activate != nullptr || row.enters >= 0) {
            continue; // nothing of its own to reset
        } else if (row.restore != nullptr) {
            row.restore(config, defaults);
        } else if (const noktus::packs::Setting *setting = SettingOf(row)) {
            // Back to its default: the player's choice forgotten.
            config.pack_settings[PackIdOf(row)].erase(setting->id);
        } else {
            row.set(config, row.get(defaults));
        }
    }
}

void ListResolutions() {
    const Config &config = ConfigGet();
    int           width = 0;
    int           height = 0;
    bool          known = WindowDisplaySize(width, height, !config.fullscreen && !Desktop(config));
    g_render_window_height = WindowPixelHeight();
    g_render_steps = OptionRenderSteps(g_render_window_height);
    g_sizes = OptionResolutionList(DisplayModes(), config.window_width, config.window_height, known, width,
                                   height);
}

void ListDisplayModesAhead() {
    WindowAddEventHook(ForgetDisplayModes);
    DisplayModes();
}

int OptionZoomResetChoice(const Config &config) {
    return ZoomResetChoice(config);
}

int OptionZoomResetCount(const Config &config) {
    return ZoomResetCount(config);
}

std::string OptionZoomResetText(const Config &config) {
    return ZoomResetText(config);
}

void OptionSetZoomReset(Config &config, int choice) {
    SetZoomReset(config, choice);
}

void OptionRestoreZoomReset(Config &config, const Config &defaults) {
    RestoreZoomReset(config, defaults);
}

int OptionCameraReturnChoice(const Config &config) {
    return CameraReturnChoice(config);
}

int OptionCameraReturnCount(const Config &config) {
    return CameraReturnCount(config);
}

std::string OptionCameraReturnText(const Config &config) {
    return CameraReturnText(config);
}

void OptionSetCameraReturn(Config &config, int choice) {
    SetCameraReturn(config, choice);
}

void OptionRestoreCameraReturn(Config &config, const Config &defaults) {
    RestoreCameraReturn(config, defaults);
}

void SetBinding(Config &config, std::string_view action, std::string_view key) {
    auto                     binding = std::ranges::find(config.key_bindings, std::string(action), &ConfigKeyBinding::action);
    std::vector<std::string> keys;
    keys.emplace_back(key);
    if (binding == config.key_bindings.end()) {
        config.key_bindings.push_back({.action = std::string(action), .keys = std::move(keys)});
    } else {
        binding->keys = std::move(keys);
    }
}

bool SetPackBinding(Config &config, std::string_view action, std::string_view key) {
    using input::pack_actions::Source;
    const std::optional<Source> source = input::pack_actions::Parse(key);
    if (!source) {
        return false;
    }
    // As the Bindings page keeps an action's keys apart from its gamepad buttons: a key replaces its keys and mouse buttons, a button its
    // gamepad buttons, and the others stay.
    const auto pad = [](const Source &one) { return one.kind == Source::Kind::Button || one.kind == Source::Kind::Trigger; };
    std::vector<std::string> names;
    if (const input::pack_actions::Action *now = input::pack_actions::Find(action)) {
        for (const Source &other : now->sources) {
            if (pad(other) != pad(*source) && names.size() + 1 < input::pack_actions::kMostKeys) {
                names.push_back(input::pack_actions::NameOf(other));
            }
        }
    }
    names.push_back(input::pack_actions::NameOf(*source));
    config.pack_key_bindings[std::string(action)] = std::move(names);
    return true;
}

} // namespace dc::options
