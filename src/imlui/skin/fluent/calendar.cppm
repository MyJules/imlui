// Fluent's Calendar, and the flyouts of a date field (v9's DatePicker) and a time field (v9's TimePicker), for
// CalendarLook::calendar, ::datePopup and ::timePopup (the calendar feature's Fluent look,
// features/calendar/looks/fluent.cppm). The same state, keys and results; the look and the parts are Fluent's:
//
//   the days    -> a 196dp column: a 28dp header (the month and the year in body1Strong, a button that shows the
//   months;
//                  the arrows up and down to the month before and after), the weekdays' letters, six rows of 28dp cells
//                  in caption1. A day is a 24dp square with the control's corners: brandBackgroundInvertedHover under
//                  the mouse, the selected one brandBackgroundInvertedSelected inside brandStroke1 (light in both
//                  themes, its text neutralForeground1Static); today a 20dp brandBackground circle.
//   the months  -> 4 x 3 items of 40dp under the year and its arrows, the year a button that shows the years, 12 at a
//                  time. In a date field's flyout they are beside the days, after a divider, where there is room for
//                  440dp; elsewhere in the days' place.
//   the links   -> "Go to today" at the right, which shows today and picks nothing; in a flyout of a field that can be
//                  emptied, "Clear" at the left (v9's field is emptied by deleting its text, which works here too).
//   the flyouts -> the menus' surface with 12dp padding. A day clicked is taken and closes it. The times are a listbox
//                  (the dropdown's rows), a time every half an hour unless told otherwise; "Clear" is a row above
//                  them, over a divider, that doesn't scroll, as the list opens at the field's time.
//
// `large` (a phone): 44dp cells, rows and links, which v9 hasn't.
export module imlui.skin.fluent.calendar;

import std;

import imgui;
import imlui.calendar;
import imlui.color;
import imlui.controls;
import imlui.runtime.frame_request;
import imlui.runtime.layout_box;
import imlui.runtime.touch_scroll;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.skin.fluent.inputs;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.calendar_view;
import imlui.widgets.common;
import imlui.widgets.field;

export namespace imlui::fluent {

/// CalendarLook::calendar's parameters: a Fluent calendar.
CalendarResult calendar(const Look& look, const char* id, CalendarState& st, const CalendarOptions& o);
/// The size calendar() takes with the same options.
[[nodiscard]] ImVec2 calendarSize(const Look& look, const CalendarOptions& o);
/// CalendarLook::datePopup's parameters: the calendar in a flyout.
DatePopupResult datePopup(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                          const CalendarOptions& o);
/// CalendarLook::timePopup's parameters: a list of times in a flyout.
TimePopupResult timePopup(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                          const TimePopupOptions& o);

/// The minutes between a time list's rows when the TimePicker sets no `minuteStep` (v9's increment).
inline constexpr int defaultTimeStep = 30;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr Color calendarClear{0, 0, 0, 0};
constexpr TextStyle captionStrongStyle = TextStyle::LabelMedium;
constexpr float cellDp = 28.0f, largeCellDp = 44.0f, minCellDp = 24.0f;
constexpr float itemDp = 40.0f, itemGapXDp = 12.0f, itemGapYDp = 16.0f;
constexpr float columnPaddingDp = 12.0f;
constexpr float popupMargin = 8.0f; ///< between a flyout and the window's edges, dp
constexpr int columns = 4, yearsShown = 12;

struct CalendarLayout {
    float w = 0;       ///< the days' column
    float headerH = 0; ///< and an arrow's side
    float rowH = 0;
    float linksY = 0, linksH = 0;
    float monthsX = 0; ///< where the months' column starts; 0: it shows in the days' place
    ImVec2 size;
};

CalendarLayout calendarLayout(const Look& look, const CalendarOptions& o) {
    CalendarLayout l;
    const float cell = dp((o.large ? largeCellDp : cellDp) * look.tokens.density);
    constexpr float rows = calendar::weekRows + 1; // and the weekdays
    const float beside = o.monthsBeside ? 2.0f * dp(columnPaddingDp) + std::max(1.0f, std::round(dp(1))) : 0.0f;
    const float days = cell * static_cast<float>(calendar::weekDays);
    const float w = layout::itemWidth(o.width, o.monthsBeside ? 2.0f * days + beside : days);
    l.w = o.monthsBeside ? std::max(1.0f, (w - beside) * 0.5f) : w;
    l.headerH = cell;
    l.linksH = cell;
    l.rowH = cell;
    const float gap = dp(3);
    if (o.maxHeight > 0)
        l.rowH = std::clamp(std::floor((o.maxHeight - l.headerH - gap - l.linksH) / rows),
                            std::min(cell, dp(minCellDp)), cell);
    l.linksY = l.headerH + rows * l.rowH + gap;
    l.monthsX = o.monthsBeside ? l.w + beside : 0.0f;
    l.size = {w, l.linksY + l.linksH};
    return l;
}

/// What a calendar's part is painted with: a transparent button that gets the light brand fill, in both themes.
struct PartColors {
    Color fill, text;
};
PartColors partColors(const Look& look, const ItemState& item, Color rest) {
    const Colors& c = look.colors;
    switch (stateOf(item)) {
    case State::Hover: return {c.brandBackgroundInvertedHover, c.brandForegroundOnLightHover};
    case State::Pressed: return {c.brandBackgroundInvertedPressed, c.brandForegroundOnLightPressed};
    case State::Disabled: return {calendarClear, c.neutralForegroundDisabled};
    case State::Rest: break;
    }
    return {calendarClear, rest};
}

/// A header's arrow, `side` pixels square at the cursor.
bool arrow(const Look& look, const char* id, std::string_view icon, float side, bool enabled) {
    const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + side, p.y + side};
    if (!enabled) ImGui::BeginDisabled();
    const bool clicked = invisibleButton(id, {side, side});
    const ItemState item = itemState();
    if (!enabled) ImGui::EndDisabled();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const PartColors c = partColors(look, item, look.colors.neutralForeground3);
    const float radius = controlRadius(look);
    if (c.fill.a > 0) draw::fillRoundRect(dl, p, q, radius, c.fill);
    draw::drawIcon(dl, icon, {std::round((p.x + q.x) * 0.5f), std::round((p.y + q.y) * 0.5f)}, 16.0f, c.text);
    if (item.focused) drawFocusRect(dl, p, q, radius, look);
    return clicked;
}

/// A header's title, `size` pixels at the cursor; `button`: it is clicked to show the next larger unit.
bool title(const Look& look, const char* id, std::string_view text, ImVec2 size, bool button) {
    const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + size.x, p.y + size.y};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    PartColors c{calendarClear, widgets::field::scopeDisabled() ? look.colors.neutralForegroundDisabled
                                                                : look.colors.neutralForeground1};
    bool clicked = false, focused = false;
    if (button) {
        clicked = invisibleButton(id, size);
        const ItemState item = itemState();
        c = partColors(look, item, c.text);
        focused = item.focused;
    } else {
        ImGui::Dummy(size);
    }
    const float radius = controlRadius(look), x = p.x + dp(10);
    if (c.fill.a > 0) draw::fillRoundRect(dl, p, q, radius, c.fill);
    draw::drawTextFit(dl, strongStyle, {x, draw::textTop(strongStyle, (p.y + q.y) * 0.5f)}, q.x - dp(4) - x, c.text,
                      text);
    if (focused) drawFocusRect(dl, p, q, radius, look);
    return clicked;
}

void drawCentered(ImDrawList* dl, TextStyle style, std::string_view text, ImVec2 c, Color color) {
    draw::drawTextV(dl, style, std::round(c.x - draw::measure(style, text).x * 0.5f), c.y, color, text);
}

/// The month's header, the weekdays and the days at `p`.
void daysColumn(const Look& look, CalendarState& st, const CalendarOptions& o, const CalendarLayout& l, ImVec2 p,
                CalendarResult& res) {
    const Colors& col = look.colors;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool beside = l.monthsX > 0;
    ImGui::SetCursorScreenPos(p);
    const std::string heading = calendar::formatDate(calendar::firstDay(st.month), o.locale->monthFormat, *o.locale);
    if (title(look, "##title", heading, {std::max(1.0f, l.w - 2.0f * l.headerH), l.headerH}, !beside)) {
        widgets::showView(st, CalendarView::Months);
    }
    widgets::notePart(res.parts, "title");
    ImGui::SetCursorScreenPos({p.x + l.w - 2.0f * l.headerH, p.y});
    if (arrow(look, "##previous", "arrow_up", l.headerH, widgets::canMove(st, o, -1))) widgets::moveMonths(st, o, -1);
    widgets::notePart(res.parts, "previous");
    ImGui::SetCursorScreenPos({p.x + l.w - l.headerH, p.y});
    if (arrow(look, "##next", "arrow_down", l.headerH, widgets::canMove(st, o, 1))) widgets::moveMonths(st, o, 1);
    widgets::notePart(res.parts, "next");

    const bool dis = widgets::field::scopeDisabled();
    const float cellW = l.w / static_cast<float>(calendar::weekDays), top = p.y + l.headerH;
    for (int i = 0; i < calendar::weekDays; ++i) {
        const auto day = static_cast<std::size_t>((o.locale->firstDayOfWeek + i) % calendar::weekDays);
        drawCentered(dl, captionStyle, o.locale->weekdaysNarrow[day],
                     {p.x + (static_cast<float>(i) + 0.5f) * cellW, top + l.rowH * 0.5f},
                     dis ? col.neutralForegroundDisabled : col.neutralForeground1);
    }
    const ImVec2 grid{p.x, top + l.rowH};
    ImGui::SetCursorScreenPos(grid);
    const widgets::DayGrid keys = widgets::dayGrid(st, o, {l.w, l.rowH * static_cast<float>(calendar::weekRows)});
    res.picked = keys.picked;
    res.byKeyboard = keys.picked.has_value();

    const float side = std::floor(std::min(cellW, l.rowH) - dp(4)), circle = std::floor(side - dp(4)) * 0.5f;
    const float radius = controlRadius(look);
    const CalendarState shown = st; // a click may show another month: from the next frame on
    for (int i = 0; i < calendar::weekRows * calendar::weekDays; ++i) {
        const int row = i / calendar::weekDays, column = i % calendar::weekDays;
        const std::optional<widgets::CalendarDay> day = widgets::calendarDay(shown, o, row, column, keys.focused);
        if (!day) continue;
        const ImVec2 at{grid.x + static_cast<float>(column) * cellW, grid.y + static_cast<float>(row) * l.rowH};
        ImGui::SetCursorScreenPos(at);
        ImGui::PushID(i);
        if (widgets::dayButton(st, *day, {cellW, l.rowH})) res.picked = day->date;
        const State state = stateOf(itemState());
        ImGui::PopID();
        widgets::notePart(res.parts, calendar::isoDate(day->date));

        const ImVec2 a{std::round(at.x + (cellW - side) * 0.5f), std::round(at.y + (l.rowH - side) * 0.5f)};
        const ImVec2 b{a.x + side, a.y + side}, c{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
        const bool off = dis || !day->allowed;
        Color fill = calendarClear, text = day->outside ? col.neutralForeground4 : col.neutralForeground1;
        if (off) text = col.neutralForegroundDisabled;
        if (day->selected) fill = off ? col.neutralBackgroundDisabled : col.brandBackgroundInvertedSelected;
        if (state == State::Hover) fill = col.brandBackgroundInvertedHover;
        if (state == State::Pressed) fill = col.brandBackgroundInvertedPressed;
        if (fill.a > 0) {
            draw::fillRoundRect(dl, a, b, radius, fill);
            if (!off) text = col.neutralForeground1Static;
        }
        if (day->selected)
            draw::strokeRoundRect(dl, a, b, radius, off ? col.neutralStrokeDisabled : col.brandStroke1,
                                  std::max(1.0f, std::round(dp(1))));
        if (day->today) {
            draw::fillCircle(dl, c, circle, off ? col.neutralBackgroundDisabled : col.brandBackground);
            if (!off) text = col.neutralForegroundOnBrand;
        }
        drawCentered(dl, day->today ? captionStrongStyle : captionStyle, calendar::dayLabel(day->date), c, text);
        if (day->focused) drawFocusRect(dl, a, b, radius, look);
    }
}

/// The year's header and its months, or the years, at `p`, `l.w` wide.
void monthsColumn(const Look& look, CalendarState& st, const CalendarOptions& o, const CalendarLayout& l, ImVec2 p,
                  std::vector<PickerPart>& parts) {
    const Colors& col = look.colors;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool years = st.view == CalendarView::Years;
    const calendar::Month shown = st.month;
    const int year = static_cast<int>(shown.year());
    ImGui::SetCursorScreenPos(p);
    const std::string heading =
        years ? std::format("{} - {}", std::max(1, st.firstYear), std::min(9999, st.firstYear + yearsShown - 1))
              : std::format("{}", year);
    // The years' title goes back to the months, as v9's does.
    if (title(look, "##year", heading, {std::max(1.0f, l.w - 2.0f * l.headerH), l.headerH}, true))
        widgets::showView(st, years ? CalendarView::Months : CalendarView::Years);
    widgets::notePart(parts, "year");
    const auto turn = [&](const char* id, std::string_view icon, float x, int by) {
        ImGui::SetCursorScreenPos({x, p.y});
        if (!arrow(look, id, icon, l.headerH,
                   years ? widgets::canMoveYears(st, o, yearsShown, by) : widgets::canMove(st, o, 12 * by)))
            return;
        if (years)
            widgets::moveYears(st, yearsShown, by);
        else
            widgets::moveMonths(st, o, 12 * by);
    };
    turn("##previousYear", "arrow_up", p.x + l.w - 2.0f * l.headerH, -1);
    widgets::notePart(parts, "previousYear");
    turn("##nextYear", "arrow_down", p.x + l.w - l.headerH, 1);
    widgets::notePart(parts, "nextYear");

    const float gapX = dp(itemGapXDp), top = p.y + l.headerH + dp(4);
    constexpr float rowCount = 3.0f;
    const float itemW = std::max(1.0f, (l.w - gapX * static_cast<float>(columns - 1)) / static_cast<float>(columns));
    const float room = l.linksY - l.headerH - dp(4);
    const float itemH = std::min(dp((o.large ? largeCellDp + 4.0f : itemDp) * look.tokens.density), room / rowCount);
    const float gapY = std::min(dp(itemGapYDp), std::max(0.0f, (room - itemH * rowCount) / (rowCount - 1.0f)));
    const float radius = controlRadius(look);
    const int firstYear = st.firstYear;
    const bool hasCurrent = !years || (year >= firstYear && year < firstYear + yearsShown);
    for (int i = 0; i < 12; ++i) {
        const calendar::Month m = years
                                      ? calendar::Month{std::chrono::year{firstYear + i}, shown.month()}
                                      : calendar::Month{shown.year(), std::chrono::month{static_cast<unsigned>(i) + 1}};
        const int y = static_cast<int>(m.year());
        if (y < 1 || y > 9999) continue;
        const ImVec2 at{p.x + static_cast<float>(i % columns) * (itemW + gapX),
                        top + static_cast<float>(i / columns) * (itemH + gapY)};
        const ImVec2 a{std::round(at.x), std::round(at.y)};
        const ImVec2 b{std::min(std::round(at.x + itemW), p.x + l.w), std::round(at.y + itemH)};
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        const bool selected = m == shown;
        const bool clicked = widgets::viewButton(
            st, hasCurrent ? selected : i == (years ? widgets::firstYearCell(firstYear) : 0),
            years ? widgets::yearAllowed(o, y) : widgets::monthAllowed(o, m), {b.x - a.x, b.y - a.y});
        const ItemState item = itemState();
        ImGui::PopID();
        widgets::notePart(parts, calendar::isoDate(calendar::firstDay(m)).substr(0, years ? 4u : 7u)); // "2026-12"
        const bool today = m.year() == o.today.year() && (years || m.month() == o.today.month());
        const State state = stateOf(item);
        Color fill = calendarClear, text = col.neutralForeground3;
        if (selected) fill = col.brandBackgroundInvertedSelected;
        if (state == State::Hover) fill = col.brandBackgroundInvertedHover;
        if (state == State::Pressed) fill = col.brandBackgroundInvertedPressed;
        if (fill.a > 0) text = col.neutralForeground1Static;
        if (today) fill = col.brandBackground, text = col.neutralForegroundOnBrand;
        if (state == State::Disabled) fill = calendarClear, text = col.neutralForegroundDisabled;
        if (fill.a > 0) draw::fillRoundRect(dl, a, b, radius, fill);
        const TextStyle style = today ? captionStrongStyle : captionStyle;
        const std::string label = years ? std::format("{}", y) : o.locale->monthsShort[static_cast<std::size_t>(i)];
        drawCentered(dl, style, draw::fitText(style, label, itemW), {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}, text);
        if (item.focused) drawFocusRect(dl, a, b, radius, look);
        if (clicked) widgets::showMonth(st, o, m);
    }
}

/// The width of link() with `text`.
float linkWidth(std::string_view text) { return draw::measure(captionStyle, text).x + 2.0f * dp(4); }
/// A text that is clicked, `h` pixels high at the cursor.
bool link(const Look& look, const char* id, std::string_view text, float h, bool enabled) {
    const Colors& col = look.colors;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + linkWidth(text), p.y + h};
    if (!enabled) ImGui::BeginDisabled();
    const bool clicked = invisibleButton(id, {q.x - p.x, h});
    const ItemState item = itemState();
    if (!enabled) ImGui::EndDisabled();
    Color c = col.neutralForeground1;
    switch (stateOf(item)) {
    case State::Hover: c = col.brandForeground1; break;
    case State::Pressed: c = col.brandForeground2; break;
    case State::Disabled: c = col.neutralForegroundDisabled; break;
    case State::Rest: break;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw::drawTextV(dl, captionStyle, p.x + dp(4), (p.y + q.y) * 0.5f, c, text);
    if (item.focused) drawFocusRect(dl, p, q, controlRadius(look), look);
    return clicked;
}

} // namespace

ImVec2 calendarSize(const Look& look, const CalendarOptions& o) { return calendarLayout(look, o).size; }

CalendarResult calendar(const Look& look, const char* id, CalendarState& st, const CalendarOptions& o) {
    CalendarResult res;
    // The days, the months beside them, the headers' and the links: one allocation a frame.
    res.parts.reserve(static_cast<std::size_t>(calendar::weekRows * calendar::weekDays) + 24);
    widgets::syncCalendar(st, o);
    const CalendarLayout l = calendarLayout(look, o);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool beside = l.monthsX > 0;
    ImGui::BeginGroup();
    ImGui::PushID(id);
    if (beside || st.view == CalendarView::Days) {
        // The years beside them take the focus when they open, not the days.
        const bool yearsGrab = st.view != CalendarView::Days && std::exchange(st.grabFocus, false);
        daysColumn(look, st, o, l, p, res);
        st.grabFocus = st.grabFocus || yearsGrab;
    }
    if (beside) {
        const float line = std::max(1.0f, std::round(dp(1)));
        draw::vLine(ImGui::GetWindowDrawList(), p.x + l.w + dp(columnPaddingDp), p.y, p.y + l.size.y,
                    look.colors.neutralStroke2, line);
    }
    if (beside || st.view != CalendarView::Days) monthsColumn(look, st, o, l, {p.x + l.monthsX, p.y}, res.parts);
    if (o.clearable) {
        ImGui::SetCursorScreenPos({p.x, p.y + l.linksY});
        res.cleared = link(look, "##clear", o.locale->clear, l.linksH, o.selected.has_value());
        widgets::notePart(res.parts, "clear");
    }
    ImGui::SetCursorScreenPos({p.x + l.size.x - linkWidth(o.locale->goToToday), p.y + l.linksY});
    const bool away = st.view != CalendarView::Days || st.month != calendar::monthOf(o.today);
    if (link(look, "##today", o.locale->goToToday, l.linksH,
             away && widgets::monthAllowed(o, calendar::monthOf(o.today)))) {
        st.focus = o.today;
        widgets::showMonth(st, o, calendar::monthOf(o.today));
    }
    widgets::notePart(res.parts, "today");
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(l.size);
    ImGui::EndGroup();
    return res;
}

DatePopupResult datePopup(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                          const CalendarOptions& options) {
    DatePopupResult res;
    CalendarOptions o = options;
    const float pad = dp(columnPaddingDp);
    const ImVec2 room = widgets::popupRoom(dp(popupMargin));
    const ImVec2 inner{std::max(1.0f, room.x - 2.0f * pad), std::max(1.0f, room.y - 2.0f * pad)};
    o.inPopup = true;
    o.width = 0;
    o.maxHeight = inner.y;
    o.monthsBeside = !o.large;
    if (o.monthsBeside && calendarSize(look, o).x > inner.x) o.monthsBeside = false;
    o.width = std::floor(std::min(calendarSize(look, o).x, inner.x));

    std::tie(a, b) = widgets::popupAnchor(a, b, o.width + 2.0f * pad, dp(popupMargin));
    res.open = beginFlyout(look, popupId, a, b, o.width + 2.0f * pad, dp(flyoutGap), {pad, pad}, room.y);
    if (res.open && !st.shown) st.calendar = {};
    st.shown = res.open;
    if (!res.open) return res;
    layout::pushBox(layout::shrinkToFitBox(o.width, o.width));
    CalendarResult c = calendar(look, "##calendar", st.calendar, o);
    layout::popBox();
    res.picked = c.picked;
    res.cleared = c.cleared;
    res.parts = std::move(c.parts);
    if (res.picked || res.cleared) ImGui::CloseCurrentPopup();
    endFlyout();
    return res;
}

TimePopupResult timePopup(const Look& look, const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                          const TimePopupOptions& o) {
    TimePopupResult res;
    const float rowH = o.large ? dp(largeCellDp * look.tokens.density) : flyoutRowHeight(look);
    const float pad = dp(listboxPadding), rowGap = dp(listboxRowGap);
    // At most 12 rows, and beside the field unless there is no room for 4 there.
    const auto rows = [&](float n) { return rowH * n + rowGap * (n - 1.0f) + 2.0f * pad; };
    const float beside = widgets::popupRoomBeside(a, b, dp(flyoutGap), dp(popupMargin));
    const float maxH = std::min(rows(12), beside >= rows(4) ? beside : widgets::popupRoom(dp(popupMargin)).y);
    const auto view = ImGui::GetID("##times");
    // A touch drag or fling of the list: its new scroll, applied as its window begins (ImGui clamps it).
    const auto scrollByTouch = [&] {
        if (const ImVec2 d = touch::scrollDelta(view); d.y != 0.0f)
            ImGui::SetNextWindowScroll({-1.0f, std::max(0.0f, st.scroll + d.y)});
    };
    if (!o.clearable && ImGui::IsPopupOpen(popupId)) scrollByTouch();
    res.open = beginFlyout(look, popupId, a, b, b.x - a.x, dp(flyoutGap), {pad, pad}, maxH);
    if (!res.open) return res;
    // The rows and their texts are kept while the list is the same (a minute's step has 1440 of them).
    const calendar::TimeList& list =
        calendar::timeList(o.limits, o.minuteStep > 0 ? o.minuteStep : defaultTimeStep, *o.locale, o.seconds);
    const std::vector<calendar::Time>& times = list.times;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, rowGap});
    // As wide as the field, less `bar`.
    const auto pushRowsBox = [&](float bar) {
        layout::pushBox(layout::shrinkToFitBox(std::max(0.0f, b.x - a.x - 2.0f * pad - bar), draw::hugeExtent));
    };
    // Clear stays in view: the times scroll in a window of their own below it, as wide as the flyout (its scrollbar at
    // the flyout's edge) and with room for the focus ring around its rows. The flyout is as large as the two.
    const ImVec2 top = ImGui::GetCursorScreenPos();
    ImVec2 extent;
    if (o.clearable) {
        pushRowsBox(0.0f);
        res.cleared = listboxRow(look, "##clear", o.locale->clear, {}, false, rowH);
        layout::popBox();
        widgets::notePart(res.parts, "clear");
        extent = ImGui::GetItemRectSize();
        const float all = rows(static_cast<float>(times.size())) - 2.0f * pad + 2.0f * rowGap;
        const float line = std::max(1.0f, std::round(dp(1))), listY = rowH + rowGap + line;
        const float listH = std::max(1.0f, std::min(std::ceil(all), std::floor(maxH - 2.0f * pad - listY + rowGap)));
        extent.y = listY + listH - rowGap;
        const float left = ImGui::GetWindowPos().x;
        draw::hLine(ImGui::GetWindowDrawList(), left, left + ImGui::GetWindowSize().x, top.y + rowH + rowGap,
                    look.colors.neutralStroke2, line);
        ImGui::SetCursorScreenPos({left, top.y + listY});
        scrollByTouch();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, rowGap});
        ImGui::BeginChild("##list", {ImGui::GetWindowSize().x, listH},
                          ImGuiChildFlags_NavFlattened | ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PopStyleVar();
    }
    // Not only when the popup appears: the design may change under an open one.
    const bool appearing = !std::exchange(st.listed, true);
    st.scroll = ImGui::GetScrollY();
    const float scrollMax = ImGui::GetScrollMaxY();
    touch::scrolled(view, {0.0f, st.scroll}, {0.0f, scrollMax}, ImGui::GetWindowSize());
    touch::offer(view, ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem), false, scrollMax > 0.0f);
    touch::holdActive(view);

    // As wide as the field, the scrollbar included.
    const float bar = scrollMax > 0.0f ? ImGui::GetStyle().ScrollbarSize : 0.0f;
    pushRowsBox(bar);
    // The selected time's row, else the first one from where the list starts on, is in view and has the focus.
    const calendar::Time start = o.selected.value_or(o.initial);
    const auto from = std::ranges::lower_bound(times, start);
    const auto current = std::min(static_cast<std::size_t>(from - times.begin()), times.empty() ? 0 : times.size() - 1);
    // Only the rows in view are submitted (and are parts); the current one always is, so that it scrolls into view as
    // the list appears and stays reachable.
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(times.size()));
    if (!times.empty()) clipper.IncludeItemByIndex(static_cast<int>(current));
    while (clipper.Step()) {
        for (int at = clipper.DisplayStart; at < clipper.DisplayEnd; ++at) {
            const auto i = static_cast<std::size_t>(at);
            ImGui::PushID(at);
            if (listboxRow(look, "##time", list.labels[i], {}, times[i] == o.selected, rowH)) res.picked = times[i];
            if (i == current && appearing) {
                ImGui::SetItemDefaultFocus();
                ImGui::SetScrollHereY();
            }
            ImGui::PopID();
            widgets::notePart(res.parts, list.names[i]);
            extent.x = std::max(extent.x, ImGui::GetItemRectSize().x + bar);
        }
    }
    layout::popBox();
    if (o.clearable) {
        ImGui::EndChild();
        // The child's own item reaches over the flyout's padding.
        ImGui::GetCurrentWindow()->DC.CursorMaxPos = top;
        ImGui::SetCursorScreenPos(top);
        ImGui::Dummy(extent);
        // A row in a child window doesn't close the popup, as one in the popup itself does.
        if (res.picked) ImGui::CloseCurrentPopup();
    }
    ImGui::PopStyleVar();
    endFlyout();
    return res;
}

} // namespace imlui::fluent
