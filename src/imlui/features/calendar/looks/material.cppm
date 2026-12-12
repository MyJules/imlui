// Material's calendar look (imlui_feature_look(calendar material)): linked into a program that has both the calendar
// feature and the Material skin, or a skin built on it (BASE material). Material 3's docked date picker
// (md::calendar, md::datePopup: imlui.skin.material.calendar) and its time input (md::timePopup), drawn with the
// active MaterialSkin's tokens and look (a subclass's included), else with the theme's Material ones; the controls
// they nest (the popups' actions) are the active skin's, through its virtual functions. A skin built on Material that
// draws the calendar its own way derives from MaterialCalendarLook and registers its own (registerLook()).
export module imlui.features.calendar.looks.material;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.calendar.look;
import imlui.features.linked;
import imlui.skin;
import imlui.skin.material;

export namespace imlui::calendar {

/// Material 3's calendar and pickers (see above): "calendar_today" and "schedule" open them.
class MaterialCalendarLook : public CalendarLook {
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

export namespace imlui::calendar::looks::material {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "calendar", .skin = "material", .make = &make};

} // namespace imlui::calendar::looks::material

module :private;

namespace imlui::calendar {

namespace {

/// Makes the active skin's Material tokens (a MaterialSkin's, its subclass's included; else the theme's) the ones the
/// md:: widgets draw with, for its duration.
class TokenScope {
public:
    TokenScope() {
        if (const auto* m = dynamic_cast<const MaterialSkin*>(&skin()))
            md::pushTokens(m->tokens(), m->look());
        else
            md::pushTokens(skin().tokens(), imlui::material::themeLook());
    }
    ~TokenScope() { md::popTokens(); }
    TokenScope(const TokenScope&) = delete;
    TokenScope& operator=(const TokenScope&) = delete;
};

/// Makes the active skin the nested controls (md::NestedControls) of the md:: composite drawn in its duration: the
/// controls a popup draws inside (its actions) are the skin's, through its virtual functions.
class NestedScope final : public md::NestedControls {
public:
    NestedScope() { md::NestedControls::push(*this); }
    ~NestedScope() override { md::NestedControls::pop(); }
    NestedScope(const NestedScope&) = delete;
    NestedScope& operator=(const NestedScope&) = delete;
    NestedScope(NestedScope&&) = delete;
    NestedScope& operator=(NestedScope&&) = delete;

    bool button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const override {
        return skin().button(label, variant, size, iconName);
    }
    [[nodiscard]] ImVec2 buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                    std::string_view iconName) const override {
        return skin().buttonSize(label, variant, size, iconName);
    }
    bool iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle, bool selected,
                    std::optional<Color> tint) const override {
        return skin().iconButton(id, iconName, variant, toggle, selected, tint);
    }
    [[nodiscard]] ImVec2 iconButtonSize() const override { return skin().iconButtonSize(); }
    TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) const override {
        return skin().textField(id, value, o);
    }
    bool menuItem(const char* id, const MenuItemOptions& o) const override { return skin().menuItem(id, o); }
    bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const override {
        return skin().beginAnchoredMenu(popupId, a, b, minWidth);
    }
    void endAnchoredMenu() const override { skin().endAnchoredMenu(); }
};

} // namespace

CalendarResult MaterialCalendarLook::calendar(const char* id, CalendarState& st, const CalendarOptions& o) const {
    const TokenScope scope;
    return md::calendar(id, st, o);
}
ImVec2 MaterialCalendarLook::calendarSize(const CalendarOptions& o) const {
    const TokenScope scope;
    return md::calendarSize(o);
}
DatePopupResult MaterialCalendarLook::datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                                                const CalendarOptions& o) const {
    const NestedScope nested;
    const TokenScope scope;
    return md::datePopup(popupId, a, b, st, o);
}
TimePopupResult MaterialCalendarLook::timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                                                const TimePopupOptions& o) const {
    const NestedScope nested;
    const TokenScope scope;
    return md::timePopup(popupId, a, b, st, o);
}
PickerChrome MaterialCalendarLook::pickerChrome() const {
    return {.dateIcon = "calendar_today", .timeIcon = "schedule"};
}

} // namespace imlui::calendar

namespace imlui::calendar::looks::material {

std::unique_ptr<FeatureLook> make() { return std::make_unique<MaterialCalendarLook>(); }

} // namespace imlui::calendar::looks::material
