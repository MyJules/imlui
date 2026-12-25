// What a calendar does, whatever it looks like: which days, months and years it shows and which of them can be picked,
// its state, and its keyboard. The skins draw it (Skin::calendar) with these.
//
// The days are one tab stop: dayGrid() is an item over all of them that has the keyboard focus, and the focused day
// moves in it by the arrows (a day, a week), Home and End (the week's first and last day), Page Up and Page Down (a
// month, with Shift a year), over the month's ends too, which ImGui's own navigation between items can't. Enter or
// Space picks it. Each day is an item for the mouse on top. The months and the years are items of their own, which
// ImGui's navigation moves between, one of them a tab stop.
export module imlui.widgets.calendar_view;

import std;

import imgui;
import imlui.calendar;
import imlui.controls;
import imlui.runtime.focus_keys;
import imlui.runtime.frame_request;
import imlui.widgets.focus;
import imlui.runtime.placement;
import imlui.widgets.theme_access;

export namespace imlui::widgets {

/// Before anything else of a calendar's frame: shows the selected day (else today, or the nearest day in the limits) on
/// the first one, and when the selection became another.
void syncCalendar(CalendarState& st, const CalendarOptions& o);

/// Whether `d` can be picked.
[[nodiscard]] bool dayAllowed(const CalendarOptions& o, const calendar::Date& d);
/// Whether a day of `m`, or of `year`, is within the limits.
[[nodiscard]] bool monthAllowed(const CalendarOptions& o, const calendar::Month& m);
[[nodiscard]] bool yearAllowed(const CalendarOptions& o, int year);

/// Whether the month `months` later (earlier, when negative) has, or comes nearer to, a day within the limits.
[[nodiscard]] bool canMove(const CalendarState& st, const CalendarOptions& o, int months);
/// Shows the month `months` later, the focused day with it.
void moveMonths(CalendarState& st, const CalendarOptions& o, int months);
/// Shows `m` and its days.
void showMonth(CalendarState& st, const CalendarOptions& o, const calendar::Month& m);
/// Shows `view`; the years from the first of the shown year's decade.
void showView(CalendarState& st, CalendarView view);
/// Whether there are years to show before (`by` < 0) or after the `count` shown; moveYears() shows them.
[[nodiscard]] bool canMoveYears(const CalendarState& st, const CalendarOptions& o, int count, int by);
void moveYears(CalendarState& st, int count, int by);
/// The first cell of a years page that shows a year (the page at the calendar's start begins before year 1, and those
/// cells stay empty): the page's Tab stop when the shown year isn't on it.
[[nodiscard]] int firstYearCell(int firstYear);

/// A day of the grid.
struct CalendarDay {
    calendar::Date date{};
    bool outside = false; ///< of the month before or after
    bool today = false;
    bool selected = false;
    bool allowed = false;
    bool focused = false; ///< has the keyboard focus, and shows it
};
/// The day at `row`, `column` (calendar::weekRows x calendar::weekDays); nothing beyond the calendar's ends. `focused`:
/// DayGrid's.
[[nodiscard]] std::optional<CalendarDay> calendarDay(const CalendarState& st, const CalendarOptions& o, int row,
                                                     int column, bool focused);

/// What dayGrid() found.
struct DayGrid {
    bool focused = false;                 ///< the focused day shows the focus
    std::optional<calendar::Date> picked; ///< with Enter or Space
};
/// The days' item ("##grid"), `size` pixels at the cursor, under the days' own (submitted after it, over it): the tab
/// stop and the keys.
DayGrid dayGrid(CalendarState& st, const CalendarOptions& o, ImVec2 size);
/// A day's item ("##day" in the caller's ID scope) at the cursor, over dayGrid()'s: true when it was clicked, which
/// also moves the focused day there.
bool dayButton(CalendarState& st, const CalendarDay& day, ImVec2 size);
/// A month's or a year's item ("##item" in the caller's ID scope) at the cursor. `current`: the one that is the tab
/// stop and takes the focus when the view opens. Disabled when not `allowed`. Returns whether it was clicked.
bool viewButton(CalendarState& st, bool current, bool allowed, ImVec2 size);

/// Adds the last item as part `name`.
void notePart(std::vector<PickerPart>& parts, std::string name);

/// How large (pixels) a popup of the current window may be, `margin` from the work area's edges.
[[nodiscard]] ImVec2 popupRoom(float margin);
/// The anchor for widgets::placeAnchoredPopup() of a popup `width` pixels wide at a field's box [a, b]: the box, moved
/// so that the popup keeps `margin` from the work area's sides (a field as wide as a phone, whose popup is wider).
[[nodiscard]] std::pair<ImVec2, ImVec2> popupAnchor(ImVec2 a, ImVec2 b, float width, float margin);
/// How high a popup at the box [a, b] may be, `gap` from it and `margin` from the work area's edges, without covering
/// the box: the room below it or above it, whichever is larger.
[[nodiscard]] float popupRoomBeside(ImVec2 a, ImVec2 b, float gap, float margin);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

using calendar::Date;
using calendar::Month;

namespace {

int yearOf(const Month& m) { return static_cast<int>(m.year()); }
int yearOf(const Date& d) { return static_cast<int>(d.year()); }

/// Moves the focused day to `d` (within the limits) and shows its month.
void focusDay(CalendarState& st, const CalendarOptions& o, const Date& d) {
    st.focus = o.limits.clamp(d);
    st.month = calendar::monthOf(st.focus);
}

} // namespace

void syncCalendar(CalendarState& st, const CalendarOptions& o) {
    if (st.month.ok() && st.selected == o.selected) return;
    // Emptied, it stays where it is.
    if (o.selected || !st.month.ok()) {
        st.focus = o.selected ? *o.selected : o.limits.clamp(o.today);
        st.month = calendar::monthOf(st.focus);
        st.view = CalendarView::Days;
    }
    st.selected = o.selected;
}

bool dayAllowed(const CalendarOptions& o, const Date& d) {
    return o.limits.contains(d) && (!o.enabled || o.enabled(d));
}

bool monthAllowed(const CalendarOptions& o, const Month& m) {
    if (o.limits.empty()) return true; // no day can be picked: browsing is all there is
    return !(o.limits.min && calendar::lastDay(m) < *o.limits.min) &&
           !(o.limits.max && *o.limits.max < calendar::firstDay(m));
}

bool yearAllowed(const CalendarOptions& o, int year) {
    if (year < yearOf(calendar::minDate) || year > yearOf(calendar::maxDate)) return false;
    if (o.limits.empty()) return true;
    return !(o.limits.min && year < yearOf(*o.limits.min)) && !(o.limits.max && year > yearOf(*o.limits.max));
}

bool canMove(const CalendarState& st, const CalendarOptions& o, int months) {
    // By the next month, for a year too: less than a year from the end, one press goes to the end.
    const Month next = calendar::addMonths(st.month, months < 0 ? -1 : 1);
    if (next == st.month) return false;
    if (o.limits.empty()) return true;
    if (months < 0) return !o.limits.min || *o.limits.min <= calendar::lastDay(next);
    return !o.limits.max || calendar::firstDay(next) <= *o.limits.max;
}

void moveMonths(CalendarState& st, const CalendarOptions& o, int months) {
    focusDay(st, o, calendar::addMonths(st.focus, months));
}

void showMonth(CalendarState& st, const CalendarOptions& o, const Month& m) {
    focusDay(st, o, {m.year(), m.month(), std::min(st.focus.day(), calendar::lastDay(m).day())});
    st.view = CalendarView::Days;
    st.grabFocus = true;
    requestFrame();
}

void showView(CalendarState& st, CalendarView view) {
    st.view = view;
    st.grabFocus = true;
    if (view == CalendarView::Years) st.firstYear = yearOf(st.month) - yearOf(st.month) % 10;
    requestFrame();
}

bool canMoveYears(const CalendarState& st, const CalendarOptions& o, int count, int by) {
    if (by < 0)
        return st.firstYear > yearOf(calendar::minDate) &&
               (o.limits.empty() || !o.limits.min || yearOf(*o.limits.min) < st.firstYear);
    const int last = st.firstYear + count - 1;
    return last < yearOf(calendar::maxDate) && (o.limits.empty() || !o.limits.max || yearOf(*o.limits.max) > last);
}

void moveYears(CalendarState& st, int count, int by) { st.firstYear += count * by; }

int firstYearCell(int firstYear) { return std::max(0, yearOf(calendar::minDate) - firstYear); }

std::optional<CalendarDay> calendarDay(const CalendarState& st, const CalendarOptions& o, int row, int column,
                                       bool focused) {
    const std::optional<Date> d = calendar::gridDay(st.month, o.locale->firstDayOfWeek, row, column);
    if (!d) return std::nullopt;
    return CalendarDay{.date = *d,
                       .outside = calendar::monthOf(*d) != st.month,
                       .today = *d == o.today,
                       .selected = d == o.selected,
                       .allowed = dayAllowed(o, *d),
                       .focused = focused && *d == st.focus};
}

DayGrid dayGrid(CalendarState& st, const CalendarOptions& o, ImVec2 size) {
    DayGrid grid;
    if (std::exchange(st.grabFocus, false)) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemAllowOverlap(); // the days lie over it
    const bool pressed = navButton("##grid", size);
    if (o.inPopup && ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
    if (itemDisabled()) return grid;
    if (ImGui::IsItemFocused()) {
        const int column =
            (calendar::weekdayOf(st.focus) - o.locale->firstDayOfWeek + calendar::weekDays) % calendar::weekDays;
        const int page = ImGui::GetIO().KeyShift ? 12 : 1;
        struct Move {
            ImGuiKey key;
            int days, months;
        };
        const std::array<Move, 8> moves{{{ImGuiKey_LeftArrow, -1, 0},
                                         {ImGuiKey_RightArrow, 1, 0},
                                         {ImGuiKey_UpArrow, -calendar::weekDays, 0},
                                         {ImGuiKey_DownArrow, calendar::weekDays, 0},
                                         {ImGuiKey_PageUp, 0, -page},
                                         {ImGuiKey_PageDown, 0, page},
                                         {ImGuiKey_Home, -column, 0},
                                         {ImGuiKey_End, calendar::weekDays - 1 - column, 0}}};
        for (const Move& m : moves) {
            if (!focus_keys::take(m.key) || !ImGui::IsKeyPressed(m.key)) continue;
            focusDay(st, o, calendar::addMonths(calendar::addDays(st.focus, m.days), m.months));
            ImGui::SetNavCursorVisible(true);
            requestFrame();
        }
        // ImGui presses the focused item only while the focus shows: not after a click on a day. A key a Shortcut has
        // is that one's then.
        const auto hit = [](ImGuiKey key) { return !focus_keys::shortcutHas(key) && ImGui::IsKeyPressed(key, false); };
        const bool key = !ImGui::GetCurrentContext()->NavCursorVisible &&
                         (hit(ImGuiKey_Enter) || hit(ImGuiKey_KeypadEnter) || hit(ImGuiKey_Space));
        if ((key || (pressed && !ImGui::IsMouseReleased(ImGuiMouseButton_Left))) && dayAllowed(o, st.focus))
            grid.picked = st.focus;
    }
    grid.focused = focusVisible();
    return grid;
}

bool dayButton(CalendarState& st, const CalendarDay& day, ImVec2 size) {
    if (!day.allowed) ImGui::BeginDisabled();
    const bool clicked = ImGui::InvisibleButton("##day", size);
    if (!day.allowed) ImGui::EndDisabled();
    if (clicked) {
        st.focus = day.date;
        st.month = calendar::monthOf(day.date);
        st.grabFocus = true;
        requestFrame();
    }
    return clicked;
}

bool viewButton(CalendarState& st, bool current, bool allowed, ImVec2 size) {
    if (current && std::exchange(st.grabFocus, false)) ImGui::SetKeyboardFocusHere();
    if (!current) ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, true);
    if (!allowed) ImGui::BeginDisabled();
    const bool clicked = navButton("##item", size);
    if (!allowed) ImGui::EndDisabled();
    if (!current) ImGui::PopItemFlag();
    return clicked;
}

void notePart(std::vector<PickerPart>& parts, std::string name) {
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    parts.push_back({std::move(name), {a.x, a.y, b.x - a.x, b.y - a.y}});
}

ImVec2 popupRoom(float margin) {
    const auto [lo, hi] = layout::windowWorkArea();
    return {std::max(1.0f, hi.x - lo.x - 2.0f * margin), std::max(1.0f, hi.y - lo.y - 2.0f * margin)};
}

std::pair<ImVec2, ImVec2> popupAnchor(ImVec2 a, ImVec2 b, float width, float margin) {
    const auto [lo, hi] = layout::windowWorkArea();
    const float left = lo.x + margin, right = hi.x - margin;
    float x = a.x;
    if (x + width > right) x = b.x - width >= left ? b.x - width : right - width;
    x = std::max(x, left);
    return {{x, a.y}, {x + width, b.y}};
}

float popupRoomBeside(ImVec2 a, ImVec2 b, float gap, float margin) {
    const auto [lo, hi] = layout::windowWorkArea();
    return std::max(hi.y - b.y, a.y - lo.y) - gap - margin;
}

} // namespace imlui::widgets
