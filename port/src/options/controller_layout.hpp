#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rect.hpp"
#include "text/glyphs.hpp"
#include "ui/node/control.hpp"
#include "ui/node/types.hpp"

// The Options' Controller Layout screen (Controls, Controller Layout): a picture of the pad the button symbols name (input.glyph_device:
// the one last used, or the one forced), a line from each of its buttons to what it does in the field under a button layout (Type A or
// Type B, input/controls), each with the pad's own symbol; the keyboard's keys as a list. Left and right show the other layout; Circle or
// Cross closes it. Opened as Calibrate HDR is, inside the Options screen (options/screen.cpp's state, draw.cpp's branch).

namespace dc::options {

/** One button's line: its symbol, where it is on the picture (controllers.json's name), and what it does (a string key, its English). */
struct Callout {
    glyphs::Button   button;
    std::string_view anchor;
    std::string_view key;
    std::string_view english;
};

/** The field's buttons and what each does, under Type A or Type B. */
std::span<const Callout> LayoutCallouts(bool type_b);

/** The picture (controllers.json's family) a button symbols' style shows: empty for the keyboard's, or a style it doesn't know. */
std::string LayoutFamily(std::string_view style);

/** Where an anchor is on a family's picture, from 0 to 1 across and down; false where controllers.json has no such button. */
bool LayoutAnchor(std::string_view family, std::string_view anchor, float &x, float &y);

/** The screen's own strings (its title, help and every callout's), for the language files. */
std::vector<std::pair<std::string, std::string>> ControllerLayoutStrings();

/** Opens the screen (the Controls page's Controller Layout row). */
void BeginControllerLayout();

/** Whether it's open. */
bool ControllerLayoutOpen();

/** Shows the other layout (left, right). */
void ControllerLayoutToggle();

/** A left click at (x, y) in the frame's 2D space: on Back it closes the screen, on the layout's name or its arrows it shows the other. */
void ControllerLayoutClick(float x, float y);

/** The layout's name and its arrows, as the screen last drew them: where the selection's brackets and hand go. */
void ControllerLayoutNameBox(int &left, int &right, int &top, int &bottom);

/** For tests: reads the pictures' index from this folder rather than lang/ (LocalizeFindFile), and forgets the one read. */
void ControllerLayoutUseFolder(const std::filesystem::path &folder);

/** Closes it (Circle, Cross, a right click). */
void EndControllerLayout();

/** Closes it quietly, as the Options screen closes. */
void ForgetControllerLayout();

/** Draws it, in the help window's place in the tree's order (draw.cpp). */
void DrawControllerLayout(int alpha);

/** Its help window's message. */
std::string ControllerLayoutHelp();

/** The picture and the lines, under the screen's labels; the symbols over the lines. */
class ControllerDiagram final : public ui::node::Control {
public:
    ControllerDiagram() { mouse_filter = ui::node::MouseFilter::Ignore; }

    struct Symbol {
        glyphs::Image  image;
        game::CRect_i_ slot;
    };

    /** A line from one point to another, in the frame's 2D space. */
    struct Segment {
        ui::node::Vec2 from;
        ui::node::Vec2 to;
    };

    ui::node::TextureRef picture{}; /**< The pad (none for the keyboard's list). */
    ui::node::Rect2      dest{};
    ui::node::TextureRef line{}; /**< The white the lines are drawn with. */
    std::vector<Segment> lines;
    std::vector<Symbol>  symbols;

protected:
    void Draw(ui::node::Canvas &canvas, const ui::node::Color &modulate) const override;
};

} // namespace dc::options
