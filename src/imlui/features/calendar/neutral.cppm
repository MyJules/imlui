// The calendar feature's neutral look, and the look the calendar and the pickers draw with (calendarLook()). The
// neutral look is what a skin with no calendar look of its own and no base that has one draws with (a skin written from
// scratch, `imlui_skin(<name> ...)` without BASE): it draws only through the active skin and the theme, never in a
// design of its own. Each day, month and year, the header's arrows and its title are the skin's buttons
// (Skin::buttonFace(): the selected one filled, today outlined, the others text buttons, with the skin's hover, press
// and focus ring), while the days stay one tab stop moved through with the arrow keys (widgets::dayGrid). A date
// field's popup is a surface in `surfaceContainerHigh` with the skin's overlay radius; a time field's is the skin's own
// anchored menu, a row per time (Skin::menuItem), `minuteStep` apart (15 minutes by default), scrolled to the selected
// one. The fields take typing in the locale's format (PickerField): their trailing icon is the first of a few
// well-known names the skin's pack has (pickerChrome()); the header's arrows are drawn, as no pack is known.
export module imlui.features.calendar.neutral;

import std;

import imgui;
import imlui.calendar;
import imlui.color;
import imlui.controls;
import imlui.features.calendar.look;
import imlui.features.looks;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.runtime.placement;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.typography;
import imlui.widgets.anchored_popup;
import imlui.widgets.calendar_view;
import imlui.widgets.common;
import imlui.widgets.field;
import imlui.widgets.surface;

export namespace imlui::calendar {

/// The neutral calendar look (see above). Final: a skin that wants its own derives from CalendarLook, or from another
/// skin's look.
class NeutralCalendarLook final : public CalendarLook {
public:
    CalendarResult calendar(const char* id, CalendarState& st, const CalendarOptions& o) const override;
    [[nodiscard]] ImVec2 calendarSize(const CalendarOptions& o) const override;
    /// The calendar in a popup; a day clicked is taken at once (no OK), Clear under it when the field is clearable.
    DatePopupResult datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                              const CalendarOptions& o) const override;
    /// The skin's anchored menu, a row per time `minuteStep` apart (15 minutes when 0), Clear first when clearable.
    TimePopupResult timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                              const TimePopupOptions& o) const override;
    /// The fields' trailing icons: the first name of a few well-known ones the active skin's pack has (a calendar, a
    /// clock, else a chevron for both); none (the field opens as a button, not typed in) when it has none of them.
    [[nodiscard]] PickerChrome pickerChrome() const override;
};

/// The neutral look, one for the program.
[[nodiscard]] const NeutralCalendarLook& neutralCalendarLook();

/// The look the calendar and the pickers draw with: the active skin's (its own, else its base's:
/// imlui.features.looks), else the neutral one.
[[nodiscard]] const CalendarLook& calendarLook();
/// The look the skin registered as `skin` draws them with (its own, a base's, else the neutral one).
[[nodiscard]] const CalendarLook& calendarLookOf(std::string_view skin);

} // namespace imlui::calendar

module :private;

namespace imlui::calendar {

namespace {

constexpr int yearsShown = 12, viewColumns = 3; // the years from their decade's first: the shown one among them
constexpr float popupMargin = 8.0f;             ///< dp, between a popup and the window's edges
constexpr int defaultMinuteStep = 15;           ///< the time list's step when the field has none
constexpr TextStyle textStyle = TextStyle::BodyMedium;

struct Layout {
    float w = 0, headerH = 0, cellW = 0, rowH = 0;
    ImVec2 size;
};

Layout layoutOf(const CalendarOptions& o) {
    Layout l;
    const float cell = dp(o.large ? 48.0f : std::max(32.0f, skin().tokens().controlHeight));
    constexpr float rows = weekRows + 1; // and the weekdays
    l.w = layout::itemWidth(o.width, cell * static_cast<float>(weekDays));
    l.headerH = cell;
    l.rowH = cell;
    if (o.maxHeight > 0)
        l.rowH = std::clamp(std::floor((o.maxHeight - l.headerH) / rows), std::min(cell, dp(24)), cell);
    l.cellW = l.w / static_cast<float>(weekDays);
    l.size = {l.w, l.headerH + rows * l.rowH};
    return l;
}

float radius() { return dp(skin().tokens().controlRadius); }

/// The last item's state, for its overlay.
struct ItemState {
    bool hovered = false, held = false, disabled = false;
};
ItemState lastItem() { return {ImGui::IsItemHovered(), ImGui::IsItemActive(), widgets::itemDisabled()}; }

/// The skin's button face for the last item's `state` over [a, b]; its content color.
Color face(ImDrawList* dl, ImVec2 a, ImVec2 b, float r, ButtonVariant variant, const ItemState& state, bool focused,
           bool disabled) {
    Skin::ButtonFace f;
    f.variant = variant;
    f.hovered = state.hovered;
    f.pressed = state.held;
    f.focused = focused;
    f.disabled = disabled || state.disabled;
    f.radius = r;
    return skin().buttonFace(dl, a, b, f);
}

/// A cell's variant: the selected one filled, today outlined, the others text buttons.
ButtonVariant cellVariant(bool selected, bool today) {
    return selected ? ButtonVariant::Filled : today ? ButtonVariant::Outlined : ButtonVariant::Text;
}

void drawCentered(ImDrawList* dl, std::string_view text, ImVec2 c, Color color) {
    draw::drawTextV(dl, textStyle, std::round(c.x - draw::measure(textStyle, text).x * 0.5f), c.y, color, text);
}

/// A chevron pointing left or right, `size` pixels high, centered at `c`.
void chevron(ImDrawList* dl, ImVec2 c, float size, bool left, Color color) {
    const float h = size * 0.5f, w = size * 0.25f, dx = left ? w : -w;
    const std::array<ImVec2, 3> points{{{c.x + dx, c.y - h}, {c.x - dx, c.y}, {c.x + dx, c.y + h}}};
    dl->AddPolyline(points.data(), static_cast<int>(points.size()), color.u32(), std::max(1.0f, dp(1.5f)));
}

/// A header arrow: a nav button `w` x `h` at `at`, disabled when not `enabled`.
bool arrow(const char* id, ImVec2 at, float w, float h, bool left, bool enabled) {
    ImGui::SetCursorScreenPos(at);
    if (!enabled) ImGui::BeginDisabled();
    const bool clicked = widgets::navButton(id, {w, h});
    const ItemState s = lastItem();
    const bool focused = widgets::focusVisible();
    if (!enabled) ImGui::EndDisabled();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 b{at.x + w, at.y + h};
    const Color content = face(dl, at, b, radius(), ButtonVariant::Text, s, focused, false);
    chevron(dl, {std::round(at.x + w * 0.5f), std::round(at.y + h * 0.5f)}, std::min(h, dp(20)) * 0.5f, left,
            s.disabled ? content : widgets::scheme().onSurfaceVariant);
    return clicked;
}

/// The header: the arrows to the month (the year, the years) before and after, and between them what is shown, a
/// button to the next view (the days, their year's months, the years around).
void header(CalendarState& st, const CalendarOptions& o, const Layout& l, ImVec2 p, std::vector<PickerPart>& parts) {
    const Locale& locale = *o.locale;
    const float arrowW = std::min(l.headerH, l.cellW);
    const float titleW = std::max(1.0f, l.w - 2.0f * arrowW);
    const bool days = st.view == CalendarView::Days, years = st.view == CalendarView::Years;
    const auto can = [&](int by) {
        if (years) return widgets::canMoveYears(st, o, yearsShown, by);
        return widgets::canMove(st, o, days ? by : 12 * by);
    };
    const auto move = [&](int by) {
        if (years)
            widgets::moveYears(st, yearsShown, by);
        else
            widgets::moveMonths(st, o, days ? by : 12 * by);
    };
    const bool canBack = can(-1), canOn = can(1);
    if (arrow("##previous", p, arrowW, l.headerH, true, canBack)) move(-1);
    widgets::notePart(parts, "previous");

    std::string title;
    if (days)
        title = formatDate(firstDay(st.month), locale.monthFormat, locale);
    else if (years)
        title = std::format("{} - {}", std::max(1, st.firstYear), std::min(9999, st.firstYear + yearsShown - 1));
    else
        title = std::format("{}", static_cast<int>(st.month.year()));
    const ImVec2 ta{p.x + arrowW, p.y};
    ImGui::SetCursorScreenPos(ta);
    if (widgets::navButton("##title", {titleW, l.headerH}))
        widgets::showView(st, days ? CalendarView::Months : years ? CalendarView::Days : CalendarView::Years);
    const ItemState s = lastItem();
    const bool focused = widgets::focusVisible();
    widgets::notePart(parts, "title");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 tb{ta.x + titleW, ta.y + l.headerH};
    const Color content = face(dl, ta, tb, radius(), ButtonVariant::Text, s, focused, false);
    const std::string shown = draw::fitText(TextStyle::LabelLarge, title, titleW - dp(8));
    draw::drawTextV(
        dl, TextStyle::LabelLarge, std::round(ta.x + (titleW - draw::measure(TextStyle::LabelLarge, shown).x) * 0.5f),
        ta.y + l.headerH * 0.5f, s.disabled ? content : widgets::scheme().onSurface, shown);

    if (arrow("##next", {p.x + l.w - arrowW, p.y}, arrowW, l.headerH, false, canOn)) move(1);
    widgets::notePart(parts, "next");
}

void days(CalendarState& st, const CalendarOptions& o, const Layout& l, ImVec2 p, CalendarResult& res) {
    const Scheme& s = widgets::scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool dis = widgets::field::scopeDisabled();
    for (int i = 0; i < weekDays; ++i) {
        const auto day = static_cast<std::size_t>((o.locale->firstDayOfWeek + i) % weekDays);
        drawCentered(dl, o.locale->weekdaysNarrow[day],
                     {p.x + (static_cast<float>(i) + 0.5f) * l.cellW, p.y + l.rowH * 0.5f},
                     dis ? widgets::disabledContent() : s.onSurfaceVariant);
    }
    const ImVec2 grid{p.x, p.y + l.rowH};
    ImGui::SetCursorScreenPos(grid);
    const widgets::DayGrid keys = widgets::dayGrid(st, o, {l.w, l.rowH * static_cast<float>(weekRows)});
    res.picked = keys.picked;
    res.byKeyboard = keys.picked.has_value();

    // Square cells as large as the row allows, a pixel apart.
    const float side = std::floor(std::min(l.cellW, l.rowH)) - 2.0f;
    const float r = std::min(radius(), side * 0.5f);
    const CalendarState shown = st; // a click may show another month: from the next frame on
    for (int i = 0; i < weekRows * weekDays; ++i) {
        const int row = i / weekDays, column = i % weekDays;
        const std::optional<widgets::CalendarDay> day = widgets::calendarDay(shown, o, row, column, keys.focused);
        if (!day) continue;
        const ImVec2 at{grid.x + static_cast<float>(column) * l.cellW, grid.y + static_cast<float>(row) * l.rowH};
        ImGui::SetCursorScreenPos(at);
        ImGui::PushID(i);
        if (widgets::dayButton(st, *day, {l.cellW, l.rowH})) res.picked = day->date;
        const ItemState state = lastItem();
        ImGui::PopID();
        widgets::notePart(res.parts, isoDate(day->date));

        const ImVec2 c{std::round(at.x + l.cellW * 0.5f), std::round(at.y + l.rowH * 0.5f)};
        const ImVec2 a{c.x - side * 0.5f, c.y - side * 0.5f}, b{c.x + side * 0.5f, c.y + side * 0.5f};
        const bool off = dis || !day->allowed;
        const ButtonVariant variant = cellVariant(day->selected, day->today);
        Color fg = face(dl, a, b, r, variant, state, day->focused, off);
        if (!off && variant == ButtonVariant::Text) fg = day->outside ? s.onSurfaceVariant : s.onSurface;
        drawCentered(dl, dayLabel(day->date), c, fg);
    }
}

void monthsOrYears(CalendarState& st, const CalendarOptions& o, const Layout& l, ImVec2 p,
                   std::vector<PickerPart>& parts) {
    const Scheme& s = widgets::scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool years = st.view == CalendarView::Years;
    const int count = years ? yearsShown : 12;
    const float cellW = l.w / static_cast<float>(viewColumns);
    const int rows = count / viewColumns; // whole rows: count is a multiple of viewColumns
    const float cellH = (l.size.y - l.headerH) / static_cast<float>(rows);
    const Month shownMonth = st.month;
    const int year = static_cast<int>(shownMonth.year()), firstYear = st.firstYear;
    const bool hasCurrent = !years || (year >= firstYear && year < firstYear + count);
    for (int i = 0; i < count; ++i) {
        const Month m = years ? Month{std::chrono::year{firstYear + i}, shownMonth.month()}
                              : Month{shownMonth.year(), std::chrono::month{static_cast<unsigned>(i) + 1}};
        const int y = static_cast<int>(m.year());
        if (y < 1 || y > 9999) continue;
        const bool selected = m == shownMonth;
        const bool today = m.year() == o.today.year() && (years || m.month() == o.today.month());
        const bool allowed = years ? widgets::yearAllowed(o, y) : widgets::monthAllowed(o, m);
        const std::string label = years ? std::format("{}", y) : o.locale->monthsShort[static_cast<std::size_t>(i)];

        const int column = i % viewColumns, row = i / viewColumns;
        const ImVec2 at{p.x + static_cast<float>(column) * cellW, p.y + static_cast<float>(row) * cellH};
        ImGui::SetCursorScreenPos(at);
        ImGui::PushID(i);
        const bool clicked = widgets::viewButton(
            st, hasCurrent ? selected : i == (years ? widgets::firstYearCell(firstYear) : 0), allowed, {cellW, cellH});
        const ItemState state = lastItem();
        const bool focused = widgets::focusVisible();
        const bool off = !allowed || state.disabled;
        ImGui::PopID();
        widgets::notePart(parts, isoDate(firstDay(m)).substr(0, years ? 4u : 7u)); // "2026" or "2026-12"

        const float inset = dp(2);
        const ImVec2 a{std::round(at.x + inset), std::round(at.y + inset)},
            b{std::round(at.x + cellW - inset), std::round(at.y + cellH - inset)};
        const float r = std::min(radius(), (b.y - a.y) * 0.5f);
        const ButtonVariant variant = cellVariant(selected, today);
        Color fg = face(dl, a, b, r, variant, state, focused, off);
        if (!off && variant == ButtonVariant::Text) fg = s.onSurface;
        drawCentered(dl, draw::fitText(textStyle, label, b.x - a.x - dp(4)),
                     {std::round((a.x + b.x) * 0.5f), std::round((a.y + b.y) * 0.5f)}, fg);
        if (clicked) widgets::showMonth(st, o, m);
    }
}

/// Begins a popup [surfaceContainerHigh, the skin's overlay radius and border] at the field's box [a, b], its content
/// `width` wide inside `padding`, when it is open; endPopup() after it returned true.
bool beginPopup(const char* popupId, ImVec2 a, ImVec2 b, float width, float padding) {
    const Scheme& s = widgets::scheme();
    const SkinTokens& tk = skin().tokens();
    const float whole = width + 2.0f * padding, r = dp(tk.overlayRadius);
    std::tie(a, b) = widgets::popupAnchor(a, b, whole, dp(popupMargin));
    const widgets::AnchoredPopup anchored = widgets::placeAnchoredPopup(popupId, a, b, whole, dp(4), r);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, s.surfaceContainerHigh.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, s.outlineVariant.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {padding, padding});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, r);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, tk.strokeWidth > 0 ? std::max(1.0f, dp(tk.strokeWidth)) : 0.0f);
    const bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the popup's window, the element's
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    widgets::trackAnchoredPopup(anchored, open);
    if (!open) return false;
    widgets::pushSurface(s.surfaceContainerHigh);
    layout::pushBox(layout::shrinkToFitBox(width, width));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    return true;
}

void endPopup() {
    ImGui::PopStyleVar();
    layout::popBox();
    widgets::popSurface();
    ImGui::EndPopup();
}

} // namespace

PickerChrome NeutralCalendarLook::pickerChrome() const {
    static constexpr std::array<std::string_view, 6> dates{"calendar_today", "calendar_month", "event",
                                                           "calendar",       "calendar_ltr",   "date_range"};
    static constexpr std::array<std::string_view, 4> times{"schedule", "access_time", "clock", "time"};
    static constexpr std::array<std::string_view, 5> chevrons{"expand_more", "arrow_drop_down", "chevron_down",
                                                              "keyboard_arrow_down", "chevron_down_small"};
    const std::span<const std::string_view> names = skin().iconNames();
    const auto first = [&](std::span<const std::string_view> wanted) -> std::string_view {
        for (const std::string_view w : wanted)
            if (std::ranges::find(names, w) != names.end()) return w;
        return {};
    };
    const std::string_view chevron = first(chevrons);
    const std::string_view date = first(dates), time = first(times);
    return {date.empty() ? chevron : date, time.empty() ? chevron : time};
}

ImVec2 NeutralCalendarLook::calendarSize(const CalendarOptions& o) const { return layoutOf(o).size; }

CalendarResult NeutralCalendarLook::calendar(const char* id, CalendarState& st, const CalendarOptions& o) const {
    CalendarResult res;
    // The days, the header's and a popup's own: one allocation a frame.
    res.parts.reserve(static_cast<std::size_t>(weekRows * weekDays) + 8);
    widgets::syncCalendar(st, o);
    const Layout l = layoutOf(o);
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

DatePopupResult NeutralCalendarLook::datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                                               const CalendarOptions& options) const {
    DatePopupResult res;
    CalendarOptions o = options;
    const float pad = dp(skin().tokens().gap), gap = dp(4);
    const ImVec2 room = widgets::popupRoom(dp(popupMargin));
    const std::string clear = o.locale->clear + "##clear";
    const float clearH = o.clearable ? gap + skin().buttonSize(clear.c_str(), ButtonVariant::Text, {0, 0}, {}).y : 0.0f;
    o.inPopup = true;
    o.width = 0;
    o.width = std::floor(std::min(calendarSize(o).x, std::max(1.0f, room.x - 2.0f * pad)));
    o.maxHeight = std::max(1.0f, room.y - 2.0f * pad - clearH);

    res.open = beginPopup(popupId, a, b, o.width, pad);
    if (res.open && !st.shown) st.calendar = {};
    st.shown = res.open;
    if (!res.open) return res;
    CalendarResult c = calendar("##calendar", st.calendar, o);
    res.picked = c.picked;
    res.parts = std::move(c.parts);
    if (o.clearable) {
        ImGui::Dummy({0, gap});
        res.cleared = skin().button(clear.c_str(), ButtonVariant::Text, {0, 0}, {});
        widgets::notePart(res.parts, "clear");
    }
    if (res.picked || res.cleared) ImGui::CloseCurrentPopup();
    endPopup();
    return res;
}

TimePopupResult NeutralCalendarLook::timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                                               const TimePopupOptions& o) const {
    TimePopupResult res;
    res.open = skin().beginAnchoredMenu(popupId, a, b, b.x - a.x);
    if (!res.open) return res;
    // Not only when the popup appears: the design may change under an open one.
    const bool appearing = !std::exchange(st.listed, true);
    if (o.clearable) {
        MenuItemOptions row;
        row.label = o.locale->clear;
        if (skin().menuItem("##clear", row)) res.cleared = true;
        widgets::notePart(res.parts, "clear");
    }
    // The rows and their texts are kept while the list is the same (a minute's step has 1440 of them).
    const TimeList& list =
        timeList(o.limits, o.minuteStep > 0 ? o.minuteStep : defaultMinuteStep, *o.locale, o.seconds);
    const std::vector<Time>& times = list.times;
    // The selected time's row, else the first one from where the list starts on, is in view and has the focus.
    const auto from = std::ranges::lower_bound(times, o.selected.value_or(o.initial));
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
            MenuItemOptions row;
            row.label = list.labels[i];
            row.selected = times[i] == o.selected;
            if (skin().menuItem("##time", row)) res.picked = times[i];
            if (i == current && appearing) {
                ImGui::SetItemDefaultFocus();
                ImGui::SetScrollHereY();
            }
            ImGui::PopID();
            widgets::notePart(res.parts, list.names[i]);
        }
    }
    if (res.picked || res.cleared) ImGui::CloseCurrentPopup();
    skin().endAnchoredMenu();
    return res;
}

const NeutralCalendarLook& neutralCalendarLook() {
    static const NeutralCalendarLook look;
    return look;
}

const CalendarLook& calendarLook() { return lookOf<CalendarLook>(featureName, neutralCalendarLook()); }

const CalendarLook& calendarLookOf(std::string_view skin) {
    const auto* look = dynamic_cast<const CalendarLook*>(resolveLook(featureName, skin).look);
    return look ? *look : neutralCalendarLook();
}

} // namespace imlui::calendar
