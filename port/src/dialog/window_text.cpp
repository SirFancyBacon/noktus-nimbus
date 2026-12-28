#include "dialog/window_text.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace dc::dialog {

std::string_view ColourTag(const ChoiceItem &item) {
    if (!item.enabled) {
        return "grey";
    }
    switch (item.color) {
        case ChoiceColor::White:
            return {};
        case ChoiceColor::Yellow:
            return "yellow";
        case ChoiceColor::Cyan:
            return "cyan";
        case ChoiceColor::Green:
            return "green";
        case ChoiceColor::Gold:
            return "gold";
        case ChoiceColor::Grey:
            return "grey";
        case ChoiceColor::Highlight:
            return "highlight";
    }
    return {};
}

std::string WindowText(const ActiveView &view, int &first_row, int &cursor_row) {
    std::string text;
    int         rows = 0;
    auto        add = [&](std::string_view line) {
        if (rows++ > 0) {
            text += '\n';
        }
        text += line;
    };

    const std::vector<std::string> &lines = view.current_slice.wrapped_markup_lines;
    const bool                      blank = std::ranges::all_of(lines, [](const std::string &line) { return line.empty(); });
    // A page of only choices is drawn as retail's are, with no row above them.
    if (!blank || !view.show_choices_on_current_slice) {
        for (const std::string &line : lines) {
            add(line);
        }
    }

    first_row = rows;
    cursor_row = -1;
    if (!view.show_choices_on_current_slice) {
        return text;
    }
    const int total = static_cast<int>(view.choices.size());
    const int end = std::min(total, view.choice_scroll_offset + view.layout.visible_choice_count);
    for (int i = view.choice_scroll_offset; i < end; ++i) {
        const std::string_view tag = ColourTag(view.choices[static_cast<size_t>(i)]);
        const std::string     &label = view.formatted_choice_labels[static_cast<size_t>(i)];
        add(tag.empty() ? label : "{" + std::string(tag) + "}" + label + "{/color}");
    }
    cursor_row = first_row + view.selected_choice - view.choice_scroll_offset;
    return text;
}

} // namespace dc::dialog
