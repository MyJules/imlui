// The calendar feature's skin interface (docs/extending.md, "Feature looks"): what a skin implements to draw the
// calendar and the date and time fields' popups its own way, CalendarLook, a FeatureLook (imlui.features.linked). The
// skins imlui ships have one each (looks/material.cppm, looks/fluent.cppm, linked when a program has both the calendar
// feature and that skin); a skin without one draws with its base's (imlui_skin(<name> BASE <base>)), else with the
// neutral look (imlui.features.calendar.neutral). The fields themselves are the skin's own text fields
// (TextFieldOptions::opener) with the look's icons (pickerChrome()).
//
// The date model (imlui.calendar: dates, locales, parsing and formatting) and the calendar's state, options and
// results (imlui.controls) stay in the core: Lua's dateLocale() and the OS's date preferences use them without the
// feature. The look shares the namespace imlui::calendar with the model.
export module imlui.features.calendar.look;

import std;

import imgui;
import imlui.controls;
import imlui.features.linked;
import imlui.skin;

export namespace imlui::calendar {

/// The feature's name, what FEATURES takes and what its looks are registered under.
inline constexpr std::string_view featureName = "calendar";

/// The trailing icons of a date field and of a time field (icon names of the skin's pack): what opens the popup.
struct PickerChrome {
    std::string_view dateIcon;
    std::string_view timeIcon;
};

/// How a skin draws the calendar and the pickers' popups. The shared logic (keys, focus, limits, the views' moves) is
/// imlui.widgets.calendar_view's: a look draws the parts.
class CalendarLook : public FeatureLook {
public:
    /// A month's days, with a way to the other months and years, at the cursor as one ImGui item of calendarSize(o).
    /// `st` is the caller's, between frames.
    virtual CalendarResult calendar(const char* id, CalendarState& st, const CalendarOptions& o) const = 0;
    [[nodiscard]] virtual ImVec2 calendarSize(const CalendarOptions& o) const = 0;
    /// The popup `popupId` of a date field whose box is [a, b], when it is open: called every frame, in the ID scope
    /// ImGui::OpenPopup(popupId) was called in. It fits the window, and closes itself once a date is picked.
    virtual DatePopupResult datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                                      const CalendarOptions& o) const = 0;
    /// The same for a time field.
    virtual TimePopupResult timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                                      const TimePopupOptions& o) const = 0;
    /// The fields' trailing icons. Default: none (a field without one isn't typed in: the whole field is a button that
    /// opens its popup).
    [[nodiscard]] virtual PickerChrome pickerChrome() const;
    /// How far calendar() may draw past its item rect (Skin::drawOutset()'s, for the skin test kit). Default: the
    /// active skin's for an icon button (its focus indicator, which the header's buttons and the days draw).
    [[nodiscard]] virtual Outset drawOutset() const;
};

} // namespace imlui::calendar

module :private;

namespace imlui::calendar {

PickerChrome CalendarLook::pickerChrome() const { return {}; }

Outset CalendarLook::drawOutset() const { return skin().drawOutset(ControlKind::IconButton); }

} // namespace imlui::calendar
