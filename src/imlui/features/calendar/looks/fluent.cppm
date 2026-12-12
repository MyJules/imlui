// Fluent's calendar look (imlui_feature_look(calendar fluent)): linked into a program that has both the calendar
// feature and the Fluent skin, or a skin built on it (BASE fluent). Fluent 2's CalendarCompat in a flyout and its time
// list (fluent::calendar, fluent::datePopup, fluent::timePopup: imlui.skin.fluent.calendar), drawn with the active
// FluentSkin's colors and tokens (a subclass's included), else with the theme's Fluent ones.
export module imlui.features.calendar.looks.fluent;

import std;

import imgui;
import imlui.controls;
import imlui.features.calendar.look;
import imlui.features.linked;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.calendar;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;

export namespace imlui::calendar {

/// Fluent 2's calendar and pickers (see above): "calendar_ltr" and "chevron_down" open them.
class FluentCalendarLook : public CalendarLook {
public:
    CalendarResult calendar(const char* id, CalendarState& st, const CalendarOptions& o) const override;
    [[nodiscard]] ImVec2 calendarSize(const CalendarOptions& o) const override;
    DatePopupResult datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                              const CalendarOptions& o) const override;
    TimePopupResult timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                              const TimePopupOptions& o) const override;
    [[nodiscard]] PickerChrome pickerChrome() const override;
};

} // namespace imlui::calendar

export namespace imlui::calendar::looks::fluent {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "calendar", .skin = "fluent", .make = &make};

} // namespace imlui::calendar::looks::fluent

module :private;

namespace imlui::calendar {

namespace {

/// The active skin's Fluent look: a FluentSkin's (its subclass's colors and tokens), else the theme's Fluent ones (a
/// skin built on Fluent's looks that isn't a FluentSkin).
imlui::fluent::Look activeFluentLook() {
    if (const auto* fluentSkin = dynamic_cast<const FluentSkin*>(&skin())) return fluentSkin->look();
    return {imlui::fluent::themeTokens(), imlui::fluent::themeColors()};
}

} // namespace

CalendarResult FluentCalendarLook::calendar(const char* id, CalendarState& st, const CalendarOptions& o) const {
    return imlui::fluent::calendar(activeFluentLook(), id, st, o);
}
ImVec2 FluentCalendarLook::calendarSize(const CalendarOptions& o) const {
    return imlui::fluent::calendarSize(activeFluentLook(), o);
}
DatePopupResult FluentCalendarLook::datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                                              const CalendarOptions& o) const {
    return imlui::fluent::datePopup(activeFluentLook(), popupId, a, b, st, o);
}
TimePopupResult FluentCalendarLook::timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                                              const TimePopupOptions& o) const {
    return imlui::fluent::timePopup(activeFluentLook(), popupId, a, b, st, o);
}
PickerChrome FluentCalendarLook::pickerChrome() const {
    return {.dateIcon = "calendar_ltr", .timeIcon = "chevron_down"};
}

} // namespace imlui::calendar

namespace imlui::calendar::looks::fluent {

std::unique_ptr<FeatureLook> make() { return std::make_unique<FluentCalendarLook>(); }

} // namespace imlui::calendar::looks::fluent
