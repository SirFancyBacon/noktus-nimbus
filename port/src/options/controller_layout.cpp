#include "options/controller_layout.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <map>
#include <optional>
#include <print>
#include <string>
#include <vector>

#include "localize/localize.hpp"
#include "menu_draw.hpp"
#include "options/screen.hpp"
#include "platform/config.hpp"
#include "render/draw2d.hpp"
#include "text/glyph_draw.hpp"
#include "ui/framework/types.hpp"
#include "ui/node/canvas.hpp"
#include "ui/node/render_canvas.hpp"

namespace dc::options {

using namespace dc::game;
using namespace dc::localize;
using namespace dc::render;
using namespace dc::platform;

namespace {

using glyphs::Button;

// What the field's buttons do (input/controls, docs/PC.md's pad table), under each layout.
constexpr Callout kTypeA[] = {
    {Button::Cross,     "cross",    "options.controller_layout.attack_talk",   "Attack, Talk" },
    {Button::Circle,    "circle",   "options.controller_layout.lock_on",       "Lock On"      },
    {Button::Square,    "square",   "options.controller_layout.use_item",      "Use Item"     },
    {Button::Triangle,  "triangle", "options.controller_layout.menu",          "Menu"         },
    {Button::R1,        "r1",       "options.controller_layout.guard",         "Guard"        },
    {Button::L1,        "l1",       "options.controller_layout.next_target",   "Next Target"  },
    {Button::R2,        "r2",       "options.controller_layout.first_person",  "First Person" },
    {Button::L2,        "l2",       "options.controller_layout.camera_behind", "Camera Behind"},
    {Button::Select,    "select",   "options.controller_layout.switch_ally",   "Switch Ally"  },
    {Button::Start,     "start",    "options.controller_layout.pause",         "Pause"        },
    {Button::DpadSides, "dpad",     "options.controller_layout.pick_item",     "Pick Item"    },
    {Button::LStick,    "lstick",   "options.controller_layout.move",          "Move"         },
    {Button::RStick,    "rstick",   "options.controller_layout.camera",        "Camera"       },
};
constexpr Callout kTypeB[] = {
    {Button::R1,        "r1",       "options.controller_layout.attack",       "Attack"      },
    {Button::L1,        "l1",       "options.controller_layout.guard",        "Guard"       },
    {Button::Cross,     "cross",    "options.controller_layout.open_talk",    "Open, Talk"  },
    {Button::Square,    "square",   "options.controller_layout.use_item",     "Use Item"    },
    {Button::Triangle,  "triangle", "options.controller_layout.menu",         "Menu"        },
    {Button::R3,        "r3",       "options.controller_layout.lock_on",      "Lock On"     },
    {Button::L2,        "l2",       "options.controller_layout.first_person", "First Person"},
    {Button::Select,    "select",   "options.controller_layout.switch_ally",  "Switch Ally" },
    {Button::Start,     "start",    "options.controller_layout.pause",        "Pause"       },
    {Button::DpadSides, "dpad",     "options.controller_layout.pick_item",    "Pick Item"   },
    {Button::LStick,    "lstick",   "options.controller_layout.move",         "Move"        },
    {Button::RStick,    "rstick",   "options.controller_layout.camera",       "Camera"      },
};

constexpr const char *kHelpText = "\"Controller Layout\"\n{left}{right} Type A or Type B.\nIn menus {cross} confirms\nand {circle} goes back.";
constexpr const char *kFlickText = "Flick the right stick: next target";
constexpr const char *kTurnText = "Not locked on, {L1} and {R1} turn the camera";
constexpr const char *kFolder = "textures/controllers/";

// The screen, in the frame's 640 by 480: the layout's name under the tabs, the labels in two columns either side of the pad.
constexpr float kPictureWidth = 208.0f;
constexpr float kPictureHeight = 156.0f;
constexpr float kPictureX = 360.0f - kPictureWidth / 2.0f;
constexpr float kPictureY = 168.0f;
constexpr int   kNameY = 122;
constexpr int   kNoteY = 142;
constexpr int   kTop = 162;    // the highest a label's middle goes
constexpr int   kBottom = 338; // and the lowest
constexpr int   kGap = 20;     // between two labels' middles
constexpr int   kSymbol = 18;  // a symbol's slot
constexpr int   kLeftSymbol = 230;
constexpr int   kRightSymbol = 472;
constexpr int   kLabelHeight = 18;

struct Family {
    std::string                                 picture;
    std::map<std::string, std::array<float, 2>> buttons;
};

struct Index {
    std::map<std::string, std::string> styles;
    std::map<std::string, Family>      families;
    std::string                        line;
};

std::filesystem::path g_folder; // tests' (ControllerLayoutUseFolder); empty for lang/'s
std::optional<Index>  g_index;  // read once found

Index ReadControllers() {
    Index                       out;
    const std::filesystem::path file =
        g_folder.empty() ? LocalizeFindFile(std::string(kFolder) + "controllers.json") : g_folder / "controllers.json";
    if (file.empty() || !std::filesystem::exists(file)) {
        return out;
    }
    {
        std::ifstream        stream(file, std::ios::binary);
        const nlohmann::json json = nlohmann::json::parse(stream, nullptr, false);
        if (!json.is_object()) {
            std::println(stderr, "controllers: {} isn't JSON the screen reads", file.string());
            return out;
        }
        if (json.contains("styles") && json["styles"].is_object()) {
            for (const auto &[style, family] : json["styles"].items()) {
                if (family.is_string()) {
                    out.styles[style] = family.get<std::string>();
                }
            }
        }
        if (json.contains("line") && json["line"].is_string()) {
            out.line = json["line"].get<std::string>();
        }
        if (json.contains("families") && json["families"].is_object()) {
            for (const auto &[name, entry] : json["families"].items()) {
                if (!entry.is_object() || !entry.contains("picture") || !entry["picture"].is_string()) {
                    continue;
                }
                Family family;
                family.picture = entry["picture"].get<std::string>();
                if (entry.contains("buttons") && entry["buttons"].is_object()) {
                    for (const auto &[button, at] : entry["buttons"].items()) {
                        if (at.is_array() && at.size() == 2 && at[0].is_number() && at[1].is_number()) {
                            family.buttons[button] = {at[0].get<float>(), at[1].get<float>()};
                        }
                    }
                }
                out.families[name] = std::move(family);
            }
        }
    }
    return out;
}

// Read once; without it every pad shows as the keyboard's list, which the log says once.
const Index &Controllers() {
    if (!g_index) {
        g_index = ReadControllers();
        if (g_index->families.empty()) {
            std::println(stderr, "controllers: no pictures in lang/{}controllers.json; the Controller Layout screen lists the buttons", kFolder);
        }
    }
    return *g_index;
}

struct State {
    bool open = false;
    bool type_b = false;
    int  name_left = 0; // the name and its arrows, and Back, as last drawn: what a click hits
    int  name_right = 0;
    int  back_right = 0;
};

State g_layout;

// A button's symbol in the style shown: the button symbols' own, or the PS3's where the game's own art is chosen (it has no sticks).
bool Symbol(Button button, std::string_view style, glyphs::Image &image) {
    static constexpr std::array<const char *, 21> kNames = {"cross", "circle", "square", "triangle", "l1", "r1", "l2",
                                                            "r2", "start", "select", "dpad", "dpad_ud", "dpad_lr", "up",
                                                            "down", "left", "right", "l3", "r3", "lstick", "rstick"};
    if (!style.empty() && glyphs::Find(button, image)) {
        return true;
    }
    return glyphs::FindNamed("ps3", kNames[static_cast<std::size_t>(button)], image);
}

std::string Label(const Callout &callout) {
    return LocalizeText(callout.key, callout.english);
}

} // namespace

std::span<const Callout> LayoutCallouts(bool type_b) {
    return type_b ? std::span<const Callout>(kTypeB) : std::span<const Callout>(kTypeA);
}

std::string LayoutFamily(std::string_view style) {
    const Index &index = Controllers();
    const auto   found = index.styles.find(std::string(style));
    if (found == index.styles.end() || !index.families.contains(found->second)) {
        return {};
    }
    return found->second;
}

bool LayoutAnchor(std::string_view family, std::string_view anchor, float &x, float &y) {
    const Index &index = Controllers();
    const auto   found = index.families.find(std::string(family));
    if (found == index.families.end()) {
        return false;
    }
    const auto button = found->second.buttons.find(std::string(anchor));
    if (button == found->second.buttons.end()) {
        return false;
    }
    x = button->second[0];
    y = button->second[1];
    return true;
}

std::vector<std::pair<std::string, std::string>> ControllerLayoutStrings() {
    std::vector<std::pair<std::string, std::string>> out = {
        {"options.controller_layout.help",  kHelpText },
        {"options.controller_layout.flick", kFlickText},
        {"options.controller_layout.turn",  kTurnText },
    };
    for (const bool type_b : {false, true}) {
        for (const Callout &callout : LayoutCallouts(type_b)) {
            if (std::ranges::none_of(out, [&](const auto &entry) { return entry.first == callout.key; })) {
                out.emplace_back(callout.key, callout.english);
            }
        }
    }
    return out;
}

std::string ControllerLayoutHelp() {
    return LocalizeText("options.controller_layout.help", kHelpText);
}

void BeginControllerLayout() {
    g_layout = {.open = true, .type_b = ConfigGet().control_type_b};
    ComMenuSePlay(MENU_SOUND_CONFIRM);
}

bool ControllerLayoutOpen() {
    return g_layout.open;
}

void ControllerLayoutToggle() {
    g_layout.type_b = !g_layout.type_b;
    ComMenuSePlay(MENU_SOUND_CURSOR);
}

void EndControllerLayout() {
    g_layout.open = false;
    ComMenuSePlay(MENU_SOUND_REFUSE);
}

void ForgetControllerLayout() {
    g_layout.open = false;
}

void ControllerLayoutClick(float x, float y) {
    if (x >= kExitX - 4 && x < g_layout.back_right + 4 && y >= kBackY - 2 && y < kBackY + 18) {
        EndControllerLayout();
    } else if (x >= g_layout.name_left && x < g_layout.name_right && y >= kNameY - 4 && y < kNameY + 20) {
        ControllerLayoutToggle();
    }
}

void ControllerLayoutNameBox(int &left, int &right, int &top, int &bottom) {
    left = g_layout.name_left;
    right = g_layout.name_right;
    top = kNameY - 1;
    bottom = kNameY + 21;
}

void ControllerLayoutUseFolder(const std::filesystem::path &folder) {
    g_folder = folder;
    g_index.reset();
}

void DrawControllerLayout(int alpha) {
    Texts             &texts = GetTexts();
    ControllerDiagram &diagram = *texts.diagram;
    diagram.lines.clear();
    diagram.symbols.clear();
    diagram.picture = {};

    texts.layout_title.Draw((L1X() + R1X() + texts.r1.GetWidth()) / 2, kTabY, alpha);
    Text &name = texts.layout_name;
    name.SetText(LocalizeText(g_layout.type_b ? "options.input.controls.choice.1" : "options.input.controls.choice.0",
                              g_layout.type_b ? "Type B" : "Type A"));
    const int name_left = 360 - name.GetWidth() / 2;
    name.Draw(360, kNameY, alpha);
    texts.row_left.SetColor(ui::ColorWhite);
    texts.row_right.SetColor(ui::ColorWhite);
    texts.row_left.Draw(name_left - 12 - texts.row_left.GetWidth(), kNameY, alpha);
    texts.row_right.Draw(name_left + name.GetWidth() + 12, kNameY, alpha);
    texts.back.Draw(kExitX, kBackY, alpha);
    g_layout.name_left = name_left - 12 - texts.row_left.GetWidth() - 8;
    g_layout.name_right = name_left + name.GetWidth() + 12 + texts.row_right.GetWidth() + 8;
    g_layout.back_right = kExitX + texts.back.GetWidth();

    const std::string              style = glyphs::CurrentStyle();
    const std::string              family = LayoutFamily(style.empty() ? "ps3" : style);
    const std::span<const Callout> callouts = LayoutCallouts(g_layout.type_b);
    const float                    rows = draw2d::RowScale();
    std::string                    why;
    const Index                   &index = Controllers();
    if (!index.line.empty()) {
        diagram.line = ui::node::LangPicture(std::string(kFolder) + index.line, why);
    }
    const auto symbol_at = [&](Button button, int x, int y_middle) {
        glyphs::Image image;
        if (Symbol(button, style, image)) {
            const int top = static_cast<int>(std::lround(static_cast<float>(y_middle - kSymbol / 2) * rows));
            diagram.symbols.push_back({image, game::CRect_i_(x, top, kSymbol, static_cast<int>(std::lround(kSymbol * rows)))});
        }
    };

    std::size_t label = 0;
    const auto  next_label = [&]() -> Text  *{ return label < texts.layout_labels.size() ? &texts.layout_labels[label++] : nullptr; };

    if (family.empty()) {
        // The keyboard's: no pad to point at, so each key and what it does in two columns.
        texts.layout_note.SetText(g_layout.type_b ? LocalizeText("options.controller_layout.flick", kFlickText)
                                                  : LocalizeText("options.controller_layout.turn", kTurnText));
        texts.layout_note.Draw(360, kNoteY, alpha);
        const int per_column = static_cast<int>((callouts.size() + 1) / 2);
        for (std::size_t i = 0; i < callouts.size(); ++i) {
            const int column = static_cast<int>(i) / per_column;
            const int x = column == 0 ? 168 : 388;
            const int middle = kTop + 6 + (static_cast<int>(i) % per_column) * 24;
            symbol_at(callouts[i].button, x, middle);
            if (Text *text = next_label()) {
                text->SetText(Label(callouts[i]));
                text->SetAlignment(ui::Alignment::Left);
                text->Draw(x + kSymbol + 14, middle - kLabelHeight / 2, alpha);
            }
        }
    } else {
        const Family &pad = index.families.at(family);
        diagram.picture = ui::node::LangPicture(std::string(kFolder) + pad.picture, why);
        diagram.dest = {kPictureX, kPictureY, kPictureWidth, kPictureHeight};

        // Each side's buttons top to bottom, each label level with its button where it can be, pushed apart where they'd meet.
        struct Placed {
            const Callout *callout;
            float          x, y; // the button on the screen
            int            middle;
        };

        for (const bool right : {false, true}) {
            std::vector<Placed> side;
            for (const Callout &callout : callouts) {
                float u = 0.0f;
                float v = 0.0f;
                if (!LayoutAnchor(family, callout.anchor, u, v) || (u >= 0.5f) != right) {
                    continue;
                }
                side.push_back({&callout, kPictureX + u * kPictureWidth, kPictureY + v * kPictureHeight, 0});
            }
            std::ranges::stable_sort(side, {}, &Placed::y);
            int last = kTop - kGap;
            for (Placed &placed : side) {
                placed.middle = std::max(static_cast<int>(std::lround(placed.y)), last + kGap);
                last = placed.middle;
            }
            if (!side.empty() && side.back().middle > kBottom) {
                const int over = side.back().middle - kBottom;
                for (Placed &placed : side) {
                    placed.middle -= over;
                }
            }
            for (const Placed &placed : side) {
                const float middle = static_cast<float>(placed.middle);
                const int   symbol_x = right ? kRightSymbol : kLeftSymbol;
                symbol_at(placed.callout->button, symbol_x, placed.middle);
                if (Text *text = next_label()) {
                    text->SetText(Label(*placed.callout));
                    text->SetAlignment(right ? ui::Alignment::Left : ui::Alignment::Right);
                    text->Draw(right ? symbol_x + kSymbol + 4 : symbol_x - 4, placed.middle - kLabelHeight / 2, alpha);
                }
                // Out level from the symbol, then at 45 degrees into the button (straight, where it's level with it).
                const float start = right ? static_cast<float>(symbol_x - 2) : static_cast<float>(symbol_x + kSymbol + 2);
                const float rise = std::abs(placed.y - middle);
                float       bend = right ? placed.x + rise : placed.x - rise;
                bend = right ? std::min(bend, start) : std::max(bend, start);
                diagram.lines.push_back({
                    {start, middle},
                    {bend,  middle}
                });
                diagram.lines.push_back({
                    {bend,     middle  },
                    {placed.x, placed.y}
                });
            }
        }
        // What a label can't say: Type B's flick, Type A's L1 and R1 turning the camera when not locked on.
        texts.layout_note.SetText(g_layout.type_b ? LocalizeText("options.controller_layout.flick", kFlickText)
                                                  : LocalizeText("options.controller_layout.turn", kTurnText));
        texts.layout_note.Draw(360, kNoteY, alpha);
    }
    diagram.visible = alpha > 0;
    diagram.modulate.a = static_cast<float>(alpha) / 128.0f;
}

void ControllerDiagram::Draw(ui::node::Canvas &canvas, const ui::node::Color &modulate) const {
    if (picture) {
        canvas.DrawTexture(picture, dest, {0.0f, 0.0f, picture.size.x, picture.size.y}, modulate);
    }
    if (line) {
        // Each line a thin quad of the white picture's middle, a darker one under it so it reads on the parchment and the stone alike.
        constexpr float                   kWidth = 0.6f;
        const ui::node::Color             light = ui::node::Color{0.94f, 0.88f, 0.70f, 1.0f} * modulate;
        const ui::node::Color             dark = ui::node::Color{0.05f, 0.06f, 0.14f, 0.8f} * modulate;
        std::vector<ui::node::QuadVertex> quads;
        for (const bool shadow : {true, false}) {
            const float offset = shadow ? 0.9f : 0.0f;
            const auto &colour = shadow ? dark : light;
            for (const Segment &segment : lines) {
                const float dx = segment.to.x - segment.from.x;
                const float dy = segment.to.y - segment.from.y;
                const float length = std::hypot(dx, dy);
                if (length < 0.01f) {
                    continue;
                }
                const float          nx = -dy / length * kWidth;
                const float          ny = dx / length * kWidth;
                const ui::node::Vec2 a{segment.from.x + offset, segment.from.y + offset};
                const ui::node::Vec2 b{segment.to.x + offset, segment.to.y + offset};
                quads.push_back({
                    {a.x + nx, a.y + ny},
                    {1.0f,     1.0f    },
                    colour
                });
                quads.push_back({
                    {b.x + nx, b.y + ny},
                    {3.0f,     1.0f    },
                    colour
                });
                quads.push_back({
                    {b.x - nx, b.y - ny},
                    {3.0f,     3.0f    },
                    colour
                });
                quads.push_back({
                    {a.x - nx, a.y - ny},
                    {1.0f,     3.0f    },
                    colour
                });
            }
        }
        canvas.DrawQuads(line, quads);
    }
    const int alpha = static_cast<int>(std::lround(std::clamp(modulate.a, 0.0f, 1.0f) * 128.0f));
    for (const Symbol &symbol : symbols) {
        std::vector<render::Vertex2D> quads;
        text::GlyphImageQuads(symbol.image, symbol.slot, alpha, 0.0f, quads);
        canvas.DrawQuads(ui::node::OwnPicture(symbol.image.binding, {}), ui::node::LaidQuadVertices(quads));
    }
}

} // namespace dc::options
