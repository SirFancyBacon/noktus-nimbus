#include "ui/boss_caption.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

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
    static node::GameScreen screen("game:boss_caption");
    node::ScreenValues     &values = screen.Values();
    values.Set("place", node::Vec2{x, y});
    values.Set("alpha", static_cast<double>(std::clamp(alpha, 0, 128)) / 128.0);
    values.Set("top", top);
    values.Set("name", name);
    values.Set("has_top", !top.empty());
    values.Set("alone", top.empty());
    // As strong as the shadow the port casts under the other pictures of text at the same slider (localize_texture.cpp).
    const int percent = std::clamp(platform::ConfigGet().boss_shadow, 0, 100);
    values.Set("shadow", static_cast<double>(1.0f - std::exp(-static_cast<float>(percent) / 30.0f)));
    game::DrawGameScreen(screen);
    return true;
}

} // namespace dc::ui::boss_caption
