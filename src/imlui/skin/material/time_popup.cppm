// Material 3's time input: the popup under a time field, a box for the hour, the minute and, when asked for, the
// second, the period (AM, PM) next to them in a 12-hour locale.
//
// Not the clock dial: the input is Material's own variant for a pointer and a keyboard, reaches each minute (and
// second) directly, and fits above a phone's on-screen keyboard and in landscape, where the dial doesn't.
//
// A box selects its text when it takes the focus and takes digits only; a complete one moves the focus on. Up and Down
// step it (round its ends), A and P pick the period, Enter is OK.
export module imlui.skin.material.time_popup;

import std;

import imgui;
import imlui.calendar;
import imlui.color;
import imlui.controls;
import imlui.input.keyboard;
import imlui.runtime.frame_request;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.skin.material.calendar;
import imlui.widgets.calendar_view;
import imlui.widgets.text_editor;
import imlui.skin.material.common;
import imlui.skin.material.nested_controls;

export namespace imlui::md {

/// The popup `popupId` of the time field whose box is [a, b], in the field's ID scope, when it is open
/// (ImGui::OpenPopup(popupId) there).
TimePopupResult timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st, const TimePopupOptions& o);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// A box's numbers: the hour's, the minute's or the second's.
struct BoxRange {
    int min = 0, max = 59, step = 1;
};

void writeBox(std::array<char, 3>& text, int value) {
    text = {static_cast<char>('0' + value / 10), static_cast<char>('0' + value % 10), '\0'};
}

/// The number in a box; nothing when it is empty or outside `range`.
std::optional<int> readBox(const std::array<char, 3>& text, const BoxRange& range) {
    const std::string_view s{text.data()};
    int value = 0;
    if (s.empty() || std::from_chars(s.data(), s.data() + s.size(), value).ec != std::errc{}) return std::nullopt;
    if (value < range.min || value > range.max) return std::nullopt;
    return value;
}

/// The hour as the boxes show it.
int shownHour(int hour, const calendar::Locale& locale) {
    if (locale.hour24) return hour;
    return hour % 12 == 0 ? 12 : hour % 12;
}

void writeTime(TimePopupState& st, const calendar::Time& t, const calendar::Locale& locale) {
    writeBox(st.text[0], shownHour(t.hour, locale));
    writeBox(st.text[1], t.minute);
    writeBox(st.text[2], t.second);
    st.pm = t.hour >= 12;
}

/// What a box's editor reports of what was typed.
struct BoxInput {
    bool typed = false; ///< a digit was typed
    char period = '\0'; ///< 'a' or 'p' typed
};

/// Up (`by` 1) or Down (-1) on a box showing `text`: the next multiple of the step, round the ends; empty or not a
/// number: the range's start.
std::array<char, 3> stepBox(std::string_view text, const BoxRange& r, int by) {
    int value = 0;
    if (std::from_chars(text.data(), text.data() + text.size(), value).ec != std::errc{}) {
        value = r.min;
    } else {
        value = by > 0 ? (value / r.step + 1) * r.step : ((value + r.step - 1) / r.step - 1) * r.step;
        if (value > r.max) value = r.min;
        if (value < r.min) value = r.max - r.max % r.step;
    }
    std::array<char, 3> out{};
    writeBox(out, value);
    return out;
}

/// What a box did this frame.
struct BoxResult {
    bool accepted = false; ///< Enter
    bool canceled = false; ///< Escape
    bool complete = false; ///< typed, and no digit can follow
    char period = '\0';
};

/// A box `size` pixels at the cursor. `error`: its text isn't a number of its range, or the time isn't allowed.
BoxResult box(const char* id, std::array<char, 3>& text, const BoxRange& range, ImVec2 size, bool grabFocus,
              bool error) {
    const Scheme& s = widgets::scheme();
    BoxResult res;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos(), end{p.x + size.x, p.y + size.y};
    const bool focused = ImGui::GetActiveID() == ImGui::GetID(id);
    const float radius = dp(widgets::shape().small);
    Color bg = s.surfaceContainerHighest, fg = s.onSurface;
    if (error)
        bg = s.errorContainer, fg = s.onErrorContainer;
    else if (focused)
        bg = s.primaryContainer, fg = s.onPrimaryContainer;
    draw::fillRoundRect(dl, p, end, radius, bg);
    if (focused)
        draw::strokeRoundRect(dl, p, end, radius, error ? s.error : s.primary, std::max(1.0f, std::round(dp(2))));

    constexpr TextStyle style = TextStyle::DisplayMedium;
    const float textW = draw::measure(style, text.data()).x;
    pushFont(style);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {std::max(0.0f, std::floor((size.x - textW) * 0.5f)),
                                                     std::max(0.0f, (size.y - ImGui::GetFontSize()) * 0.5f)});
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_Text, fg.vec4());
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, (error ? s.error : s.primary).vec4());
    if (grabFocus) ImGui::SetKeyboardFocusHere();
    BoxInput input;
    // Digits go in, A and P pick the period; everything selected when it takes the focus, Up and Down step it.
    widgets::TextEditorOptions e;
    e.selectAllOnActivate = true;
    e.ownVerticalArrows = true;
    e.maxLength = 2;
    e.filter = [&input](char32_t c) {
        if (c >= '0' && c <= '9') {
            input.typed = true;
            return true;
        }
        if (c == 'a' || c == 'A') input.period = 'a';
        if (c == 'p' || c == 'P') input.period = 'p';
        return false;
    };
    std::string boxText{text.data()};
    if (focused) {
        // Stepped: the box shows the new number, selected.
        const int by = ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? 1 : ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? -1 : 0;
        if (by != 0) {
            boxText = stepBox(boxText, range, by).data();
            e.reload = FieldReload::SelectAll;
        }
    }
    const widgets::TextEditorResult r = widgets::textEditor(id, boxText, size.x, e);
    res.accepted = r.accepted;
    boxText.resize(std::min<std::size_t>(boxText.size(), 2));
    text = {};
    std::ranges::copy(boxText, text.begin());
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar();
    ImGui::PopFont();
    res.canceled = r.canceled;
    res.period = input.period;
    if (ImGui::IsItemActive()) {
        keyboard::Options keys;
        keys.type = keyboard::InputType::Number;
        keys.action = keyboard::ImeAction::Done;
        keyboard::request(keys);
        if (input.typed && text[0] != '\0') {
            const int value = std::atoi(text.data());
            res.complete = text[1] != '\0' || value * 10 > range.max;
        }
    } else {
        if (ImGui::IsItemHovered() && ImGui::GetIO().MouseSource != ImGuiMouseSource_TouchScreen)
            draw::fillRoundRect(dl, p, end, radius, fg.withAlpha(look().hoverOpacity));
        // "7" is shown as "07" once it was typed.
        if (const std::optional<int> value = readBox(text, range); value && ImGui::IsItemDeactivated())
            writeBox(text, *value);
    }
    return res;
}

/// The period's two halves, `size` pixels at `p`.
void period(TimePopupState& st, const calendar::Locale& locale, ImVec2 p, ImVec2 size, std::vector<PickerPart>& parts) {
    const Scheme& s = widgets::scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float radius = dp(widgets::shape().small), half = std::floor(size.y * 0.5f);
    const std::array<Interaction, 2> in = [&] {
        std::array<Interaction, 2> out;
        for (int i = 0; i < 2; ++i) {
            ImGui::SetCursorScreenPos({p.x, p.y + static_cast<float>(i) * half});
            if (widgets::navButton(i == 0 ? "##am" : "##pm", {size.x, i == 0 ? half : size.y - half})) {
                st.pm = i == 1;
                requestFrame();
            }
            out[static_cast<std::size_t>(i)] = lastItemInteraction();
            widgets::notePart(parts, i == 0 ? "am" : "pm");
        }
        return out;
    }();
    const float line = std::max(1.0f, std::round(dp(1)));
    for (int i = 0; i < 2; ++i) {
        const ImVec2 a{p.x, p.y + (i == 0 ? 0.0f : half)}, b{p.x + size.x, p.y + (i == 0 ? half : size.y)};
        const ImDrawFlags corners = i == 0 ? ImDrawFlags_RoundTop : ImDrawFlags_RoundBottom;
        const bool selected = st.pm == (i == 1);
        const Color fg = selected ? s.onTertiaryContainer : s.onSurfaceVariant;
        if (selected) draw::fillRoundRect(dl, a, b, radius, s.tertiaryContainer, corners);
        drawStateLayer(dl, {a, b, radius, corners}, fg, in[static_cast<std::size_t>(i)]);
        constexpr TextStyle style = TextStyle::TitleMedium;
        const std::string label = draw::fitText(style, i == 0 ? locale.am : locale.pm, size.x - dp(4));
        draw::drawTextV(dl, style, std::round((a.x + b.x - draw::measure(style, label).x) * 0.5f), (a.y + b.y) * 0.5f,
                        fg, label);
    }
    draw::strokeRoundRect(dl, p, {p.x + size.x, p.y + size.y}, radius, s.outline, line);
    draw::hLine(dl, p.x, p.x + size.x, p.y + half, s.outline, line);
    for (int i = 0; i < 2; ++i) {
        if (!in[static_cast<std::size_t>(i)].focused) continue;
        const ImVec2 a{p.x, p.y + (i == 0 ? 0.0f : half)}, b{p.x + size.x, p.y + (i == 0 ? half : size.y)};
        focusRing(dl, a, b, radius, i == 0 ? ImDrawFlags_RoundTop : ImDrawFlags_RoundBottom);
    }
}

} // namespace

TimePopupResult timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st, const TimePopupOptions& o) {
    TimePopupResult res;
    const Scheme& s = widgets::scheme();
    const calendar::Locale& locale = *o.locale;
    const float pad = dp(24), separatorW = dp(24), periodW = locale.hour24 ? 0.0f : dp(52), periodGap = dp(12);
    const std::size_t boxes = o.seconds ? 3 : 2;
    const auto count = static_cast<float>(boxes);
    const float fixed = separatorW * (count - 1.0f) + (locale.hour24 ? 0.0f : periodGap + periodW);
    const float room = std::max(1.0f, widgets::popupRoom(dp(popupMargin)).x - 2.0f * pad);
    const ImVec2 boxSize{std::floor(std::clamp((room - fixed) / count, dp(32), dp(96))), dp(72)};
    const float content = fixed + boxSize.x * count;
    // At least as wide as the actions.
    const NestedControls& nested = NestedControls::current();
    const auto buttonW = [&](const std::string& label) {
        return nested.buttonSize(label.c_str(), ButtonVariant::Text, {0, 0}, {}).x;
    };
    const float actionsW = buttonW(locale.ok) + controlGap() + buttonW(locale.cancel) +
                           (o.clearable ? controlGap() + buttonW(locale.clear) : 0.0f);
    const float w = std::max(content, std::min(actionsW, room));

    res.open = beginPickerPopup(popupId, a, b, w, pad, dp(widgets::shape().extraLarge));
    if (res.open && !st.shown) {
        writeTime(st, o.selected.value_or(o.initial), locale);
        st.grabFocus = 0;
    }
    st.shown = res.open;
    if (!res.open) return res;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float titleH = linePixels(TextStyle::LabelMedium);
    draw::drawText(dl, TextStyle::LabelMedium, p, s.onSurfaceVariant,
                   draw::fitText(TextStyle::LabelMedium, locale.enterTime, w));

    const int minuteStep = std::clamp(o.minuteStep, 1, 24 * 60);
    const std::array<BoxRange, 3> ranges{{locale.hour24 ? BoxRange{.min = 0, .max = 23} : BoxRange{.min = 1, .max = 12},
                                          BoxRange{.step = minuteStep}, BoxRange{}}};
    const std::array<std::optional<int>, 3> numbers{readBox(st.text[0], ranges[0]), readBox(st.text[1], ranges[1]),
                                                    o.seconds ? readBox(st.text[2], ranges[2]) : std::optional{0}};
    std::optional<calendar::Time> time;
    if (numbers[0] && numbers[1] && numbers[2]) {
        const int hour = locale.hour24 ? *numbers[0] : *numbers[0] % 12 + (st.pm ? 12 : 0);
        time = calendar::Time{hour, *numbers[1], *numbers[2]};
        // Without seconds shown, a selected time keeps its own.
        if (!o.seconds && o.selected && o.selected->hour == hour && o.selected->minute == *numbers[1])
            time = o.selected;
    }
    const bool allowed = time && (o.limits.contains(*time) || (o.selectedAllowed && time == o.selected));

    const float top = p.y + titleH + dp(20);
    float x = p.x;
    bool accepted = false, canceled = false;
    const std::array<std::pair<const char*, const std::string*>, 3> names{
        {{"hour", &locale.hour}, {"minute", &locale.minute}, {"second", &locale.second}}};
    const int grab = std::exchange(st.grabFocus, -1);
    for (std::size_t i = 0; i < boxes; ++i) {
        ImGui::SetCursorScreenPos({x, top});
        const std::string id = std::string{"##"} + names[i].first;
        // While it is typed it is wrong only when no digit can make it right.
        const bool wrong = st.text[i][0] != '\0' && !numbers[i] && (st.text[i][1] != '\0' || ranges[i].min == 0);
        const BoxResult r =
            box(id.c_str(), st.text[i], ranges[i], boxSize, grab == static_cast<int>(i), wrong || (time && !allowed));
        widgets::notePart(res.parts, names[i].first);
        accepted = accepted || r.accepted;
        canceled = canceled || r.canceled;
        if (r.period != '\0' && !locale.hour24) st.pm = r.period == 'p';
        if (r.complete && i + 1 < boxes) {
            st.grabFocus = static_cast<int>(i) + 1;
            requestFrame();
        }
        draw::drawText(dl, TextStyle::BodySmall, {x, top + boxSize.y + dp(7)}, s.onSurfaceVariant,
                       draw::fitText(TextStyle::BodySmall, *names[i].second, boxSize.x));
        x += boxSize.x;
        if (i + 1 == boxes) break;
        constexpr TextStyle style = TextStyle::DisplayMedium;
        const std::string separator = draw::fitText(style, locale.timeSeparator, separatorW);
        draw::drawTextV(dl, style, std::round(x + (separatorW - draw::measure(style, separator).x) * 0.5f),
                        top + boxSize.y * 0.5f, s.onSurface, separator);
        x += separatorW;
    }
    if (!locale.hour24) period(st, locale, {x + periodGap, top}, {periodW, boxSize.y}, res.parts);

    const float actionsY = top + boxSize.y + dp(7) + linePixels(TextStyle::BodySmall) + dp(24);
    ImGui::SetCursorScreenPos({p.x, actionsY});
    const PickerActions actions = pickerActions(locale, w, o.clearable, allowed, res.parts);
    if (allowed && (actions.ok || accepted)) res.picked = time;
    res.cleared = actions.clear;
    if (res.picked || res.cleared || actions.cancel || canceled)
        ImGui::CloseCurrentPopup();
    else if (accepted)
        st.grabFocus = 0; // not a time: on with it
    endPickerPopup();
    return res;
}

} // namespace imlui::md
