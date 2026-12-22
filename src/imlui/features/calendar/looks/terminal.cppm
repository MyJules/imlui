// The terminal's calendar look (imlui_feature_look(calendar terminal)): linked into a program that has both the
// calendar feature and the terminal skin, or a skin built on it (BASE terminal). A month is eight rows: "‹ December
// 2026 ›", the weekdays and six weeks, four columns a day by default. Today is in brackets ("[13]"), the selected day
// on the picked controls' fill, the one with the keyboard focus the accent block every control has
// (imlui.skin.terminal.tui). A year's months and the years lie on every other of the weeks' rows. A date field opens
// the calendar on a menu's block, a time field a menu of times (the neutral look's, all the skin's own).
export module imlui.features.calendar.looks.terminal;

import std;

import imgui;
import imlui.calendar;
import imlui.color;
import imlui.controls;
import imlui.features.calendar.look;
import imlui.features.calendar.neutral;
import imlui.features.linked;
import imlui.runtime.owned_windows;
import imlui.skin;
import imlui.skin.terminal.tui;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.widgets.anchored_popup;
import imlui.widgets.calendar_view;
import imlui.widgets.common;
import imlui.widgets.field;

export namespace imlui::calendar {

/// The calendar and the pickers in character cells (see above).
class TerminalCalendarLook : public CalendarLook {
public:
    CalendarResult calendar(const char* id, CalendarState& st, const CalendarOptions& o) const override;
    [[nodiscard]] ImVec2 calendarSize(const CalendarOptions& o) const override;
    /// A day is taken at once; Clear under the weeks when the field is clearable.
    DatePopupResult datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                              const CalendarOptions& o) const override;
    TimePopupResult timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                              const TimePopupOptions& o) const override;
    [[nodiscard]] PickerChrome pickerChrome() const override;
};

} // namespace imlui::calendar

export namespace imlui::calendar::looks::terminal {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "calendar", .skin = "terminal", .make = &make};

} // namespace imlui::calendar::looks::terminal

module :private;

namespace imlui::calendar {

namespace {

constexpr int tuiYearsShown = 12, tuiViewColumns = 3;
/// The header's arrows, in columns.
constexpr int tuiArrowCols = 3;

/// A day's columns: at least its two digits and one between them and the next day's.
int tuiDayCols(const CalendarOptions& o) {
    return std::max(3, tui::count(tui::itemWidth(o.width, tui::cols(4 * weekDays))) / weekDays);
}

/// `text` centered in the `columns` columns at `a`, cut to them.
void tuiCentered(ImDrawList* dl, ImVec2 a, int columns, Color c, std::string_view text, TextStyle style = tui::plain) {
    const std::string shown = draw::fitText(style, text, tui::cols(columns));
    tui::put(dl, a.x + tui::center(tui::cols(columns), tui::textWidth(shown, style)), a.y, c, shown, style);
}

/// One of the days, the months or the years: its fill, its text, and brackets around today's.
void tuiCalendarCell(ImDrawList* dl, ImVec2 a, int columns, const tui::State& st, bool selected, bool today,
                     bool outside, std::string_view text) {
    tui::Ink rest = selected ? tui::pickedInk() : tui::plainInk();
    if (outside && !selected) rest.fg = widgets::scheme().outline;
    const tui::Ink ink = tui::inkIn(st, rest);
    tui::fill(dl, a, {a.x + tui::cols(columns), a.y + tui::cellH}, ink.bg);
    tuiCentered(dl, a, columns, ink.fg, text, today || selected ? tui::bold : tui::plain);
    if (!today) return;
    const float left = a.x + tui::center(tui::cols(columns), tui::textWidth(text) + tui::cols(2));
    tui::put(dl, left, a.y, ink.mark, "[");
    if (columns >= 4) tui::put(dl, left + tui::cellW + tui::textWidth(text), a.y, ink.mark, "]");
}

/// A header's button, `columns` wide: what it shows in the state it is in.
bool tuiHeaderButton(const char* id, ImVec2 a, int columns, bool enabled, std::string_view text, TextStyle style) {
    ImGui::SetCursorScreenPos(a);
    if (!enabled) ImGui::BeginDisabled();
    const bool clicked = widgets::navButton(id, {tui::cols(columns), tui::cellH});
    const tui::State st = tui::itemState();
    if (!enabled) ImGui::EndDisabled();
    const tui::Ink ink = tui::inkIn(st, tui::plainInk());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, {a.x + tui::cols(columns), a.y + tui::cellH}, ink.bg);
    tuiCentered(dl, a, columns, style == tui::bold ? ink.fg : ink.mark, text, style);
    return clicked;
}

/// The arrows to the month (the year, the years) before and after, and between them what is shown, a button to the
/// next view.
void tuiCalendarHeader(CalendarState& st, const CalendarOptions& o, ImVec2 p, int columns,
                       std::vector<PickerPart>& parts) {
    const Locale& locale = *o.locale;
    const bool days = st.view == CalendarView::Days, years = st.view == CalendarView::Years;
    const auto can = [&](int by) {
        return years ? widgets::canMoveYears(st, o, tuiYearsShown, by) : widgets::canMove(st, o, days ? by : 12 * by);
    };
    const auto move = [&](int by) {
        if (years)
            widgets::moveYears(st, tuiYearsShown, by);
        else
            widgets::moveMonths(st, o, days ? by : 12 * by);
    };
    const bool canBack = can(-1), canOn = can(1);
    const std::string title =
        days    ? formatDate(firstDay(st.month), locale.monthFormat, locale)
        : years ? std::format("{} - {}", std::max(1, st.firstYear), std::min(9999, st.firstYear + tuiYearsShown - 1))
                : std::format("{}", static_cast<int>(st.month.year()));
    if (tuiHeaderButton("##previous", p, tuiArrowCols, canBack, "◂", tui::plain)) move(-1);
    widgets::notePart(parts, "previous");
    if (tuiHeaderButton("##title", {p.x + tui::cols(tuiArrowCols), p.y}, columns - 2 * tuiArrowCols, true, title,
                        tui::bold))
        widgets::showView(st, days ? CalendarView::Months : years ? CalendarView::Days : CalendarView::Years);
    widgets::notePart(parts, "title");
    if (tuiHeaderButton("##next", {p.x + tui::cols(columns - tuiArrowCols), p.y}, tuiArrowCols, canOn, "▸", tui::plain))
        move(1);
    widgets::notePart(parts, "next");
}

void tuiCalendarDays(CalendarState& st, const CalendarOptions& o, ImVec2 p, int dayCols, CalendarResult& res) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool disabled = widgets::field::scopeDisabled();
    const float dayW = tui::cols(dayCols);
    for (int i = 0; i < weekDays; ++i) {
        const auto day = static_cast<std::size_t>((o.locale->firstDayOfWeek + i) % weekDays);
        // One letter stands over the days' last digit.
        const std::string& name = o.locale->weekdaysNarrow[day];
        tuiCentered(dl, {p.x + static_cast<float>(i) * dayW, p.y}, dayCols,
                    disabled ? tui::dim() : widgets::scheme().onSurfaceVariant,
                    tui::textWidth(name) > tui::cellW ? name : " " + name);
    }
    const ImVec2 grid{p.x, p.y + tui::cellH};
    ImGui::SetCursorScreenPos(grid);
    const widgets::DayGrid keys =
        widgets::dayGrid(st, o, {dayW * static_cast<float>(weekDays), tui::cellH * static_cast<float>(weekRows)});
    res.picked = keys.picked;
    res.byKeyboard = keys.picked.has_value();

    const CalendarState shown = st; // a click may show another month: from the next frame on
    for (int i = 0; i < weekRows * weekDays; ++i) {
        const int row = i / weekDays, column = i % weekDays;
        const std::optional<widgets::CalendarDay> day = widgets::calendarDay(shown, o, row, column, keys.focused);
        if (!day) continue;
        const ImVec2 at{grid.x + static_cast<float>(column) * dayW, grid.y + static_cast<float>(row) * tui::cellH};
        ImGui::SetCursorScreenPos(at);
        ImGui::PushID(i);
        if (widgets::dayButton(st, *day, {dayW, tui::cellH})) res.picked = day->date;
        const tui::State state{.hovered = ImGui::IsItemHovered(),
                               .pressed = ImGui::IsItemActive(),
                               .disabled = disabled || !day->allowed,
                               .focused = day->focused};
        ImGui::PopID();
        widgets::notePart(res.parts, isoDate(day->date));
        tuiCalendarCell(dl, at, dayCols, state, day->selected, day->today, day->outside, dayLabel(day->date, true));
    }
}

void tuiMonthsOrYears(CalendarState& st, const CalendarOptions& o, ImVec2 p, int columns,
                      std::vector<PickerPart>& parts) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool years = st.view == CalendarView::Years;
    const int cellCols = columns / tuiViewColumns;
    const Month shownMonth = st.month;
    const int year = static_cast<int>(shownMonth.year()), firstYear = st.firstYear;
    const bool hasCurrent = !years || (year >= firstYear && year < firstYear + tuiYearsShown);
    for (int i = 0; i < tuiYearsShown; ++i) { // and twelve months
        const Month m = years ? Month{std::chrono::year{firstYear + i}, shownMonth.month()}
                              : Month{shownMonth.year(), std::chrono::month{static_cast<unsigned>(i) + 1}};
        const int y = static_cast<int>(m.year());
        if (y < 1 || y > 9999) continue;
        const bool selected = m == shownMonth;
        const bool today = m.year() == o.today.year() && (years || m.month() == o.today.month());
        const bool allowed = years ? widgets::yearAllowed(o, y) : widgets::monthAllowed(o, m);
        // Every other row of the days' seven.
        const ImVec2 at{p.x + tui::cols(cellCols * (i % tuiViewColumns)),
                        p.y + 2.0f * tui::cellH * static_cast<float>(i / tuiViewColumns)};
        ImGui::SetCursorScreenPos(at);
        ImGui::PushID(i);
        const bool clicked =
            widgets::viewButton(st, hasCurrent ? selected : i == (years ? widgets::firstYearCell(firstYear) : 0),
                                allowed, {tui::cols(cellCols), tui::cellH});
        tui::State state = tui::itemState();
        state.disabled = state.disabled || !allowed;
        ImGui::PopID();
        widgets::notePart(parts, isoDate(firstDay(m)).substr(0, years ? 4u : 7u)); // "2026" or "2026-12"
        tuiCalendarCell(dl, at, cellCols, state, selected, today, false,
                        years ? std::format("{}", y) : o.locale->monthsShort[static_cast<std::size_t>(i)]);
        if (clicked) widgets::showMonth(st, o, m);
    }
}

} // namespace

ImVec2 TerminalCalendarLook::calendarSize(const CalendarOptions& o) const {
    return {tui::cols(tuiDayCols(o) * weekDays), tui::cellH * static_cast<float>(weekRows + 2)};
}

CalendarResult TerminalCalendarLook::calendar(const char* id, CalendarState& st, const CalendarOptions& o) const {
    CalendarResult res;
    // The days, the header's and a popup's own: one allocation a frame.
    res.parts.reserve(static_cast<std::size_t>(weekRows * weekDays) + 8);
    widgets::syncCalendar(st, o);
    const ImVec2 size = calendarSize(o), p = ImGui::GetCursorScreenPos(), at = tui::snap(p);
    const int dayCols = tuiDayCols(o), columns = dayCols * weekDays;
    ImGui::BeginGroup();
    ImGui::PushID(id);
    tuiCalendarHeader(st, o, at, columns, res.parts);
    const ImVec2 body{at.x, at.y + tui::cellH};
    if (st.view == CalendarView::Days)
        tuiCalendarDays(st, o, body, dayCols, res);
    else
        tuiMonthsOrYears(st, o, body, columns, res.parts);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(size);
    ImGui::EndGroup();
    return res;
}

DatePopupResult TerminalCalendarLook::datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                                                const CalendarOptions& options) const {
    DatePopupResult res;
    CalendarOptions o = options;
    o.inPopup = true;
    o.width = 0;
    // A column free at each side, as in a menu's row.
    const float width = calendarSize(o).x + tui::cols(2);
    const auto [from, to] = widgets::popupAnchor(tui::snap(a), tui::snap(b), width, 0.0f);
    const widgets::AnchoredPopup popup =
        widgets::placeAnchoredPopup(popupId, from, to, width, 0.0f, widgets::noPopupShadow);
    tui::pushMenuStyle();
    res.open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    if (res.open) windows::note(); // the popup's window, the element's
    tui::popMenuStyle();
    widgets::trackAnchoredPopup(popup, res.open);
    if (res.open && !st.shown) st.calendar = {};
    st.shown = res.open;
    if (!res.open) return res;

    tui::beginMenuRows(width);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({p.x + tui::cellW, p.y});
    CalendarResult c = calendar("##calendar", st.calendar, o);
    res.picked = c.picked;
    res.parts = std::move(c.parts);
    if (o.clearable) {
        ImGui::SetCursorScreenPos({p.x + tui::cellW, p.y + calendarSize(o).y});
        res.cleared = skin().button((o.locale->clear + "##clear").c_str(), ButtonVariant::Text, {0, 0}, {});
        widgets::notePart(res.parts, "clear");
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({width, calendarSize(o).y + (o.clearable ? tui::cellH : 0.0f)});
    if (res.picked || res.cleared) ImGui::CloseCurrentPopup();
    tui::endMenuRows();
    ImGui::EndPopup();
    return res;
}

TimePopupResult TerminalCalendarLook::timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                                                const TimePopupOptions& o) const {
    return neutralCalendarLook().timePopup(popupId, a, b, st, o);
}

PickerChrome TerminalCalendarLook::pickerChrome() const {
    return {.dateIcon = "calendar_today", .timeIcon = "schedule"};
}

} // namespace imlui::calendar

namespace imlui::calendar::looks::terminal {

std::unique_ptr<FeatureLook> make() { return std::make_unique<TerminalCalendarLook>(); }

} // namespace imlui::calendar::looks::terminal
