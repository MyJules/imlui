// Material 3's docked date picker: the calendar itself (md::calendar), and the popup under a date field around it
// (md::datePopup).
//
//   the header -> the shown month and the shown year, each a menu button (Label Large, a caret) between the arrows to
//   the
//                 one before and after it.
//   the days   -> 48dp cells with a 40dp round container: the selected one filled with primary, today outlined in
//                 primary. Six weeks, the neighbor months' days in onSurfaceVariant.
//   the months and the years -> in the days' place: a page of 3 x 4 months or 3 x 5 years, 36dp pills like the modal
//                 date picker's years, the year's arrows turning the years' pages. (Material's docked picker has
//                 scrolling lists there; a page needs no scrolling, by touch or keyboard.)
//   the popup  -> surfaceContainerHigh, the large shape, 12dp padding, 360dp wide or what the window leaves; the
//   actions
//                 as text buttons: a day clicked is taken by OK, one picked with the keyboard at once.
export module imlui.skin.material.calendar;

import std;

import imgui;
import imlui.calendar;
import imlui.color;
import imlui.controls;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.widgets.anchored_popup;
import imlui.widgets.calendar_view;
import imlui.skin.material.common;
import imlui.widgets.field;
import imlui.skin.material.nested_controls;
import imlui.widgets.surface;

export namespace imlui::md {

/// The calendar with `o` in state `st`, at the cursor, on whatever is there (it has no container).
CalendarResult calendar(const char* id, CalendarState& st, const CalendarOptions& o);
/// The size of calendar() with the same options: 7 cells wide; the header, the weekdays and 6 rows of cells high.
[[nodiscard]] ImVec2 calendarSize(const CalendarOptions& o);

/// The popup `popupId` of the date field whose box is [a, b], in the field's ID scope, when it is open
/// (ImGui::OpenPopup(popupId) there). `o.width`, `o.maxHeight` and `o.inPopup` are the popup's to set.
DatePopupResult datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st, const CalendarOptions& o);

/// Between a picker's popup and the window's edges, dp.
inline constexpr float popupMargin = 8.0f;

/// Begins a picker's popup window [surfaceContainerHigh, `radius` corners, `padding`, all pixels] at the field's box
/// [a, b], its content `width` wide, when it is open; endPickerPopup() after it returned true.
bool beginPickerPopup(const char* popupId, ImVec2 a, ImVec2 b, float width, float padding, float radius);
void endPickerPopup();

/// What was clicked in pickerActions().
struct PickerActions {
    bool ok = false, cancel = false, clear = false;
};
/// A picker's text buttons in a row `width` pixels wide at the cursor: "Clear" at the left when `clear`, "Cancel" and
/// "OK" at the right, "OK" disabled when not `okEnabled`.
PickerActions pickerActions(const calendar::Locale& locale, float width, bool clear, bool okEnabled,
                            std::vector<PickerPart>& parts);

} // namespace imlui::md

module :private;

namespace imlui::md {

/// The height of pickerActions().
[[nodiscard]] float pickerActionsHeight(const calendar::Locale& locale);

namespace {

constexpr int yearsShown = 15, viewColumns = 3;
/// The lowest a row gets in a low window, dp.
constexpr float minRow = 28.0f;

struct CalendarLayout {
    float w = 0, headerH = 0, cellW = 0, rowH = 0;
    ImVec2 size;
};

CalendarLayout calendarLayout(const CalendarOptions& o) {
    CalendarLayout l;
    const float cell = controlHeight(8);
    constexpr float rows = calendar::weekRows + 1; // and the weekdays
    l.w = layout::itemWidth(o.width, cell * static_cast<float>(calendar::weekDays));
    l.headerH = controlHeight(16);
    l.rowH = cell;
    if (o.maxHeight > 0) {
        l.headerH = std::min(l.headerH, std::max(controlHeight(), o.maxHeight - rows * cell));
        l.rowH = std::clamp(std::floor((o.maxHeight - l.headerH) / rows), std::min(cell, dp(minRow)), cell);
    }
    l.cellW = l.w / static_cast<float>(calendar::weekDays);
    l.size = {l.w, l.headerH + rows * l.rowH};
    return l;
}

/// An arrow of the header, `w` x `h` at the cursor: a round state layer and a 24dp icon.
bool arrow(const char* id, std::string_view icon, float w, float h, bool enabled) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (!enabled) ImGui::BeginDisabled();
    const bool clicked = widgets::navButton(id, {w, h});
    const Interaction in = lastItemInteraction();
    const bool dis = widgets::itemDisabled();
    if (!enabled) ImGui::EndDisabled();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c{p.x + w * 0.5f, p.y + h * 0.5f};
    const float r = std::min({w, h, controlHeight()}) * 0.5f;
    const Color fg = dis ? md::disabledContent() : widgets::scheme().onSurfaceVariant;
    const ImVec2 a{c.x - r, c.y - r}, b{c.x + r, c.y + r};
    if (!dis) drawStateLayer(dl, {a, b, r}, fg, in);
    draw::drawIcon(dl, icon, c, 24.0f, fg);
    if (in.focused) focusRing(dl, a, b, r);
    return clicked;
}

constexpr float caretSize = 18.0f; ///< dp
/// The width of menuButton() with `label`.
float menuButtonWidth(std::string_view label) {
    return controlPadding(8) + draw::measure(TextStyle::LabelLarge, label).x + dp(4.0f + caretSize) + controlPadding(4);
}

/// The header's month or year, `w` x `h` at the cursor: Label Large and a caret, which points up while what it opens
/// shows.
bool menuButton(const char* id, std::string_view label, float w, float h, bool open) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = widgets::navButton(id, {w, h});
    const Interaction in = lastItemInteraction();
    const bool dis = widgets::itemDisabled();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float half = std::min(h, controlHeight()) * 0.5f, cy = p.y + h * 0.5f;
    const ImVec2 a{p.x, cy - half}, b{p.x + w, cy + half};
    const float radius = controlRounding(2.0f * half);
    const Color fg = dis ? md::disabledContent() : widgets::scheme().onSurfaceVariant;
    if (!dis) drawStateLayer(dl, {a, b, radius}, fg, in);
    const float x = p.x + controlPadding(8), caret = p.x + w - controlPadding(4) - dp(caretSize);
    draw::drawTextFit(dl, TextStyle::LabelLarge, {x, draw::textTop(TextStyle::LabelLarge, cy)}, caret - x, fg, label);
    draw::drawIcon(dl, open ? "arrow_drop_up" : "arrow_drop_down", {caret + dp(caretSize * 0.5f), cy}, caretSize, fg);
    if (in.focused) focusRing(dl, a, b, radius);
    return clicked;
}

/// The header at `p`: the month between its arrows at the left, the year between its own at the right.
void header(CalendarState& st, const CalendarOptions& o, const CalendarLayout& l, ImVec2 p,
            std::vector<PickerPart>& parts) {
    const std::string month = o.locale->monthsShort[static_cast<unsigned>(st.month.month()) - 1];
    const std::string year = std::format("{}", static_cast<int>(st.month.year()));
    float monthW = 0; // the widest one's: the arrow after it stays under the mouse
    for (const std::string& m : o.locale->monthsShort)
        monthW = std::max(monthW, menuButtonWidth(m));
    const float yearW = std::max(menuButtonWidth(year), menuButtonWidth("0000"));
    const float arrowW = std::min(controlHeight(), l.w * 0.125f);
    monthW = std::min(monthW, std::max(1.0f, l.w - 4.0f * arrowW - yearW));
    const bool days = st.view == CalendarView::Days, months = st.view == CalendarView::Months,
               years = st.view == CalendarView::Years;

    ImGui::SetCursorScreenPos(p);
    if (arrow("##previous", "chevron_left", arrowW, l.headerH, days && widgets::canMove(st, o, -1)))
        widgets::moveMonths(st, o, -1);
    widgets::notePart(parts, "previous");
    ImGui::SetCursorScreenPos({p.x + arrowW, p.y});
    if (menuButton("##month", month, monthW, l.headerH, months))
        widgets::showView(st, months ? CalendarView::Days : CalendarView::Months);
    widgets::notePart(parts, "month");
    ImGui::SetCursorScreenPos({p.x + arrowW + monthW, p.y});
    if (arrow("##next", "chevron_right", arrowW, l.headerH, days && widgets::canMove(st, o, 1)))
        widgets::moveMonths(st, o, 1);
    widgets::notePart(parts, "next");

    const float x = p.x + l.w - 2.0f * arrowW - yearW;
    const auto yearArrow = [&](const char* id, std::string_view icon, float at, int by) {
        ImGui::SetCursorScreenPos({at, p.y});
        const bool can = years ? widgets::canMoveYears(st, o, yearsShown, by) : widgets::canMove(st, o, 12 * by);
        if (!arrow(id, icon, arrowW, l.headerH, can)) return;
        if (years)
            widgets::moveYears(st, yearsShown, by);
        else
            widgets::moveMonths(st, o, 12 * by);
    };
    yearArrow("##previousYear", "chevron_left", x, -1);
    widgets::notePart(parts, "previousYear");
    ImGui::SetCursorScreenPos({x + arrowW, p.y});
    if (menuButton("##year", year, yearW, l.headerH, years))
        widgets::showView(st, years ? CalendarView::Days : CalendarView::Years);
    widgets::notePart(parts, "year");
    yearArrow("##nextYear", "chevron_right", x + arrowW + yearW, 1);
    widgets::notePart(parts, "nextYear");
}

void drawCentered(ImDrawList* dl, std::string_view text, ImVec2 c, Color color) {
    constexpr TextStyle style = TextStyle::BodyLarge;
    draw::drawTextV(dl, style, std::round(c.x - draw::measure(style, text).x * 0.5f), c.y, color, text);
}

/// The weekdays and the days at `p`.
void days(CalendarState& st, const CalendarOptions& o, const CalendarLayout& l, ImVec2 p, CalendarResult& res) {
    const Scheme& s = widgets::scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool dis = widgets::field::scopeDisabled();
    for (int i = 0; i < calendar::weekDays; ++i) {
        const auto day = static_cast<std::size_t>((o.locale->firstDayOfWeek + i) % calendar::weekDays);
        drawCentered(dl, o.locale->weekdaysNarrow[day],
                     {p.x + (static_cast<float>(i) + 0.5f) * l.cellW, p.y + l.rowH * 0.5f},
                     dis ? md::disabledContent() : s.onSurface);
    }
    const ImVec2 grid{p.x, p.y + l.rowH};
    ImGui::SetCursorScreenPos(grid);
    const widgets::DayGrid keys = widgets::dayGrid(st, o, {l.w, l.rowH * static_cast<float>(calendar::weekRows)});
    res.picked = keys.picked;
    res.byKeyboard = keys.picked.has_value();

    const float r = std::floor(std::min({controlHeight(), l.cellW, l.rowH}) * 0.5f);
    const CalendarState shown = st; // a click may show another month: from the next frame on
    for (int i = 0; i < calendar::weekRows * calendar::weekDays; ++i) {
        const int row = i / calendar::weekDays, column = i % calendar::weekDays;
        const std::optional<widgets::CalendarDay> day = widgets::calendarDay(shown, o, row, column, keys.focused);
        if (!day) continue;
        const ImVec2 at{grid.x + static_cast<float>(column) * l.cellW, grid.y + static_cast<float>(row) * l.rowH};
        ImGui::SetCursorScreenPos(at);
        ImGui::PushID(i);
        if (widgets::dayButton(st, *day, {l.cellW, l.rowH})) res.picked = day->date;
        Interaction in = lastItemInteraction();
        ImGui::PopID();
        in.focused = day->focused;
        widgets::notePart(res.parts, calendar::isoDate(day->date));

        const ImVec2 c{std::round(at.x + l.cellW * 0.5f), std::round(at.y + l.rowH * 0.5f)};
        const ImVec2 a{c.x - r, c.y - r}, b{c.x + r, c.y + r};
        const bool off = dis || !day->allowed;
        Color fg = s.onSurface;
        if (off)
            fg = md::disabledContent();
        else if (day->selected)
            fg = s.onPrimary;
        else if (day->today)
            fg = s.primary;
        else if (day->outside)
            fg = s.onSurfaceVariant;
        if (day->selected)
            draw::fillCircle(dl, c, r, off ? md::disabledContainer() : s.primary);
        else if (day->today)
            draw::strokeCircle(dl, c, r, off ? md::disabledContent() : s.primary, std::max(1.0f, dp(1)));
        if (!off) drawStateLayer(dl, {a, b, r}, fg, in);
        drawCentered(dl, calendar::dayLabel(day->date), c, fg);
        if (day->focused) focusRing(dl, a, b, r);
    }
}

/// The shown year's months, or the years, at `p`, in the days' place.
void monthsOrYears(CalendarState& st, const CalendarOptions& o, const CalendarLayout& l, ImVec2 p,
                   std::vector<PickerPart>& parts) {
    const Scheme& s = widgets::scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool years = st.view == CalendarView::Years;
    const int count = years ? yearsShown : 12;
    const float cellW = l.w / static_cast<float>(viewColumns);
    const float cellH = (l.size.y - l.headerH) / static_cast<float>(count / viewColumns);
    const calendar::Month shown = st.month;
    const int year = static_cast<int>(shown.year()), firstYear = st.firstYear;
    const bool hasCurrent = !years || (year >= firstYear && year < firstYear + count);
    for (int i = 0; i < count; ++i) {
        const calendar::Month m = years
                                      ? calendar::Month{std::chrono::year{firstYear + i}, shown.month()}
                                      : calendar::Month{shown.year(), std::chrono::month{static_cast<unsigned>(i) + 1}};
        const int y = static_cast<int>(m.year());
        if (y < 1 || y > 9999) continue;
        const bool selected = m == shown;
        const bool today = m.year() == o.today.year() && (years || m.month() == o.today.month());
        const bool allowed = years ? widgets::yearAllowed(o, y) : widgets::monthAllowed(o, m);
        const std::string label = years ? std::format("{}", y) : o.locale->months[static_cast<std::size_t>(i)];

        const ImVec2 at{p.x + static_cast<float>(i % viewColumns) * cellW,
                        p.y + static_cast<float>(i / viewColumns) * cellH};
        ImGui::SetCursorScreenPos(at);
        ImGui::PushID(i);
        const bool clicked = widgets::viewButton(
            st, hasCurrent ? selected : i == (years ? widgets::firstYearCell(firstYear) : 0), allowed, {cellW, cellH});
        const Interaction in = lastItemInteraction();
        const bool off = !allowed || widgets::itemDisabled();
        ImGui::PopID();
        widgets::notePart(parts, calendar::isoDate(calendar::firstDay(m)).substr(0, years ? 4u : 7u)); // "2026-12"

        const float pillW =
            std::min(std::max(dp(72), draw::measure(TextStyle::BodyLarge, label).x + dp(24)), cellW - dp(4));
        const float pillH = std::min(compactHeight(4), cellH);
        const ImVec2 c{std::round(at.x + cellW * 0.5f), std::round(at.y + cellH * 0.5f)};
        const ImVec2 a{std::round(c.x - pillW * 0.5f), std::round(c.y - pillH * 0.5f)}, b{a.x + pillW, a.y + pillH};
        const float radius = controlRounding(pillH);
        Color fg = s.onSurfaceVariant;
        if (off)
            fg = md::disabledContent();
        else if (selected)
            fg = s.onPrimary;
        else if (today)
            fg = s.primary;
        if (selected)
            draw::fillRoundRect(dl, a, b, radius, off ? md::disabledContainer() : s.primary);
        else if (today)
            draw::strokeRoundRect(dl, a, b, radius, off ? md::disabledContent() : s.primary,
                                  std::max(1.0f, dp(1)));
        if (!off) drawStateLayer(dl, {a, b, radius}, fg, in);
        drawCentered(dl, draw::fitText(TextStyle::BodyLarge, label, pillW - dp(8)), c, fg);
        if (in.focused) focusRing(dl, a, b, radius);
        if (clicked) widgets::showMonth(st, o, m);
    }
}

} // namespace

ImVec2 calendarSize(const CalendarOptions& o) { return calendarLayout(o).size; }

CalendarResult calendar(const char* id, CalendarState& st, const CalendarOptions& o) {
    CalendarResult res;
    // The days, the header's and the popup's actions: one allocation a frame.
    res.parts.reserve(static_cast<std::size_t>(calendar::weekRows * calendar::weekDays) + 12);
    widgets::syncCalendar(st, o);
    const CalendarLayout l = calendarLayout(o);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginGroup();
    ImGui::PushID(id);
    header(st, o, l, p, res.parts);
    const ImVec2 body{p.x, p.y + l.headerH};
    if (st.view == CalendarView::Days)
        days(st, o, l, body, res);
    else
        monthsOrYears(st, o, l, body, res.parts);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(l.size);
    ImGui::EndGroup();
    return res;
}

bool beginPickerPopup(const char* popupId, ImVec2 a, ImVec2 b, float width, float padding, float radius) {
    const Scheme& s = widgets::scheme();
    const float whole = width + 2.0f * padding;
    std::tie(a, b) = widgets::popupAnchor(a, b, whole, dp(popupMargin));
    const widgets::AnchoredPopup anchored = widgets::placeAnchoredPopup(popupId, a, b, whole, dp(4), radius);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, s.surfaceContainerHigh.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {padding, padding});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, radius);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, surfaceOutline());
    const bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the popup's window, the element's
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
    widgets::trackAnchoredPopup(anchored, open);
    if (!open) return false;
    widgets::pushSurface(s.surfaceContainerHigh);
    layout::pushBox(layout::shrinkToFitBox(width, width));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    return true;
}

void endPickerPopup() {
    ImGui::PopStyleVar();
    layout::popBox();
    widgets::popSurface();
    ImGui::EndPopup();
}

float pickerActionsHeight(const calendar::Locale& locale) {
    return NestedControls::current().buttonSize(locale.ok.c_str(), ButtonVariant::Text, {0, 0}, {}).y;
}

PickerActions pickerActions(const calendar::Locale& locale, float width, bool clear, bool okEnabled,
                            std::vector<PickerPart>& parts) {
    PickerActions out;
    const NestedControls& nested = NestedControls::current();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const std::string ok = locale.ok + "##ok", cancel = locale.cancel + "##cancel";
    const auto widthOf = [&](const std::string& label) {
        return nested.buttonSize(label.c_str(), ButtonVariant::Text, {0, 0}, {}).x;
    };
    const float okX = p.x + width - widthOf(ok), cancelX = okX - controlGap() - widthOf(cancel);
    if (clear) {
        out.clear = nested.button((locale.clear + "##clear").c_str(), ButtonVariant::Text, {0, 0}, {});
        widgets::notePart(parts, "clear");
    }
    ImGui::SetCursorScreenPos({cancelX, p.y});
    out.cancel = nested.button(cancel.c_str(), ButtonVariant::Text, {0, 0}, {});
    widgets::notePart(parts, "cancel");
    ImGui::SetCursorScreenPos({okX, p.y});
    if (!okEnabled) ImGui::BeginDisabled();
    out.ok = nested.button(ok.c_str(), ButtonVariant::Text, {0, 0}, {});
    if (!okEnabled) ImGui::EndDisabled();
    widgets::notePart(parts, "ok");
    return out;
}

DatePopupResult datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st, const CalendarOptions& options) {
    DatePopupResult res;
    CalendarOptions o = options;
    const float pad = dp(12), gap = dp(4);
    const ImVec2 room = widgets::popupRoom(dp(popupMargin));
    o.inPopup = true;
    o.width = std::floor(
        std::min(controlHeight(8) * static_cast<float>(calendar::weekDays), std::max(1.0f, room.x - 2.0f * pad)));
    o.maxHeight = std::max(1.0f, room.y - 2.0f * pad - gap - pickerActionsHeight(*o.locale));

    res.open = beginPickerPopup(popupId, a, b, o.width, pad, dp(widgets::shape().large));
    if (res.open && !st.shown) {
        st.pending = o.selected;
        st.calendar = {};
    }
    st.shown = res.open;
    if (!res.open) return res;

    o.selected = st.pending;
    CalendarResult c = calendar("##calendar", st.calendar, o);
    res.parts = std::move(c.parts);
    if (c.picked) st.pending = c.picked;
    ImGui::Dummy({0, gap});
    const bool valid = st.pending && widgets::dayAllowed(o, *st.pending);
    const PickerActions actions = pickerActions(*o.locale, o.width, o.clearable, valid, res.parts);
    if (actions.ok || (c.picked && c.byKeyboard)) res.picked = st.pending;
    res.cleared = actions.clear;
    if (res.picked || res.cleared || actions.cancel) ImGui::CloseCurrentPopup();
    endPickerPopup();
    return res;
}

} // namespace imlui::md
