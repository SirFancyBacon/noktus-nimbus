#include "ui/boss_caption.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "localize/localize.hpp"
#include "menu_tree.hpp"
#include "platform/config.hpp"
#include "text/caption_text.hpp"
#include "ui/node/game_screen.hpp"

namespace dc::ui::boss_caption {

namespace {

// Each boss's caption as the disc's English pictures letter it: the smaller line above (none for a name alone) and the name.
struct Caption {
    std::string_view top;
    std::string_view name;
};
constexpr std::array<Caption, 7> kEnglish = {
    {{"DIVINE BEAST", "DRAN"},
     {"FOREST KEEPER", "MASTERUTAN"},
     {"ICE QUEEN", "LA SAIA"},
     {"", "KING'S CURSE"},
     {"RAGING MOON WARRIOR", "MINOTAUR JOE"},
     {"", "DARK GENIE"},
     {"BLACK KNIGHT", "PENDRAGON"}}
};

std::string Key(int boss, std::string_view line) {
    return std::format("boss.caption.{}.{}", boss, line);
}

// The card's lines in the scene (game:boss_caption) at x, y and alpha (0 to 128), its shadow at Boss Name Shadow's strength.
void DrawLines(const std::string &top, const std::string &name, const std::string &epithet, float x, float y, int alpha) {
    static node::GameScreen screen("game:boss_caption");
    node::ScreenValues     &values = screen.Values();
    values.Set("place", node::Vec2{x, y});
    values.Set("alpha", static_cast<double>(std::clamp(alpha, 0, 128)) / 128.0);
    values.Set("top", top);
    values.Set("name", name);
    values.Set("epithet", epithet);
    values.Set("has_top", !top.empty());
    values.Set("alone", top.empty());
    values.Set("has_epithet", !epithet.empty());
    // As strong as the shadow the port casts under the other pictures of text at the same slider (localize_texture.cpp).
    const int percent = std::clamp(platform::ConfigGet().boss_shadow, 0, 100);
    values.Set("shadow", static_cast<double>(1.0f - std::exp(-static_cast<float>(percent) / 30.0f)));
    game::DrawGameScreen(screen);
}

// Where retail's boss cards stand (the events' _DRAW_SPRITE(192, 320, ...)), and how many ticks a pack's card eases in and out over.
constexpr float kCardX = 192.0f;
constexpr float kCardY = 320.0f;
constexpr int   kEase = 15;

// A pack's card waiting, and whether it's showing and for how many ticks so far.
std::optional<ScriptCard> g_card;
bool                      g_showing = false;
int                       g_shown = 0;

} // namespace

std::vector<std::pair<std::string, std::string>> Strings() {
    std::vector<std::pair<std::string, std::string>> out;
    for (int boss = 1; boss <= static_cast<int>(kEnglish.size()); boss++) {
        const Caption &caption = kEnglish[static_cast<std::size_t>(boss - 1)];
        if (!caption.top.empty()) {
            out.emplace_back(Key(boss, "top"), std::string(caption.top));
        }
        out.emplace_back(Key(boss, "name"), std::string(caption.name));
    }
    return out;
}

int BossOfPicture(std::string_view name) {
    if (name.size() != 6 || !name.starts_with("boss_") || name[5] < '1' || name[5] > '0' + static_cast<int>(kEnglish.size())) {
        return 0;
    }
    return name[5] - '0';
}

bool Draw(int boss, float x, float y, int alpha) {
    if (boss < 1 || boss > static_cast<int>(kEnglish.size()) || !text::caption::BossReady()) {
        return false;
    }
    const Caption    &caption = kEnglish[static_cast<std::size_t>(boss - 1)];
    const std::string top = caption.top.empty() ? std::string() : localize::LocalizeText(Key(boss, "top"), caption.top);
    const std::string name = localize::LocalizeText(Key(boss, "name"), caption.name);
    DrawLines(top, name, std::string(), x, y, alpha);
    return true;
}

bool Ask(ScriptCard card) {
    if (g_card) {
        return false;
    }
    card.frames = std::clamp(card.frames, kLeastFrames, kMostFrames);
    g_card = std::move(card);
    g_showing = false;
    g_shown = 0;
    return true;
}

bool BeginDungeon() {
    if (!g_card || g_showing) {
        return false;
    }
    g_showing = true;
    g_shown = 0;
    return true;
}

bool StepDungeon() {
    if (!g_card || !g_showing) {
        g_showing = false;
        return false;
    }
    if (++g_shown >= g_card->frames) {
        g_card.reset();
        g_showing = false;
        return false;
    }
    return true;
}

bool Busy() {
    return g_card.has_value();
}

void DrawScript() {
    if (!g_card || !g_showing || !text::caption::BossReady()) {
        return;
    }
    // Each tick it shows counted from 1, so it eases in and out alike over its frames ticks.
    const int left = g_card->frames - g_shown;
    const int alpha = 128 * std::min({g_shown + 1, left, kEase}) / kEase;
    DrawLines(g_card->kicker, g_card->name, g_card->epithet, kCardX, kCardY, alpha);
}

void RemovePack(std::string_view pack) {
    if (g_card && g_card->pack == pack) {
        g_card.reset();
    }
}

void ClearScript() {
    g_card.reset();
    g_showing = false;
    g_shown = 0;
}

void ModeStarts(bool dungeon) {
    if (!dungeon) {
        ClearScript();
        return;
    }
    g_showing = false;
    g_shown = 0;
}

} // namespace dc::ui::boss_caption
