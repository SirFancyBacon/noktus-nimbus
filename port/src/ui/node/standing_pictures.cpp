#include "ui/node/standing_pictures.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <print>
#include <string>

#include "menu_draw.hpp"
#include "render/texture_registry.hpp"
#include "texture.hpp"

namespace dc::ui::node {

namespace {

struct Listed {
    std::string_view name; /**< The sheet's picture, as the texture manager names it. */
    std::string_view file; /**< The menu file it's in, under the menus' language folder. */
};

// The sheets a scene of the game's may draw where the area doesn't load them.
constexpr std::array<Listed, 1> kListed = {
    {
     {.name = "itempack", .file = "itempack.img"},
     }
};

struct Made {
    game::CTexture             texture;
    unsigned                   key = 0; /**< Its texture, once made. */
    render::PortDecodedTexture pending; /**< Its pixels, read and kept while its texture can't be made yet. */
    bool                       has_pending = false;
    int                        language = -1;
    bool                       failed = false;
};

int CeilLog2(unsigned value) {
    int log = 0;
    while ((1u << log) < value) {
        log++;
    }
    return log;
}

} // namespace

game::CTexture *StandingPicture(std::string_view name) {
    const auto listed = std::ranges::find(kListed, name, &Listed::name);
    if (listed == kListed.end()) {
        return nullptr;
    }
    static std::map<std::string_view, Made> made;
    static std::map<std::string_view, bool> said;
    Made                                   &sheet = made[listed->name];
    const int                               language = game::GetMenuLangFlag();

    const auto fail = [&](std::string_view why) -> game::CTexture * {
        if (!said[listed->name]) {
            said[listed->name] = true;
            std::println(stderr, "ui: the {} sheet ({}) can't be drawn where the area doesn't load it: {}", listed->name, listed->file, why);
        }
        return nullptr;
    };

    if (sheet.language != language) {
        // Made again in another language: the one before goes.
        sheet.language = language;
        sheet.failed = true;
        sheet.has_pending = false;
        sheet.pending = {};
        if (sheet.key != 0) {
            render::PortReleaseKey(sheet.key);
            sheet.key = 0;
        }
        // Its path, as the menus' files are found, only as it's read: it's asked for at each sprite drawn.
        std::string path = game::GetMenuTextureDir();
        path += game::GetNowSelectLanguage(language);
        path += listed->file;
        std::string error;
        if (render::PortLegacyTexturePath()) {
            return fail("the data has no converted pictures");
        }
        if (!render::PortLoadBakedTexture(render::PortTextureDocumentFromAlias(path), listed->name, 0, 0, 0, 0, nullptr, 0, sheet.pending, error)) {
            sheet.pending = {};
            return fail(error);
        }
        sheet.has_pending = true;
    }
    if (!sheet.has_pending) {
        return sheet.failed ? nullptr : &sheet.texture;
    }

    // Its pixels are read once; only making its texture is tried again while it can't be, as a pack's icon's is.
    const render::PortDecodedTexture &decoded = sheet.pending;
    const unsigned                    key = render::PortCreateTexture(decoded, render::PortTextureOwner::Other, nullptr);
    if (key == 0) {
        return fail("its texture can't be made");
    }
    game::CTexture &texture = sheet.texture;
    texture.Initialize();
    std::ranges::copy(listed->name, texture.name);
    texture.name[listed->name.size()] = '\0';
    texture.width = static_cast<short>(decoded.width);
    texture.height = static_cast<short>(decoded.height);
    texture.bpp = 4;
    texture.block = -1;
    // A true-colour picture, as retail's converted ones are entered: its width in 64s and its sides as powers of two.
    const auto width = static_cast<u_long>(std::max(1u, decoded.width >> 6));
    texture.tex0 = static_cast<u_long>(key) | (width << 14) | (static_cast<u_long>(CeilLog2(decoded.width)) << 26) |
                   (static_cast<u_long>(CeilLog2(decoded.height)) << 30) | (1ull << 34);
    texture.tex1 = 0;
    sheet.key = key;
    sheet.failed = false;
    sheet.has_pending = false;
    sheet.pending = {};
    return &texture;
}

} // namespace dc::ui::node
