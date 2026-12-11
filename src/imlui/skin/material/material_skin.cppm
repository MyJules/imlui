// MaterialSkin: the Material 3 look, registered as "material" (`theme { design = "material" }`) with its design
// (material::design(), imlui.skin.material.design). Each control forwards to its md:: widget (src/imlui/skin/material/)
// with tokens() as the widgets' tokens (md::pushTokens()) for the call; the composites the md:: widgets draw (a spin
// box's steppers, a dropdown's menu and rows, a snackbar's close button, a date or time popup's actions) take their
// nested controls from the skin (md::NestedControls), so a subclass overriding iconButton() restyles the steppers.
//
// Not final: a skin that keeps most of Material's look derives from it and overrides what it draws differently (the
// tests' "flat" skin), and links imlui_skin_material (imlui::skin_material).
export module imlui.skin.material.material_skin;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.base;
import imlui.skin.material.bottom_sheet;
import imlui.skin.material.button;
import imlui.skin.material.calendar;
import imlui.skin.material.card;
import imlui.skin.material.chart;
import imlui.skin.material.color_field;
import imlui.skin.material.common;
import imlui.skin.material.design;
import imlui.skin.material.dialog;
import imlui.skin.material.divider;
import imlui.skin.material.dropdown;
import imlui.skin.material.list;
import imlui.skin.material.menu;
import imlui.skin.material.navigation;
import imlui.skin.material.navigation_drawer;
import imlui.skin.material.nested_controls;
import imlui.skin.material.progress;
import imlui.skin.material.selection;
import imlui.skin.material.slider;
import imlui.skin.material.snackbar;
import imlui.skin.material.spin_box;
import imlui.skin.material.table;
import imlui.skin.material.tabs;
import imlui.skin.material.text_field;
import imlui.skin.material.time_popup;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets;

export namespace imlui {

/// The Material 3 skin: every control is Material's md:: widget.
class MaterialSkin : public Skin {
public:
    [[nodiscard]] std::string_view name() const override;
    [[nodiscard]] std::span<const std::string_view> iconNames() const override;
    [[nodiscard]] Outset drawOutset(ControlKind kind) const override;
    /// The md:: widgets' token scope (md::tokenDepth()) and nested controls (md::NestedControls::depth()).
    [[nodiscard]] std::vector<ScopeDepth> scopeDepths() const override;
    void restoreScopes(std::span<const ScopeDepth> depths) const override;
    void focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const override;
    bool button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const override;
    [[nodiscard]] ImVec2 buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                    std::string_view iconName) const override;
    bool iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle, bool selected,
                    std::optional<Color> tint) const override;
    [[nodiscard]] ImVec2 iconButtonSize() const override;
    bool checkbox(const char* label, bool* v, bool mixed) const override;
    [[nodiscard]] ImVec2 checkboxSize(const char* label) const override;
    bool radio(const char* label, bool selected) const override;
    [[nodiscard]] ImVec2 radioSize(const char* label) const override;
    bool switchToggle(const char* label, bool* v, bool withIcons) const override;
    [[nodiscard]] ImVec2 switchSize(const char* label) const override;
    ChipResult chip(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                    bool dismissible) const override;
    [[nodiscard]] ImVec2 chipSize(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                                  bool dismissible) const override;
    bool segmented(const char* id, const std::vector<std::string>& items, int* current, float width,
                   const std::vector<std::string>& icons) const override;
    [[nodiscard]] ImVec2 segmentedSize(const std::vector<std::string>& items, float width) const override;
    bool slider(const char* id, double* v, double vmin, double vmax, double step, float width,
                const char* valueFormat) const override;
    [[nodiscard]] ImVec2 sliderSize(float width) const override;
    void progress(float fraction, float width) const override;
    [[nodiscard]] ImVec2 progressSize(float width) const override;
    void circularProgress(float fraction, float diameter, float thickness) const override;
    [[nodiscard]] ImVec2 circularProgressSize(float diameter) const override;
    void refreshIndicator(ImDrawList* dl, ImVec2 center, float progress, bool spinning) const override;
    [[nodiscard]] float refreshIndicatorSize() const override;
    TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) const override;
    [[nodiscard]] ImVec2 textFieldSize(const TextFieldOptions& o) const override;
    bool spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals, std::string_view label,
                 float width, bool outlined, const FieldOptions& field) const override;
    [[nodiscard]] ImVec2 spinBoxSize(std::string_view label, float width, bool outlined,
                                     const FieldOptions& field) const override;
    bool dropdown(const char* id, const std::vector<std::string>& items, int* current, const DropdownOptions& o,
                  const std::vector<std::string>& icons) const override;
    [[nodiscard]] ImVec2 dropdownSize(const DropdownOptions& o) const override;
    bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                    const FieldOptions& field) const override;
    [[nodiscard]] ImVec2 colorFieldSize(Color c, std::string_view label, float width,
                                        const FieldOptions& field) const override;
    CalendarResult calendar(const char* id, CalendarState& st, const CalendarOptions& o) const override;
    [[nodiscard]] ImVec2 calendarSize(const CalendarOptions& o) const override;
    DatePopupResult datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                              const CalendarOptions& o) const override;
    TimePopupResult timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                              const TimePopupOptions& o) const override;
    bool listItem(const char* id, const ListItemOptions& o) const override;
    [[nodiscard]] ImVec2 listItemSize(const ListItemOptions& o) const override;
    bool expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                  float width) const override;
    [[nodiscard]] ImVec2 expanderSize(std::string_view supporting, float width) const override;
    bool menuItem(const char* id, const MenuItemOptions& o) const override;
    bool beginMenu(const char* label, float minWidth) const override;
    SplitMenuResult beginSplitMenu(const char* label, float minWidth) const override;
    void endMenu() const override;
    bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const override;
    void endAnchoredMenu() const override;
    bool tabs(const char* id, const std::vector<TabInfo>& items, int* current, bool secondary,
              float width) const override;
    [[nodiscard]] ImVec2 tabsSize(const std::vector<TabInfo>& items, bool secondary, float width) const override;
    bool navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                        std::string_view badge, float width) const override;
    [[nodiscard]] ImVec2 navigationItemSize(float width) const override;
    bool navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                           std::string_view badge, float width) const override;
    [[nodiscard]] ImVec2 navigationBarItemSize(float width) const override;
    [[nodiscard]] ImVec2 navigationBarSize(float width) const override;
    bool navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                            std::string_view badge, float width) const override;
    [[nodiscard]] ImVec2 navigationRailItemSize(float width) const override;
    bool beginModalDrawer(const char* id, bool* open, float width) const override;
    void endModalDrawer() const override;
    bool beginCard(const char* id, CardVariant variant, float width, float padding, float height,
                   std::optional<Color> color, float rounding) const override;
    void endCard() const override;
    [[nodiscard]] ImVec2 cardSize(float width, float padding, float height, float contentHeight) const override;
    bool beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) const override;
    void endDialog() const override;
    bool beginBottomSheet(const char* id, bool* open, const BottomSheetOptions& o) const override;
    void endBottomSheet() const override;
    SnackbarResult snackbar(const SnackbarContent& content, float t) const override;
    void tooltip(std::string_view s, TooltipAppearance appearance) const override;
    void divider(float insetStart, float insetEnd, float width) const override;
    [[nodiscard]] ImVec2 dividerSize(float width) const override;
    void verticalDivider(float insetTop, float insetBottom, float height) const override;
    [[nodiscard]] ImVec2 verticalDividerSize(float height) const override;
    void tableHeaderCell(std::string_view text, float rowH, const TableHeaderOptions& o) const override;
    void tableCell(std::string_view text, float rowH, std::optional<Color> color, float align) const override;
    void chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const override;
    [[nodiscard]] ImVec2 chartSize(const ChartOptions& o) const override;
    void brokenImage(ImVec2 a, ImVec2 b, float radius) const override;
    [[nodiscard]] std::optional<Color> applicationBackground() const override;
    [[nodiscard]] WindowChrome windowChrome() const override;
    void windowShadow() const override;
    [[nodiscard]] float scrollViewRounding() const override;
    [[nodiscard]] Overscroll overscroll() const override;
    [[nodiscard]] Color navigationBarColor() const override;
    [[nodiscard]] Color navigationRailColor() const override;
    [[nodiscard]] TopAppBarChrome topAppBarChrome(TopAppBarVariant variant) const override;
    [[nodiscard]] TableChrome tableChrome() const override;
    [[nodiscard]] PickerChrome pickerChrome() const override;
    [[nodiscard]] Color separatorTextColor() const override;
    [[nodiscard]] std::optional<Color> linkColor() const override;
    [[nodiscard]] SnackbarTiming snackbarTiming() const override;
    [[nodiscard]] DialogActionsChrome dialogActionsChrome() const override;
    [[nodiscard]] TitleBarChrome titleBarChrome() const override;
    bool captionButton(const char* id, CaptionButton kind, ImVec2 size, bool active) const override;
    [[nodiscard]] DockChrome dockChrome() const override;
    void dockTab(ImDrawList* dl, const DockTab& tab) const override;
    void dockFloatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const override;

    /// Material's own tokens the md:: widgets draw with, pushed with tokens() (md::look()): the theme's
    /// (material::themeLook(): its design's and its own `tokens` over Material 3's). A subclass overriding it restyles
    /// the state layers, the disabled colors and the ripple of every Material control.
    [[nodiscard]] virtual const material::MaterialLook& look() const;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Makes `t` and `look` the tokens of the md:: widgets the forward calls, for its duration.
class TokenScope {
public:
    TokenScope(const SkinTokens& t, const material::MaterialLook& look) { md::pushTokens(t, look); }
    ~TokenScope() { md::popTokens(); }
    TokenScope(const TokenScope&) = delete;
    TokenScope& operator=(const TokenScope&) = delete;
};

/// Makes `skin` the nested controls (md::NestedControls) of the md:: composite the forward calls, for its duration:
/// the controls the composite draws inside (a spin box's steppers) are the skin's, through its virtual functions.
class NestedScope final : public md::NestedControls {
public:
    explicit NestedScope(const Skin& skin);
    ~NestedScope() override;
    NestedScope(const NestedScope&) = delete;
    NestedScope& operator=(const NestedScope&) = delete;
    NestedScope(NestedScope&&) = delete;
    NestedScope& operator=(NestedScope&&) = delete;

    bool button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const override {
        return m_skin.button(label, variant, size, iconName);
    }
    [[nodiscard]] ImVec2 buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                    std::string_view iconName) const override {
        return m_skin.buttonSize(label, variant, size, iconName);
    }
    bool iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle, bool selected,
                    std::optional<Color> tint) const override {
        return m_skin.iconButton(id, iconName, variant, toggle, selected, tint);
    }
    [[nodiscard]] ImVec2 iconButtonSize() const override { return m_skin.iconButtonSize(); }
    TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) const override {
        return m_skin.textField(id, value, o);
    }
    bool menuItem(const char* id, const MenuItemOptions& o) const override { return m_skin.menuItem(id, o); }
    bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const override {
        return m_skin.beginAnchoredMenu(popupId, a, b, minWidth);
    }
    void endAnchoredMenu() const override { m_skin.endAnchoredMenu(); }

private:
    const Skin& m_skin;
};

NestedScope::NestedScope(const Skin& skin) : m_skin{skin} { md::NestedControls::push(*this); }
NestedScope::~NestedScope() { md::NestedControls::pop(); }

} // namespace

std::string_view MaterialSkin::name() const { return material::designName; }

const material::MaterialLook& MaterialSkin::look() const { return material::themeLook(); }

std::vector<Skin::ScopeDepth> MaterialSkin::scopeDepths() const {
    return {{.name = "md::tokens", .depth = md::tokenDepth()},
            {.name = "md::NestedControls", .depth = md::NestedControls::depth()}};
}

void MaterialSkin::restoreScopes(std::span<const ScopeDepth> depths) const {
    for (const ScopeDepth& d : depths) {
        if (d.name == "md::tokens") md::restoreTokenDepth(d.depth);
        if (d.name == "md::NestedControls") md::NestedControls::restoreDepth(d.depth);
    }
}

Outset MaterialSkin::drawOutset(ControlKind kind) const {
    switch (kind) {
    case ControlKind::Divider:
    case ControlKind::Progress:
    case ControlKind::CircularProgress: return {}; // never focused, no shadow
    default: break;
    }
    // md::focusRing(): focusRingOffset() + focusRingWidth() outside the control, on every side, under this skin's tokens
    // (a theme's or a design's focusStrokeWidth and focusOffset), as the controls draw it.
    const TokenScope scope{tokens(), look()};
    const float ring = md::focusRingWidth() > 0.0f ? md::focusRingOffset() + md::focusRingWidth() : 0.0f;
    Outset out{ring, ring, ring, ring};
    const auto reach = [&out](ImVec4 r) {
        out = {std::max(out.left, r.x), std::max(out.top, r.y), std::max(out.right, r.z), std::max(out.bottom, r.w)};
    };
    switch (kind) {
    // The elevation shadow: a FAB's level 2, a level higher hovered (md::button()).
    case ControlKind::Button: reach(draw::shadowReach(3.0f)); break;
    case ControlKind::Card:
        reach(draw::shadowReach(1.0f));
        break; // an elevated card's (md::beginCard())
    // An outlined field's floating label sits on its top edge, centered on it (md::field).
    case ControlKind::TextField:
    case ControlKind::SpinBox:
    case ControlKind::Dropdown:
    case ControlKind::ColorField: out.top = std::max(out.top, fontPixels(TextStyle::BodySmall) * 0.5f); break;
    default: break;
    }
    return out;
}

std::span<const std::string_view> MaterialSkin::iconNames() const {
    // Material Icons' names, exactly the ones the md:: widgets and this class draw: a checkbox's and a menu's check, a
    // chip's close, a field's reveal pair, the spin buttons, the dropdown and calendar arrows, the list's expanders,
    // the table's sort arrows, the color field's palette and tag, the pickers' icons, the broken image and the caption
    // buttons. The skin test kit checks that a control draws no other; keep it in step when one starts to.
    static constexpr std::array<std::string_view, 21> names{
        "add",           "arrow_downward", "arrow_drop_down", "arrow_drop_up", "arrow_upward",
        "broken_image",  "calendar_today", "check",           "chevron_left",  "chevron_right",
        "close",         "crop_square",    "expand_less",     "expand_more",   "filter_none",
        "palette",       "remove",         "schedule",        "tag",           "visibility",
        "visibility_off"};
    return names;
}

void MaterialSkin::focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const {
    const TokenScope scope{tokens(), look()};
    md::focusRing(dl, a, b, radius);
}

bool MaterialSkin::button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const {
    const TokenScope scope{tokens(), look()};
    return md::button(label, variant, size, iconName);
}
ImVec2 MaterialSkin::buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                std::string_view iconName) const {
    const TokenScope scope{tokens(), look()};
    return md::buttonSize(label, variant, size, iconName);
}
bool MaterialSkin::iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                              bool selected, std::optional<Color> tint) const {
    const TokenScope scope{tokens(), look()};
    return md::iconButton(id, iconName, variant, toggle, selected, tint);
}
ImVec2 MaterialSkin::iconButtonSize() const {
    const TokenScope scope{tokens(), look()};
    return md::iconButtonSize();
}

bool MaterialSkin::checkbox(const char* label, bool* v, bool mixed) const {
    const TokenScope scope{tokens(), look()};
    return md::checkbox(label, v, mixed);
}
ImVec2 MaterialSkin::checkboxSize(const char* label) const {
    const TokenScope scope{tokens(), look()};
    return md::checkboxSize(label);
}
bool MaterialSkin::radio(const char* label, bool selected) const {
    const TokenScope scope{tokens(), look()};
    return md::radio(label, selected);
}
ImVec2 MaterialSkin::radioSize(const char* label) const {
    const TokenScope scope{tokens(), look()};
    return md::radioSize(label);
}
bool MaterialSkin::switchToggle(const char* label, bool* v, bool withIcons) const {
    const TokenScope scope{tokens(), look()};
    return md::switchToggle(label, v, withIcons);
}
ImVec2 MaterialSkin::switchSize(const char* label) const {
    const TokenScope scope{tokens(), look()};
    return md::switchSize(label);
}
ChipResult MaterialSkin::chip(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                              bool dismissible) const {
    const TokenScope scope{tokens(), look()};
    return md::chip(label, selected, variant, leadingIcon, dismissible);
}
ImVec2 MaterialSkin::chipSize(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                              bool dismissible) const {
    const TokenScope scope{tokens(), look()};
    return md::chipSize(label, selected, variant, leadingIcon, dismissible);
}
bool MaterialSkin::segmented(const char* id, const std::vector<std::string>& items, int* current, float width,
                             const std::vector<std::string>& icons) const {
    const TokenScope scope{tokens(), look()};
    return md::segmented(id, items, current, width, icons);
}
ImVec2 MaterialSkin::segmentedSize(const std::vector<std::string>& items, float width) const {
    const TokenScope scope{tokens(), look()};
    return md::segmentedSize(items, width);
}

bool MaterialSkin::slider(const char* id, double* v, double vmin, double vmax, double step, float width,
                          const char* valueFormat) const {
    const TokenScope scope{tokens(), look()};
    return md::slider(id, v, vmin, vmax, step, width, valueFormat);
}
ImVec2 MaterialSkin::sliderSize(float width) const {
    const TokenScope scope{tokens(), look()};
    return md::sliderSize(width);
}
void MaterialSkin::progress(float fraction, float width) const {
    const TokenScope scope{tokens(), look()};
    md::progress(fraction, width);
}
ImVec2 MaterialSkin::progressSize(float width) const {
    const TokenScope scope{tokens(), look()};
    return md::progressSize(width);
}
void MaterialSkin::circularProgress(float fraction, float diameter, float thickness) const {
    const TokenScope scope{tokens(), look()};
    md::circularProgress(fraction, diameter, thickness > 0.0f ? thickness : 4.0f);
}
ImVec2 MaterialSkin::circularProgressSize(float diameter) const {
    const TokenScope scope{tokens(), look()};
    return md::circularProgressSize(diameter);
}
void MaterialSkin::refreshIndicator(ImDrawList* dl, ImVec2 center, float progress, bool spinning) const {
    const TokenScope scope{tokens(), look()};
    md::refreshIndicator(dl, center, progress, spinning);
}
float MaterialSkin::refreshIndicatorSize() const {
    const TokenScope scope{tokens(), look()};
    return md::refreshIndicatorSize();
}

TextFieldResult MaterialSkin::textField(const char* id, std::string& value, const TextFieldOptions& o) const {
    const TokenScope scope{tokens(), look()};
    return md::textField(id, value, o);
}
ImVec2 MaterialSkin::textFieldSize(const TextFieldOptions& o) const {
    const TokenScope scope{tokens(), look()};
    return md::textFieldSize(o);
}
bool MaterialSkin::spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals,
                           std::string_view label, float width, bool outlined, const FieldOptions& field) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens(), look()};
    return md::spinBox(id, v, vmin, vmax, step, decimals, label, width, outlined, field);
}
// Material's label is inside the field: the field options don't change its size (the asterisk is in the label).
ImVec2 MaterialSkin::spinBoxSize(std::string_view label, float width, bool outlined, const FieldOptions&) const {
    const TokenScope scope{tokens(), look()};
    return md::spinBoxSize(label, width, outlined);
}
bool MaterialSkin::dropdown(const char* id, const std::vector<std::string>& items, int* current,
                            const DropdownOptions& o, const std::vector<std::string>& icons) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens(), look()};
    return md::dropdown(id, items, current, o, icons);
}
ImVec2 MaterialSkin::dropdownSize(const DropdownOptions& o) const {
    const TokenScope scope{tokens(), look()};
    return md::dropdownSize(o);
}
bool MaterialSkin::colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                              const FieldOptions& field) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens(), look()};
    return md::colorField(id, c, label, alpha, width, field);
}
ImVec2 MaterialSkin::colorFieldSize(Color c, std::string_view label, float width, const FieldOptions& field) const {
    const TokenScope scope{tokens(), look()};
    return md::colorFieldSize(c, label, width, field);
}

CalendarResult MaterialSkin::calendar(const char* id, CalendarState& st, const CalendarOptions& o) const {
    const TokenScope scope{tokens(), look()};
    return md::calendar(id, st, o);
}
ImVec2 MaterialSkin::calendarSize(const CalendarOptions& o) const {
    const TokenScope scope{tokens(), look()};
    return md::calendarSize(o);
}
DatePopupResult MaterialSkin::datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                                        const CalendarOptions& o) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens(), look()};
    return md::datePopup(popupId, a, b, st, o);
}
TimePopupResult MaterialSkin::timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                                        const TimePopupOptions& o) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens(), look()};
    return md::timePopup(popupId, a, b, st, o);
}
MaterialSkin::PickerChrome MaterialSkin::pickerChrome() const {
    return {.dateIcon = "calendar_today", .timeIcon = "schedule"};
}

bool MaterialSkin::listItem(const char* id, const ListItemOptions& o) const {
    const TokenScope scope{tokens(), look()};
    return md::listItem(id, o);
}
ImVec2 MaterialSkin::listItemSize(const ListItemOptions& o) const {
    const TokenScope scope{tokens(), look()};
    return md::listItemSize(o);
}
bool MaterialSkin::expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                            float width) const {
    const TokenScope scope{tokens(), look()};
    return md::expander(id, title, supporting, open, width);
}
ImVec2 MaterialSkin::expanderSize(std::string_view supporting, float width) const {
    const TokenScope scope{tokens(), look()};
    return md::expanderSize(supporting, width);
}
bool MaterialSkin::menuItem(const char* id, const MenuItemOptions& o) const {
    const TokenScope scope{tokens(), look()};
    return md::menuItem(id, o);
}
SplitMenuResult MaterialSkin::beginSplitMenu(const char* label, float minWidth) const {
    const TokenScope scope{tokens(), look()};
    return md::beginSplitMenu(label, minWidth);
}
bool MaterialSkin::beginMenu(const char* label, float minWidth) const {
    const TokenScope scope{tokens(), look()};
    return md::beginMenu(label, minWidth);
}
void MaterialSkin::endMenu() const {
    const TokenScope scope{tokens(), look()};
    md::endMenu();
}
bool MaterialSkin::beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const {
    const TokenScope scope{tokens(), look()};
    return md::beginAnchoredMenu(popupId, a, b, minWidth);
}
void MaterialSkin::endAnchoredMenu() const {
    const TokenScope scope{tokens(), look()};
    md::endAnchoredMenu();
}

bool MaterialSkin::tabs(const char* id, const std::vector<TabInfo>& items, int* current, bool secondary,
                        float width) const {
    const TokenScope scope{tokens(), look()};
    return md::tabs(id, items, current, secondary, width);
}
ImVec2 MaterialSkin::tabsSize(const std::vector<TabInfo>& items, bool secondary, float width) const {
    const TokenScope scope{tokens(), look()};
    return md::tabsSize(items, secondary, width);
}
bool MaterialSkin::navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                  std::string_view badge, float width) const {
    const TokenScope scope{tokens(), look()};
    return md::navigationItem(id, iconName, label, selected, badge, width);
}
ImVec2 MaterialSkin::navigationItemSize(float width) const {
    const TokenScope scope{tokens(), look()};
    return md::navigationItemSize(width);
}
bool MaterialSkin::navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                     std::string_view badge, float width) const {
    const TokenScope scope{tokens(), look()};
    return md::navigationBarItem(id, iconName, label, selected, badge, width);
}
ImVec2 MaterialSkin::navigationBarItemSize(float width) const {
    const TokenScope scope{tokens(), look()};
    return md::navigationBarItemSize(width);
}
ImVec2 MaterialSkin::navigationBarSize(float width) const {
    const TokenScope scope{tokens(), look()};
    return md::navigationBarSize(width);
}
bool MaterialSkin::navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                      std::string_view badge, float width) const {
    const TokenScope scope{tokens(), look()};
    return md::navigationRailItem(id, iconName, label, selected, badge, width);
}
ImVec2 MaterialSkin::navigationRailItemSize(float width) const {
    const TokenScope scope{tokens(), look()};
    return md::navigationRailItemSize(width);
}
bool MaterialSkin::beginModalDrawer(const char* id, bool* open, float width) const {
    const TokenScope scope{tokens(), look()};
    return md::beginModalDrawer(id, open, width);
}
void MaterialSkin::endModalDrawer() const {
    const TokenScope scope{tokens(), look()};
    widgets::endModalDrawer();
}

bool MaterialSkin::beginCard(const char* id, CardVariant variant, float width, float padding, float height,
                             std::optional<Color> color, float rounding) const {
    const TokenScope scope{tokens(), look()};
    return md::beginCard(id, variant, width, padding, height, color, rounding);
}
void MaterialSkin::endCard() const {
    const TokenScope scope{tokens(), look()};
    widgets::endCard();
}
ImVec2 MaterialSkin::cardSize(float width, float padding, float height, float contentHeight) const {
    const TokenScope scope{tokens(), look()};
    return widgets::cardSize(width, padding, height, contentHeight);
}
bool MaterialSkin::beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) const {
    const TokenScope scope{tokens(), look()};
    return md::beginDialog(title, open, width, heroIcon);
}
void MaterialSkin::endDialog() const {
    const TokenScope scope{tokens(), look()};
    widgets::endDialog();
}
bool MaterialSkin::beginBottomSheet(const char* id, bool* open, const BottomSheetOptions& o) const {
    const TokenScope scope{tokens(), look()};
    return md::beginBottomSheet(id, open, o);
}
void MaterialSkin::endBottomSheet() const {
    const TokenScope scope{tokens(), look()};
    widgets::endBottomSheet();
}
SnackbarResult MaterialSkin::snackbar(const SnackbarContent& content, float t) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens(), look()};
    return md::snackbar(content, t);
}
// Material's plain tooltip is already the inverse surface: both appearances draw it.
void MaterialSkin::tooltip(std::string_view s, TooltipAppearance) const {
    const TokenScope scope{tokens(), look()};
    md::tooltip(s);
}

void MaterialSkin::divider(float insetStart, float insetEnd, float width) const {
    const TokenScope scope{tokens(), look()};
    md::divider(insetStart, insetEnd, width);
}
ImVec2 MaterialSkin::dividerSize(float width) const {
    const TokenScope scope{tokens(), look()};
    return md::dividerSize(width);
}
void MaterialSkin::verticalDivider(float insetTop, float insetBottom, float height) const {
    const TokenScope scope{tokens(), look()};
    md::verticalDivider(insetTop, insetBottom, height);
}
ImVec2 MaterialSkin::verticalDividerSize(float height) const {
    const TokenScope scope{tokens(), look()};
    return md::verticalDividerSize(height);
}
void MaterialSkin::tableHeaderCell(std::string_view text, float rowH, const TableHeaderOptions& o) const {
    const TokenScope scope{tokens(), look()};
    md::tableHeaderCell(text, rowH, o);
}
void MaterialSkin::tableCell(std::string_view text, float rowH, std::optional<Color> color, float align) const {
    const TokenScope scope{tokens(), look()};
    md::tableCell(text, rowH, color, align);
}
void MaterialSkin::chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const {
    const TokenScope scope{tokens(), look()};
    md::chart(id, values, o);
}
ImVec2 MaterialSkin::chartSize(const ChartOptions& o) const {
    const TokenScope scope{tokens(), look()};
    return widgets::chartSize(o);
}
void MaterialSkin::brokenImage(ImVec2 a, ImVec2 b, float radius) const {
    const Scheme& s = widgets::scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw::fillRoundRect(dl, a, b, radius, s.surfaceContainerHighest);
    const float icon = std::min(24.0f, std::min(b.x - a.x, b.y - a.y) / dp(1.0f) * 0.6f);
    draw::drawIcon(dl, "broken_image", {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}, icon, s.onSurfaceVariant);
}

std::optional<Color> MaterialSkin::applicationBackground() const { return std::nullopt; }

MaterialSkin::WindowChrome MaterialSkin::windowChrome() const {
    const Scheme& s = widgets::scheme();
    return {.background = s.surfaceContainerLow,
            .titleBar = s.surfaceContainer,
            .titleBarActive = s.surfaceContainerHigh,
            .border = s.outlineVariant,
            .borderSize = dp(1)};
}

void MaterialSkin::windowShadow() const {}

MaterialSkin::SnackbarTiming MaterialSkin::snackbarTiming() const { return {}; }
MaterialSkin::DialogActionsChrome MaterialSkin::dialogActionsChrome() const {
    return {.gap = dp(24), .spacing = dp(8), .divider = widgets::scheme().outlineVariant, .dividerSize = dp(1)};
}
float MaterialSkin::scrollViewRounding() const { return dp(widgets::shape().medium); }
Overscroll MaterialSkin::overscroll() const { return Overscroll::Stretch; }
Color MaterialSkin::navigationBarColor() const { return widgets::scheme().surfaceContainer; }
Color MaterialSkin::navigationRailColor() const { return widgets::scheme().surface; }

MaterialSkin::TopAppBarChrome MaterialSkin::topAppBarChrome(TopAppBarVariant variant) const {
    const float row = dp(64);
    return {.rowHeight = row,
            .height = variant == TopAppBarVariant::Medium  ? dp(112)
                      : variant == TopAppBarVariant::Large ? dp(152)
                                                           : row,
            .background = widgets::surfaceColor(),
            // Material 3's on-scroll container (what elevation level 2 tints a surface to).
            .scrolledBackground = widgets::scheme().surfaceContainer,
            .title = widgets::scheme().onSurface};
}

MaterialSkin::TableChrome MaterialSkin::tableChrome() const {
    const TokenScope scope{tokens(), look()};
    const Scheme& s = widgets::scheme();
    return {.border = s.outlineVariant,
            .header = s.secondaryContainer,
            .selectedText = s.onSecondaryContainer,
            .cellPaddingX = md::controlPadding(16),
            .headerHeight = md::controlHeight(16),
            .headerHovered = s.onSurface.withAlpha(md::look().hoverOpacity),
            .headerPressed = s.onSurface.withAlpha(md::look().pressedOpacity)};
}

MaterialSkin::TitleBarChrome MaterialSkin::titleBarChrome() const {
    const TokenScope scope{tokens(), look()};
    return {.height = dp(48), .padding = dp(16), .button = md::iconButtonSize(), .buttonGap = 0, .buttonInset = dp(4)};
}

bool MaterialSkin::captionButton(const char* id, CaptionButton kind, ImVec2 /*size*/, bool active) const {
    const TokenScope scope{tokens(), look()};
    const std::string_view icon = kind == CaptionButton::Minimize   ? "remove"
                                  : kind == CaptionButton::Maximize ? "crop_square"
                                  : kind == CaptionButton::Restore  ? "filter_none"
                                                                    : "close";
    const std::optional<Color> tint =
        active ? std::nullopt
               : std::optional<Color>{widgets::scheme().onSurfaceVariant.withAlpha(md::look().disabledContentOpacity)};
    return md::iconButton(id, icon, IconButtonVariant::Standard, false, false, tint);
}

Color MaterialSkin::separatorTextColor() const { return widgets::scheme().onSurfaceVariant; }
std::optional<Color> MaterialSkin::linkColor() const { return std::nullopt; }

MaterialSkin::DockChrome MaterialSkin::dockChrome() const {
    const Scheme& s = widgets::scheme();
    const ImVec4& windowBg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    return {.pane = windowChrome().background,
            .paneRounding = dp(widgets::shape().medium),
            .background = applicationBackground().value_or(Color{windowBg.x, windowBg.y, windowBg.z, windowBg.w}),
            .dockSpace = std::nullopt, // the app's background shows
            .divider = s.outlineVariant,
            .dividerSize = std::max(1.0f, std::round(dp(1))),
            .indicator = s.primary,
            .indicatorSize = std::max(1.0f, std::round(dp(2))),
            .indicatorInset = 0.0f,
            .indicatorRounding = 0.0f,
            .handle = s.primary.withAlpha(0.6f),
            .handleActive = s.primary,
            .handleSize = dp(4),
            .handleLength = dp(40),
            .handleActiveLength = dp(48)};
}

void MaterialSkin::dockTab(ImDrawList* dl, const DockTab& tab) const {
    const TokenScope scope{tokens(), look()};
    const Scheme& s = widgets::scheme();
    const float layer = md::stateLayer(tab.id, tab.hovered, tab.pressed);
    if (layer > 0)
        draw::fillRoundRect(dl, tab.min, tab.max, 0.0f, (tab.selected ? s.primary : s.onSurface).withAlpha(layer));
    const Color fg = tab.selected ? s.onSurface : s.onSurfaceVariant;
    constexpr TextStyle style = TextStyle::TitleSmall;
    // Centered in its room when it fits (ImGui sized the tab for its own font), else cut with an ellipsis.
    const float room = tab.labelMax - tab.labelMin, w = draw::measure(style, tab.label).x;
    const float x = w < room ? std::round(tab.labelMin + (room - w) * 0.5f) : tab.labelMin;
    draw::drawTextFit(dl, style, {x, draw::textTop(style, (tab.min.y + tab.max.y) * 0.5f)}, room, fg, tab.label);
    if (tab.closeButton) {
        const ImVec2 c{(tab.closeMin.x + tab.closeMax.x) * 0.5f, (tab.closeMin.y + tab.closeMax.y) * 0.5f};
        const float side = tab.closeMax.x - tab.closeMin.x;
        if (tab.closeHovered || tab.closePressed)
            draw::fillCircle(dl, c, side * 0.5f + dp(2), s.onSurface.withAlpha(tab.closePressed ? md::look().pressedOpacity : md::look().hoverOpacity));
        draw::drawIcon(dl, "close", c, side / dp(1.0f), fg);
    }
    if (tab.focused) {
        // Inside the tab: its tab bar clips what lies outside.
        const float in = md::focusRingWidth() + md::focusRingOffset();
        md::focusRing(dl, {tab.min.x + in, tab.min.y + in}, {tab.max.x - in, tab.max.y - in}, 0.0f);
    }
}

void MaterialSkin::dockFloatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const {
    const WindowChrome w = windowChrome();
    if (w.borderSize > 0) draw::strokeRoundRect(dl, a, b, radius, w.border, std::max(1.0f, std::round(w.borderSize)));
}

} // namespace imlui
