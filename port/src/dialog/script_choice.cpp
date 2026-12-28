#include "dialog/script_choice.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "clsmes.hpp"
#include "dataread.hpp"
#include "dialog/framework.hpp"
#include "dialog/window_text.hpp"
#include "gamepad.hpp"
#include "gameutil.hpp"
#include "memcard.hpp"
#include "menu_draw.hpp"
#include "mglib.hpp"
#include "platform/input.hpp"
#include "script/bridges.hpp"
#include "snd.hpp"
#include "text/gametext.hpp"
#include "texture.hpp"
#include "ui/menu_pointer.hpp"

namespace dc::dialog::script_choice {

using namespace dc::game;
using dc::text::GameTextFile;
using dc::text::GameTextKeepRandom;

namespace {

// The texture block the game's message windows draw their frame and letters from.
constexpr int kWindowBlock = 26;
// The help window, where the menus put theirs (DrawHelpWindow's place), wider for an option's lines; its text inset and the room it wraps
// to, and the rows it shows at most.
constexpr int   kHelpX = 272;
constexpr int   kHelpBottom = 469;  // the frame's bottom, its 44-pixel border in: where retail's help window (DrawHelpWindow's) ends
constexpr float kHelpUnits = 20.0f; // MenuHelpWinDraw's width, in its 16-pixel units
constexpr int   kHelpTextX = 22;
constexpr int   kHelpTextY = 12;
constexpr float kHelpWidth = 16.0f * kHelpUnits - 2.0f * kHelpTextX;
constexpr int   kHelpRows = 8;
constexpr int   kHelpRowHeight = 20;

// One of the game's windows, the question's own (retail's window code, set up as the game sets up the one it stands for), with its own
// message file and texture buffer, so the game's own windows are never touched.
struct Window {
    std::unique_ptr<ClsMes>                mes = std::make_unique<ClsMes>();
    std::unique_ptr<std::array<u8, 65536>> buffer = std::make_unique<std::array<u8, 65536>>();
    GameTextFile                           file;
    std::string                            source;
    int                                    making = 0;

    // Makes the window for a text where it changed, and goes on making it while the game's code says it isn't done.
    void Show(const std::string &text) {
        if (text != source) {
            source = text;
            file.Set(0, text);
            mes->SetBuff(file.Data());
            mes->mes_made = -1;
            making = 1;
        }
        if (making != 0) {
            // A pack's text is no text of the game's: laying it out mustn't move the game's random stream.
            const GameTextKeepRandom keep;
            making = mes->MakeMesWin(0);
        }
    }

    void Forget() {
        source.clear();
        making = 0;
        mes->mes_made = -1;
    }
};

enum class Place : std::uint8_t {
    Walk,
    Dungeon
};

struct State {
    std::optional<Request> request;
    std::optional<Request> next;           /**< One asked for after the one showing was taken back, before its host ended it: up after it. */
    bool                   paused = false; /**< Showing in a walk the game has left for a while (a menu): neither drawn nor read. */
    bool                   showing = false;
    bool                   taken = false; /**< Taken back by its pack: ends with no event. */
    int                    picked = -1;
    Place                  place = Place::Walk;
    CCharacter            *player = nullptr;
    int                    help_for = -1; /**< The option the help window was made for. */
    int                    first_row = 0; /**< The window's row the options start on, and how many show, as last drawn. */
    int                    choice_rows = 0;
    ui::MenuPointer        pointer; /**< The mouse, while it's up. */
};

State &Held() {
    static State state;
    return state;
}

// The talk window as EdInitMesParam sets EditMes1 up, for a town's or an interior's question: its paper bubble, here with no tail, over
// the player as retail's choice prompts are.
Window &WalkWindow() {
    static Window window = [] {
        Window  made;
        ClsMes &mes = *made.mes;
        mes.columns = 21;
        mes.rows = 4;
        mes.text_rate = 0.0f; // choices show whole, as retail's prompt does
        mes.text_rate_set = 0.0f;
        mes.tex_block = kWindowBlock;
        mes.style = MES_EDGE_NONE;
        mes.centre_rows = true;
        mes.fade_speed = 0.1f;
        mes.page_arrow = true;
        mes.tail_on = false;
        mes.tex_buff = made.buffer->data();
        return made;
    }();
    return window;
}

// A dungeon event's window, as GameInit sets up BtEventMes0, for a dungeon's question: in the middle, clear of the help window.
Window &DungeonWindow() {
    static Window window = [] {
        Window  made;
        ClsMes &mes = *made.mes;
        mes.char_width = 12;
        mes.char_height = 20;
        mes.columns = 21;
        mes.rows = 4;
        mes.text_rate = 0.0f;
        mes.text_rate_set = 0.0f;
        mes.tex_block = kWindowBlock;
        mes.style = MES_EDGE_NONE;
        mes.centre_rows = true;
        mes.fade_speed = 0.1f;
        mes.page_arrow = true;
        mes.tail_on = false;
        mes.auto_pos = MES_POS_CENTRE;
        mes.tex_buff = made.buffer->data();
        return made;
    }();
    return window;
}

// The help window's text, as the menus' help message is lettered: white with its black edge.
Window &HelpWindow() {
    static Window window = [] {
        Window  made;
        ClsMes &mes = *made.mes;
        mes.Preset(MES_PRESET_SYSTEM);
        mes.stay_frame = false;
        mes.columns = 26;
        mes.rows = kHelpRows;
        mes.char_height = kHelpRowHeight;
        mes.centre_rows = false;
        mes.fade_speed = 1.0f;
        mes.tex_block = kWindowBlock;
        mes.tex_buff = made.buffer->data();
        return made;
    }();
    return window;
}

Window &QuestionWindow() { return Held().place == Place::Dungeon ? DungeonWindow() : WalkWindow(); }

std::string_view ToneTag(Tone tone) {
    switch (tone) {
        case Tone::Good:
            return "green";
        case Tone::Bad:
            return "yellow";
        case Tone::Dim:
            return "grey";
        case Tone::Gold:
            return "gold";
        case Tone::Plain:
            break;
    }
    return {};
}

// An option's help: its subtitle, then its lines in their tones, each wrapped to the window, as many rows as it shows (the last cut with
// "..." where there are more).
std::string HelpText(const Option &option) {
    std::vector<std::string> rows;
    const auto               add = [&](const std::string &text, Tone tone) {
        const std::string_view tag = ToneTag(tone);
        for (const std::string &line : BuildWrappedSlice(text, kHelpWidth).wrapped_markup_lines) {
            rows.push_back(tag.empty() ? line : std::format("{{{}}}{}{{/color}}", tag, line));
        }
    };
    if (!option.subtitle.empty()) {
        add(option.subtitle, Tone::Plain);
    }
    for (const Line &line : option.lines) {
        add(line.text, line.tone);
    }
    if (rows.size() > static_cast<std::size_t>(kHelpRows)) {
        rows.resize(kHelpRows);
        rows.back() = "...";
    }
    std::string text;
    for (const std::string &row : rows) {
        text += text.empty() ? row : "\n" + row;
    }
    return text;
}

// Opens the question in the dialog framework: its title (and subtitle) over the options, the hand on the one it starts on.
bool Begin(Place place, CCharacter *player) {
    State &state = Held();
    if (!state.request || state.showing || IsSessionActive()) {
        return false;
    }
    std::vector<ChoiceItem> choices;
    for (std::size_t i = 0; i < state.request->options.size(); i++) {
        ChoiceItem item;
        item.id = std::to_string(i);
        item.fallback_label = state.request->options[i].title;
        item.on_select = [i](ISessionController &session) {
            Held().picked = static_cast<int>(i);
            session.Close();
        };
        choices.push_back(std::move(item));
    }
    // As wide as a villager's conversation is let run, and the six options in view.
    LayoutConfig layout = GetLayoutConfig();
    layout.max_inner_width = 380.0f;
    layout.max_visible_choices = static_cast<int32_t>(kMostOptions);
    SetLayoutConfig(layout);
    std::string prompt = state.request->title;
    if (!state.request->subtitle.empty()) {
        prompt += "\n" + state.request->subtitle;
    }
    // The window's ten rows (ClsMes's), measured now the font is there for certain: a subtitle that would take them is left out (the
    // title, 64 bytes at most, and six options always fit).
    if (BuildWrappedSlice(prompt, layout.max_inner_width).wrapped_markup_lines.size() + state.request->options.size() > 10) {
        prompt = state.request->title;
    }
    if (!OpenQuestion(NpcContext{}, prompt, std::move(choices))) {
        return false;
    }
    for (int i = 0; i < state.request->cursor; i++) {
        InputMoveDown();
    }
    state.showing = true;
    state.taken = false;
    state.picked = -1;
    state.place = place;
    state.player = player;
    state.help_for = -1;
    QuestionWindow().Forget();
    HelpWindow().Forget();
    return true;
}

// The question's end: the window's choice rows given back, game.ui.choice_made said (unless its pack took it back), the request gone.
void Finish() {
    State &state = Held();
    if (IsSessionActive()) {
        ForceCloseSession();
    }
    TakeSessionEnd();
    ClsMesSetChoiceRows(nullptr, 0);
    ClsMesSetChoiceScroll(false, false);
    QuestionWindow().Forget();
    HelpWindow().Forget();
    if (!state.taken && state.request) {
        script::PostChoiceMade(state.request->id, state.picked >= 0 ? state.picked + 1 : 0, state.picked < 0, state.request->pack);
    }
    state.request = std::exchange(state.next, std::nullopt);
    state.showing = false;
    state.taken = false;
    state.paused = false;
    state.player = nullptr;
}

// One tick of the question showing: the pad as a villager's choice prompt reads it (Up and Down move, Cross takes, Circle backs out where
// the pack lets it); false once it has ended.
bool Step() {
    State &state = Held();
    if (!state.showing) {
        return false;
    }
    if (state.taken || !IsSessionActive()) {
        Finish();
        return false;
    }
    QuestionWindow().mes->Step();
    if (GamePad.Down(PAD_UP) != 0 && InputMoveUp()) {
        ComMenuSePlay(MENU_SOUND_CURSOR);
    }
    if (GamePad.Down(PAD_DOWN) != 0 && InputMoveDown()) {
        ComMenuSePlay(MENU_SOUND_CURSOR);
    }
    if (GamePad.Down(PAD_CROSS) != 0) {
        if (InputConfirm()) {
            ComMenuSePlay(MENU_SOUND_CONFIRM);
        }
    } else if (GamePad.Down(PAD_CIRCLE) != 0) {
        if (state.request->cancel && InputCancel()) {
            ComMenuSePlay(MENU_SOUND_REFUSE);
        } else if (!state.request->cancel) {
            ComMenuSePlay(MENU_SOUND_REFUSE);
        }
    }
    if (!IsSessionActive()) {
        Finish();
        return false;
    }
    return true;
}

} // namespace

bool Open(Request request) {
    State &state = Held();
    request.cursor = std::clamp(request.cursor, 0, static_cast<int>(request.options.size()) - 1);
    if (!state.request) {
        state.request = std::move(request);
        return true;
    }
    // The one showing taken back and not yet ended: this one follows it.
    if (state.taken && !state.next) {
        state.next = std::move(request);
        return true;
    }
    return false;
}

bool Close(std::string_view pack) {
    State &state = Held();
    // The one following a question taken back, before that one has ended.
    if (state.taken) {
        if (!state.next || state.next->pack != pack) {
            return false;
        }
        state.next.reset();
        return true;
    }
    if (!state.request || state.request->pack != pack) {
        return false;
    }
    if (state.showing) {
        // Ended by its host at its next tick, play going on there.
        state.taken = true;
        ForceCloseSession();
    } else {
        state.request.reset();
    }
    return true;
}

const Request *Current() {
    const State &state = Held();
    if (state.taken) {
        return state.next ? &*state.next : nullptr;
    }
    return state.request ? &*state.request : nullptr;
}

bool Showing() { return Held().showing; }

void StepWalk(CCharacter *player, bool free, bool walking) {
    State &state = Held();
    if (!state.showing) {
        if (!free || !Begin(Place::Walk, player)) {
            return;
        }
        // The play time waits, as it does for the return menu, and the town's clock while it Showing() (editloop.cpp). Not read on the
        // tick it opens: a press made before it was seen isn't taken for an answer.
        PlayTimeCountFlag(0);
        GamePad.MenuModeOn(0x78);
        return;
    }
    // The game left the walk for a while (the return menu): the question waits for it, unseen and unread.
    state.paused = !walking;
    if (state.paused && !state.taken) {
        return;
    }
    GamePad.MenuModeOn(0x78);
    if (!Step()) {
        GamePad.AutoRepeatOff();
        GamePad.MenuModeOff();
        PlayTimeCountFlag(1);
    }
}

bool BeginDungeon() {
    if (!Begin(Place::Dungeon, nullptr)) {
        return false;
    }
    GamePad.MenuModeOn(0x78);
    return true;
}

bool StepDungeon() {
    if (Step()) {
        return true;
    }
    GamePad.AutoRepeatOff();
    GamePad.MenuModeOff();
    return false;
}

void Draw() {
    State            &state = Held();
    const ActiveView *view = state.showing && !state.taken && !state.paused ? GetActiveView() : nullptr;
    if (view == nullptr) {
        return;
    }
    setbilinear(0);
    TexManager.ReloadTexture(GetVif1Packet(), kWindowBlock);

    // The question: its rows marked as the window's choices, the hand on the one chosen.
    Window &window = QuestionWindow();
    ClsMes &mes = *window.mes;
    int     first_row = 0;
    int     cursor_row = -1;
    window.Show(WindowText(*view, first_row, cursor_row));
    if (state.place == Place::Walk && state.player != nullptr) {
        int position[4];
        mes.auto_pos = MES_POS_AUTO;
        mes.AutoSetSub(state.player, state.player, position);
        mes.AutoSet(position);
    } else {
        int position[4] = {320, 224, 320, 224};
        mes.AutoSet(position);
    }
    mes.cursor_row = cursor_row;
    const int total = static_cast<int>(view->choices.size());
    const int shown = std::min(total - view->choice_scroll_offset, std::max(0, view->layout.visible_choice_count));
    state.first_row = first_row;
    state.choice_rows = cursor_row >= 0 ? shown : 0;
    ClsMesSetChoiceRows(cursor_row >= 0 ? &mes : nullptr, first_row);
    ClsMesSetChoiceScroll(cursor_row >= 0 && view->choice_scroll_offset > 0, cursor_row >= 0 && view->choice_scroll_offset + shown < total);
    mes.DrawMesWin();
    ClsMesSetChoiceRows(nullptr, 0);
    ClsMesSetChoiceScroll(false, false);

    // The help of the option the hand is on, where it has any.
    const int chosen = view->selected_choice;
    if (chosen < 0 || chosen >= static_cast<int>(state.request->options.size())) {
        return;
    }
    const std::string help = HelpText(state.request->options[static_cast<std::size_t>(chosen)]);
    if (help.empty()) {
        return;
    }
    Window &helper = HelpWindow();
    helper.Show(help);
    const int rows = static_cast<int>(std::ranges::count(help, '\n')) + 1;
    // MenuHelpWinDraw's height is in 22-pixel units (AddMenuHelpWin), its frame 44 pixels more; its width 16-pixel units and 48 more.
    const float units = (static_cast<float>(rows * kHelpRowHeight + 2 * kHelpTextY)) / 22.0f;
    const int   top = kHelpBottom - static_cast<int>(units * 22.0f) - 44;
    MenuHelpWinDraw(kHelpX, top, kHelpUnits, units, 0x80);
    TexManager.ReloadTexture(GetVif1Packet(), kWindowBlock);
    DrawMenuClsMes(helper.mes.get(), kHelpX + kHelpTextX, top + kHelpTextY);
}

namespace {

// Where DrawMesWin puts the text's left edge: a narrow bubble centres it (as npc.cpp's TextLeft).
int TextLeft(const ClsMes &mes) {
    int left = mes.text_x;
    if (mes.fukidashi != 0 && mes.text_columns < 4) {
        left += (4 - mes.text_columns) * mes.char_width >> 1;
    }
    return left;
}

// The option in view under a point, from 0; -1 for none (as npc.cpp's ChoiceAt).
int OptionAt(float x, float y) {
    const State  &state = Held();
    const ClsMes &mes = *QuestionWindow().mes;
    if (state.choice_rows <= 0 || mes.char_height <= 0) {
        return -1;
    }
    const auto left = static_cast<float>(TextLeft(mes) - 0xC - mes.char_width * 2);
    const auto right = static_cast<float>(TextLeft(mes) + mes.text_width + mes.char_width);
    const auto top = static_cast<float>(mes.text_y - 3);
    if (x < left || x >= right || y < top) {
        return -1;
    }
    const int row = static_cast<int>((y - top) / static_cast<float>(mes.char_height)) - state.first_row;
    return row >= 0 && row < state.choice_rows ? row : -1;
}

} // namespace

bool MouseOpen() { return Held().showing && !Held().paused && IsSessionActive(); }

void MouseUpdate() {
    State           &state = Held();
    ui::MenuPointer &pointer = state.pointer;
    if (!pointer.IsOpen()) {
        // What is held as the question opens acts only once let go.
        pointer.Open();
    }
    ui::MenuPointerShow(&pointer);
    const ClsMes             &mes = *QuestionWindow().mes;
    const auto                hand_x = static_cast<float>(TextLeft(mes) - 0xC - mes.char_width * 2);
    const auto                hand_y = static_cast<float>(mes.text_y + mes.cursor_y - 4);
    const ui::MenuPointerTake take = pointer.Take(hand_x, hand_y);
    if (!take.pointing) {
        return;
    }
    const int option = OptionAt(pointer.x, pointer.y);
    if (option >= 0 && take.moved && InputHoverChoice(option)) {
        ComMenuSePlay(MENU_SOUND_CURSOR);
    }
    // A click is the pad's press, so the question's step does the rest: the left button takes the option it's on, the right one backs out,
    // the wheel moves the hand.
    int pressed = 0;
    if ((take.clicked & 1) != 0 && option >= 0) {
        pressed |= kInputCross;
    } else if ((take.clicked & 2) != 0) {
        pressed |= kInputCircle;
    }
    if (take.wheel > 0.0f) {
        pressed |= kInputUp;
    } else if (take.wheel < 0.0f) {
        pressed |= kInputDown;
    }
    ui::MenuPointerPress(pressed);
}

void MouseRelease() { Held().pointer.Close(); }

void RemovePack(std::string_view pack) { Close(pack); }

void Clear() {
    State &state = Held();
    if (state.showing) {
        if (IsSessionActive()) {
            ForceCloseSession();
            TakeSessionEnd();
        }
        ClsMesSetChoiceRows(nullptr, 0);
        // A town's hold let go (a dungeon's task ends itself, its question gone).
        if (state.place == Place::Walk) {
            GamePad.AutoRepeatOff();
            GamePad.MenuModeOff();
            PlayTimeCountFlag(1);
        }
    }
    state = {};
}

} // namespace dc::dialog::script_choice
