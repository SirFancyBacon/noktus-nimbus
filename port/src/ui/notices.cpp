#include "ui/notices.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "clsmes.hpp"
#include "dialog/framework.hpp"
#include "mglib.hpp"
#include "snd.hpp"
#include "text/gametext.hpp"
#include "texture.hpp"

namespace dc::ui::notices {

using namespace dc::game;
using dc::text::GameTextFile;
using dc::text::GameTextKeepRandom;

namespace {

// The texture block the game's message windows draw their frame from (DngMes1, the system message).
constexpr int kWindowBlock = 26;
// How wide a notice is wrapped, in the game's message font, and how many rows each window gives it: the dungeon's message window
// as its own three-row hints run, the system message's as wide as its line.
constexpr float kDungeonWidth = 250.0f;
constexpr float kTownWidth = 360.0f;
constexpr int   kRows = 3;

// One of the game's windows, a notice's: retail's window code (ClsMes), set up as the game sets up that window, with its own message
// file and texture buffer, so the game's own window is never touched.
struct Window {
    std::unique_ptr<ClsMes>                mes;
    std::unique_ptr<std::array<u8, 65536>> buffer = std::make_unique<std::array<u8, 65536>>();
    GameTextFile                           file;
    float                                  width = 0.0f; // How wide its notices are wrapped.
    std::string                            source;       // The notice the window was last made for.
    int                                    making = 0;

    // Makes the window for a notice where it changed, laid out once, and goes on making it while the game's code says it isn't done.
    void Show(const std::string &text) {
        if (text != source) {
            source = text;
            file.Set(0, Layout(text, width, kRows));
            mes->SetBuff(file.Data());
            mes->mes_made = -1;
            making = 1;
        }
        if (making != 0) {
            // A pack's notice is no text of the game's: laying it out mustn't move the game's random stream (drops, monsters, replays).
            const GameTextKeepRandom keep;
            making = mes->MakeMesWin(0);
        }
    }
};

// The dungeon's message window, as GameInit sets up DngMes1.
Window &DungeonWindow() {
    static Window window = [] {
        Window made;
        made.mes = std::make_unique<ClsMes>();
        ClsMes &mes = *made.mes;
        mes.Preset(MES_PRESET_SYSTEM);
        mes.page_arrow = false;
        mes.centre_rows = true;
        mes.tex_block = kWindowBlock;
        mes.stay_frame = true;
        mes.columns = 15;
        mes.rows = kRows;
        mes.char_width = 11;
        mes.char_height = 22;
        mes.style = MES_EDGE_NONE;
        mes.tex_buff = made.buffer->data();
        made.width = kDungeonWidth;
        return made;
    }();
    return window;
}

// The system message window, as InitSystemMes sets it up, with rows for a notice's three.
Window &TownWindow() {
    static Window window = [] {
        Window made;
        made.mes = std::make_unique<ClsMes>();
        ClsMes &mes = *made.mes;
        mes.Preset(MES_PRESET_SYSTEM);
        mes.fukidashi = false;
        mes.stay_frame = true;
        mes.text_rate = 0;
        mes.text_rate_set = 0;
        mes.page_arrow = false;
        mes.fade_speed = 1.0f;
        mes.columns = 26;
        mes.rows = kRows;
        // The system message is one row; a notice's three are spaced as the dungeon's three-row window spaces its own.
        mes.char_height = 22;
        mes.centre_rows = false;
        mes.style = MES_EDGE_BLACK;
        mes.tex_buff = made.buffer->data();
        mes.tex_block = kWindowBlock;
        made.width = kTownWidth;
        return made;
    }();
    return window;
}

} // namespace

Queue::Queued Queue::Push(std::string text, int frames) {
    frames = std::max(frames, kLeastShown);
    const auto same = std::ranges::find(held, text, &Notice::text);
    if (same != held.end()) {
        // One waiting takes the new time; the one showing keeps its own, so a text queued again and again can't hold the window.
        if (same != held.begin() || same->left == same->frames) {
            same->frames = frames;
            same->left = frames;
        }
        return Queued::Replaced;
    }
    if (held.size() >= kMostHeld) {
        return Queued::Full;
    }
    held.push_back({.text = std::move(text), .frames = frames, .left = frames});
    return Queued::Added;
}

const Notice *Queue::Tick(bool shown) {
    if (!held.empty() && held.front().left <= 0) {
        held.pop_front();
    }
    if (held.empty() || !shown) {
        return nullptr;
    }
    held.front().left--;
    return &held.front();
}

Queue &Notices() {
    static Queue queue;
    return queue;
}

namespace {

// The bytes of the last whole character of text, 0 for none: its lead byte and whatever continues it.
std::size_t LastCharacter(std::string_view text) {
    std::size_t size = text.empty() ? 0 : 1;
    while (size < text.size() && (static_cast<unsigned char>(text[text.size() - size]) & 0xC0) == 0x80) {
        size++;
    }
    return size;
}

// The bytes of the character starting at at: its lead byte and whatever continues it.
std::size_t NextCharacter(std::string_view text, std::size_t at) {
    std::size_t size = 1;
    while (at + size < text.size() && (static_cast<unsigned char>(text[at + size]) & 0xC0) == 0x80) {
        size++;
    }
    return size;
}

// Lines wider than width broken between characters, as a word longer than the window must be.
std::vector<std::string> BreakWide(std::vector<std::string> lines, float width) {
    std::vector<std::string> out;
    for (std::string &line : lines) {
        while (dialog::MeasureMarkupLineWidth(line) > width) {
            // The head grown a character at a time while it fits: a row's worth of measuring, not the whole line's.
            std::size_t head = 0;
            while (head < line.size()) {
                const std::size_t next = head + NextCharacter(line, head);
                if (dialog::MeasureMarkupLineWidth(std::string_view(line).substr(0, next)) > width) {
                    break;
                }
                head = next;
            }
            if (head == 0 || head >= line.size()) {
                break; // one character wider than the row, which can only stand as it is
            }
            out.push_back(line.substr(0, head));
            line.erase(0, head);
        }
        out.push_back(std::move(line));
    }
    return out;
}

} // namespace

std::string Layout(std::string_view text, float width, int rows) {
    std::vector<std::string> lines = BreakWide(dialog::BuildWrappedSlice(text, width).wrapped_markup_lines, width);
    const bool               longer = std::cmp_greater(lines.size(), rows);
    lines.resize(std::min(lines.size(), static_cast<std::size_t>(std::max(rows, 1))));
    if (longer) {
        std::string &last = lines.back();
        while (!last.empty() && dialog::MeasureMarkupLineWidth(last + "...") > width) {
            last.resize(last.size() - LastCharacter(last));
        }
        while (!last.empty() && last.back() == ' ') {
            last.pop_back();
        }
        last += "...";
    }
    std::string out;
    for (std::size_t at = 0; at < lines.size(); at++) {
        out += at == 0 ? "" : "\n";
        out += lines[at];
    }
    return out;
}

void DrawDungeon(bool free) {
    const Notice *notice = Notices().Tick(free);
    if (notice == nullptr) {
        return;
    }
    Window &window = DungeonWindow();
    window.Show(notice->text);
    setbilinear(0);
    TexManager.ReloadTexture(Vif1Packet, kWindowBlock);
    // Where the dungeon puts its own message (DunMainDraw).
    window.mes->text_x = 0x136;
    window.mes->text_y = 0x154;
    window.mes->auto_pos = MES_POS_BOTTOM_RIGHT;
    window.mes->DrawMesWin();
}

void DrawTown(bool free) {
    const Notice *notice = Notices().Tick(free);
    if (notice == nullptr) {
        return;
    }
    Window &window = TownWindow();
    window.Show(notice->text);
    window.mes->Step();
    setbilinear(0);
    TexManager.ReloadTexture(Vif1Packet, kWindowBlock);
    // Where the system message is drawn (SystemMesDraw): at the bottom, which centres it.
    window.mes->text_y = 345;
    window.mes->auto_pos = MES_POS_BOTTOM;
    window.mes->DrawMesWin();
}

} // namespace dc::ui::notices
