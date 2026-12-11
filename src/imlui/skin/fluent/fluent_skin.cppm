// FluentSkin: the Fluent 2 look (Fluent UI React v9's web flavour, the same on every OS), registered as "fluent"
// (`theme { design = "fluent" }`).
//
// Driven by its tokens (fluent::tokens() with the theme's `tokens` overrides) and its colors (Fluent 2's alias tokens,
// the brand ramp made from the theme's seed or primary, imlui.skin.fluent.colors). The rest of the Fluent design (its
// seed, type ramp, fonts, icons and ImGui style) is imlui.skin.fluent.design, registered with it. Each control it
// draws lives in a module of free functions under src/imlui/skin/fluent/ taking a fluent::Look; the overrides here are
// one-line forwards.
//
// The overrides come in three groups, each in its own delimited section (imports, declarations, forwards), so the
// groups are written in parallel without touching each other's lines: (A) buttons, toggles and ranges, (B) inputs,
// (C) lists, menus, navigation, containers, messages, and the element chrome. Add a group's lines just above its
// "end" marker. See docs/architecture.md, "Adding a Fluent control".
export module imlui.skin.fluent.fluent_skin;

import std;

import imgui;
import imlui.color;
import imlui.skin.base;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.skin.fluent.design;
import imlui.skin.fluent.draw;
import imlui.theme.dpi;
import imlui.theme.skin_tokens;
import imlui.widgets.bottom_sheet;
import imlui.widgets.card;
import imlui.widgets.chart;
import imlui.widgets.text_field;
import imlui.controls;
// ---- (A) buttons, toggles and ranges: imports
import imlui.skin.fluent.button;
import imlui.skin.fluent.chip;
import imlui.skin.fluent.icon_button;
import imlui.skin.fluent.progress;
import imlui.skin.fluent.segmented;
import imlui.skin.fluent.slider;
import imlui.skin.fluent.toggles;
// ---- end (A) imports
// ---- (B) inputs: imports
import imlui.skin.fluent.calendar;
import imlui.skin.fluent.inputs;
// ---- end (B) imports
// ---- (C) lists, menus, navigation, containers, messages, chrome: imports
import imlui.skin.fluent.caption_buttons;
import imlui.skin.fluent.chrome;
// -- (C1) lists, menus, navigation
import imlui.skin.fluent.list;
import imlui.skin.fluent.menu;
import imlui.skin.fluent.navigation;
import imlui.skin.fluent.navigation_drawer;
import imlui.skin.fluent.tabs;
// -- (C2) containers, messages, tables, charts, chrome
import imlui.skin.fluent.card;
import imlui.skin.fluent.chart;
import imlui.skin.fluent.bottom_sheet;
import imlui.skin.fluent.dialog;
import imlui.skin.fluent.divider;
import imlui.skin.fluent.snackbar;
import imlui.skin.fluent.table;
import imlui.skin.fluent.tooltip;
// ---- end (C) imports
// ---- (D) docking: imports
import imlui.skin.fluent.dock;
// ---- end (D) imports

export namespace imlui {

/// The Fluent skin. Subclass it to change its tokens or colors for every Fluent control (override tokens() or
/// colors()), or to draw some controls differently.
class FluentSkin : public Skin {
public:
    [[nodiscard]] std::string_view name() const override;
    /// Fluent UI System Icons' names, the pack "fluent"'s: what its controls draw.
    [[nodiscard]] std::span<const std::string_view> iconNames() const override;

    /// The theme's design's tokens with the theme's `tokens` overrides (designTokens(theme()): fluent::tokens() under
    /// "fluent"), made again when the theme changes.
    [[nodiscard]] const SkinTokens& tokens() const override;
    /// The colors the Fluent controls draw with: fluent::colorsFor(theme()), made again when the theme changes.
    [[nodiscard]] virtual const fluent::Colors& colors() const;
    /// {tokens(), colors()}: what the forwards pass to the Fluent control functions.
    [[nodiscard]] fluent::Look look() const;
    /// Fluent's keyboard focus rectangle (fluent::drawFocusRect()).
    void focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const override;

    // ======== (A) buttons, toggles and ranges ========
    // button, iconButton, checkbox, radio, switchToggle, chip, segmented, slider, progress, circularProgress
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
    // ======== end (A) ========

    // ======== (B) inputs ========
    // textField, spinBox, dropdown, colorField, calendar, datePopup, timePopup (composites: drawn whole, with the
    // core's shared behaviour, imlui.widgets)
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
    /// A calendar, and a combo box's chevron.
    [[nodiscard]] PickerChrome pickerChrome() const override;
    // ======== end (B) ========

    // ======== (C) lists, menus, navigation, containers, messages; element chrome ========
    // listItem, expander, menuItem, beginMenu/beginSplitMenu/endMenu, beginAnchoredMenu/endAnchoredMenu, tabs,
    // navigationItem, navigationBarItem, navigationRailItem, beginModalDrawer/endModalDrawer,
    // beginCard/endCard/cardSize, beginDialog/endDialog, snackbar, tooltip, divider, tableHeaderCell, tableCell, chart;
    // the chrome hooks
    [[nodiscard]] std::optional<Color> applicationBackground() const override;
    [[nodiscard]] WindowChrome windowChrome() const override;
    void windowShadow() const override;
    [[nodiscard]] SnackbarTiming snackbarTiming() const override;
    /// DIALOG_GAP above the actions and between them (v9's DialogBody and DialogActions); no dividers by scrolling
    /// content (v9's DialogContent scrolls between the title and the actions without any).
    [[nodiscard]] DialogActionsChrome dialogActionsChrome() const override;
    [[nodiscard]] float scrollViewRounding() const override;
    /// Fluent shifts the content (the Windows touch rubber band).
    [[nodiscard]] Overscroll overscroll() const override;
    // -- (C1) lists, menus, navigation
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
    [[nodiscard]] Color navigationBarColor() const override;
    [[nodiscard]] Color navigationRailColor() const override;
    // -- (C2) containers, messages, tables, charts, chrome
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
    [[nodiscard]] TopAppBarChrome topAppBarChrome(TopAppBarVariant variant) const override;
    [[nodiscard]] TitleBarChrome titleBarChrome() const override;
    bool captionButton(const char* id, CaptionButton kind, ImVec2 size, bool active) const override;
    [[nodiscard]] TableChrome tableChrome() const override;
    [[nodiscard]] Color separatorTextColor() const override;
    [[nodiscard]] std::optional<Color> linkColor() const override;
    // ======== end (C) ========

    // ======== (D) docking: the dock areas and their tab bars ========
    [[nodiscard]] DockChrome dockChrome() const override;
    void dockTab(ImDrawList* dl, const DockTab& tab) const override;
    void dockFloatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const override;
    // ======== end (D) ========
};

} // namespace imlui

module :private;

namespace imlui {

std::string_view FluentSkin::name() const { return fluent::designName; }

std::span<const std::string_view> FluentSkin::iconNames() const {
    // Each one in the bundled subset at 16, 20 and 24px (tools/fonts/subset_fluent_icons.py reads this list).
    static constexpr std::array<std::string_view, 17> names{
        "arrow_down",    "arrow_up",   "calendar_ltr", "checkmark",      "checkmark_circle", "chevron_down",
        "chevron_right", "chevron_up", "dismiss",      "dismiss_circle", "error_circle",     "eye",
        "eye_off",       "image_off",  "info",         "number_symbol",  "warning"};
    return names;
}
const SkinTokens& FluentSkin::tokens() const { return fluent::themeTokens(); }
const fluent::Colors& FluentSkin::colors() const { return fluent::themeColors(); }
fluent::Look FluentSkin::look() const { return {tokens(), colors()}; }

void FluentSkin::focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const {
    fluent::drawFocusRect(dl, a, b, radius, look());
}

// ======== (A) buttons, toggles and ranges ========
bool FluentSkin::button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const {
    return fluent::button(look(), label, variant, size, iconName);
}
ImVec2 FluentSkin::buttonSize(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const {
    return fluent::buttonSize(look(), label, variant, size, iconName);
}
bool FluentSkin::iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                            bool selected, std::optional<Color> tint) const {
    return fluent::iconButton(look(), id, iconName, variant, toggle, selected, tint);
}
ImVec2 FluentSkin::iconButtonSize() const { return fluent::iconButtonSize(look()); }
bool FluentSkin::checkbox(const char* label, bool* v, bool mixed) const {
    return fluent::checkbox(look(), label, v, mixed);
}
ImVec2 FluentSkin::checkboxSize(const char* label) const { return fluent::checkboxSize(look(), label); }
bool FluentSkin::radio(const char* label, bool selected) const { return fluent::radio(look(), label, selected); }
ImVec2 FluentSkin::radioSize(const char* label) const { return fluent::radioSize(look(), label); }
bool FluentSkin::switchToggle(const char* label, bool* v, bool withIcons) const {
    return fluent::switchToggle(look(), label, v, withIcons);
}
ImVec2 FluentSkin::switchSize(const char* label) const { return fluent::switchSize(look(), label); }
ChipResult FluentSkin::chip(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                            bool dismissible) const {
    return fluent::chip(look(), label, selected, variant, leadingIcon, dismissible);
}
ImVec2 FluentSkin::chipSize(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                            bool dismissible) const {
    return fluent::chipSize(look(), label, selected, variant, leadingIcon, dismissible);
}
bool FluentSkin::segmented(const char* id, const std::vector<std::string>& items, int* current, float width,
                           const std::vector<std::string>& icons) const {
    return fluent::segmented(look(), id, items, current, width, icons);
}
ImVec2 FluentSkin::segmentedSize(const std::vector<std::string>& items, float width) const {
    return fluent::segmentedSize(look(), items, width);
}
bool FluentSkin::slider(const char* id, double* v, double vmin, double vmax, double step, float width,
                        const char* valueFormat) const {
    return fluent::slider(look(), id, v, vmin, vmax, step, width, valueFormat);
}
ImVec2 FluentSkin::sliderSize(float width) const { return fluent::sliderSize(look(), width); }
void FluentSkin::progress(float fraction, float width) const { fluent::progress(look(), fraction, width); }
ImVec2 FluentSkin::progressSize(float width) const { return fluent::progressSize(look(), width); }
void FluentSkin::circularProgress(float fraction, float diameter, float thickness) const {
    fluent::circularProgress(look(), fraction, diameter, thickness);
}
ImVec2 FluentSkin::circularProgressSize(float diameter) const { return fluent::circularProgressSize(look(), diameter); }
void FluentSkin::refreshIndicator(ImDrawList* dl, ImVec2 center, float progress, bool spinning) const {
    fluent::refreshIndicator(look(), dl, center, progress, spinning);
}
float FluentSkin::refreshIndicatorSize() const { return fluent::refreshIndicatorSize(look()); }
// ======== end (A) ========

// ======== (B) inputs ========
TextFieldResult FluentSkin::textField(const char* id, std::string& value, const TextFieldOptions& o) const {
    return fluent::textField(look(), id, value, o);
}
ImVec2 FluentSkin::textFieldSize(const TextFieldOptions& o) const { return fluent::textFieldSize(look(), o); }
bool FluentSkin::spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals,
                         std::string_view label, float width, bool outlined, const FieldOptions& field) const {
    return fluent::spinBox(look(), id, v, vmin, vmax, step, decimals, label, width, outlined, field);
}
ImVec2 FluentSkin::spinBoxSize(std::string_view label, float width, bool outlined, const FieldOptions& field) const {
    return fluent::spinBoxSize(look(), label, width, outlined, field);
}
bool FluentSkin::dropdown(const char* id, const std::vector<std::string>& items, int* current, const DropdownOptions& o,
                          const std::vector<std::string>& icons) const {
    return fluent::dropdown(look(), id, items, current, o, icons);
}
ImVec2 FluentSkin::dropdownSize(const DropdownOptions& o) const { return fluent::dropdownSize(look(), o); }
bool FluentSkin::colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                            const FieldOptions& field) const {
    return fluent::colorField(look(), id, c, label, alpha, width, field);
}
ImVec2 FluentSkin::colorFieldSize(Color c, std::string_view label, float width, const FieldOptions& field) const {
    return fluent::colorFieldSize(look(), c, label, width, field);
}
CalendarResult FluentSkin::calendar(const char* id, CalendarState& st, const CalendarOptions& o) const {
    return fluent::calendar(look(), id, st, o);
}
ImVec2 FluentSkin::calendarSize(const CalendarOptions& o) const { return fluent::calendarSize(look(), o); }
DatePopupResult FluentSkin::datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                                      const CalendarOptions& o) const {
    return fluent::datePopup(look(), popupId, a, b, st, o);
}
TimePopupResult FluentSkin::timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                                      const TimePopupOptions& o) const {
    return fluent::timePopup(look(), popupId, a, b, st, o);
}
Skin::PickerChrome FluentSkin::pickerChrome() const { return {.dateIcon = "calendar_ltr", .timeIcon = "chevron_down"}; }
// ======== end (B) ========

// ======== (C) lists, menus, navigation, containers, messages; element chrome ========
std::optional<Color> FluentSkin::applicationBackground() const { return fluent::applicationBackground(look()); }
Skin::WindowChrome FluentSkin::windowChrome() const { return fluent::windowChrome(look()); }
void FluentSkin::windowShadow() const { fluent::windowShadow(look()); }
Skin::SnackbarTiming FluentSkin::snackbarTiming() const {
    const auto fade = static_cast<double>(fluent::motion::toastFade);
    return {.enterSeconds = fade, .exitSeconds = fade};
}
Skin::DialogActionsChrome FluentSkin::dialogActionsChrome() const {
    return {.gap = dp(fluent::dialogGap), .spacing = dp(fluent::dialogGap), .divider = {}, .dividerSize = 0.0f};
}
float FluentSkin::scrollViewRounding() const { return fluent::scrollViewRounding(look()); }
Overscroll FluentSkin::overscroll() const { return Overscroll::Bounce; }
// -- (C1) lists, menus, navigation
bool FluentSkin::listItem(const char* id, const ListItemOptions& o) const { return fluent::listItem(look(), id, o); }
ImVec2 FluentSkin::listItemSize(const ListItemOptions& o) const { return fluent::listItemSize(look(), o); }
bool FluentSkin::expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                          float width) const {
    return fluent::expander(look(), id, title, supporting, open, width);
}
ImVec2 FluentSkin::expanderSize(std::string_view supporting, float width) const {
    return fluent::expanderSize(look(), supporting, width);
}
bool FluentSkin::menuItem(const char* id, const MenuItemOptions& o) const { return fluent::menuItem(look(), id, o); }
SplitMenuResult FluentSkin::beginSplitMenu(const char* label, float minWidth) const {
    return fluent::beginSplitMenu(look(), label, minWidth);
}
bool FluentSkin::beginMenu(const char* label, float minWidth) const {
    return fluent::beginMenu(look(), label, minWidth);
}
void FluentSkin::endMenu() const { fluent::endMenu(); }
bool FluentSkin::beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const {
    return fluent::beginAnchoredMenu(look(), popupId, a, b, minWidth);
}
void FluentSkin::endAnchoredMenu() const { fluent::endAnchoredMenu(); }
bool FluentSkin::tabs(const char* id, const std::vector<TabInfo>& items, int* current, bool secondary,
                      float width) const {
    return fluent::tabs(look(), id, items, current, secondary, width);
}
ImVec2 FluentSkin::tabsSize(const std::vector<TabInfo>& items, bool secondary, float width) const {
    return fluent::tabsSize(look(), items, secondary, width);
}
bool FluentSkin::navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                std::string_view badge, float width) const {
    return fluent::navigationItem(look(), id, iconName, label, selected, badge, width);
}
ImVec2 FluentSkin::navigationItemSize(float width) const { return fluent::navigationItemSize(look(), width); }
bool FluentSkin::navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                   std::string_view badge, float width) const {
    return fluent::navigationBarItem(look(), id, iconName, label, selected, badge, width);
}
ImVec2 FluentSkin::navigationBarItemSize(float width) const { return fluent::navigationBarItemSize(look(), width); }
ImVec2 FluentSkin::navigationBarSize(float width) const { return fluent::navigationBarSize(look(), width); }
bool FluentSkin::navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                    std::string_view badge, float width) const {
    return fluent::navigationRailItem(look(), id, iconName, label, selected, badge, width);
}
ImVec2 FluentSkin::navigationRailItemSize(float width) const { return fluent::navigationRailItemSize(look(), width); }
bool FluentSkin::beginModalDrawer(const char* id, bool* open, float width) const {
    return fluent::beginModalDrawer(look(), id, open, width);
}
void FluentSkin::endModalDrawer() const { fluent::endModalDrawer(); }
Color FluentSkin::navigationBarColor() const { return fluent::navigationBarColor(look()); }
Color FluentSkin::navigationRailColor() const { return fluent::navigationRailColor(look()); }
// -- (C2) containers, messages, tables, charts, chrome
bool FluentSkin::beginCard(const char* id, CardVariant variant, float width, float padding, float height,
                           std::optional<Color> color, float rounding) const {
    return fluent::beginCard(look(), id, variant, width, padding, height, color, rounding);
}
void FluentSkin::endCard() const { fluent::endCard(look()); }
ImVec2 FluentSkin::cardSize(float width, float padding, float height, float contentHeight) const {
    return fluent::cardSize(look(), width, padding, height, contentHeight);
}
bool FluentSkin::beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) const {
    return fluent::beginDialog(look(), title, open, width, heroIcon);
}
void FluentSkin::endDialog() const { fluent::endDialog(look()); }
bool FluentSkin::beginBottomSheet(const char* id, bool* open, const BottomSheetOptions& o) const {
    return fluent::beginBottomSheet(look(), id, open, o);
}
void FluentSkin::endBottomSheet() const { fluent::endBottomSheet(); }
SnackbarResult FluentSkin::snackbar(const SnackbarContent& content, float t) const {
    return fluent::snackbar(look(), content, t);
}
void FluentSkin::tooltip(std::string_view s, TooltipAppearance appearance) const {
    fluent::tooltip(look(), s, appearance);
}
void FluentSkin::divider(float insetStart, float insetEnd, float width) const {
    fluent::divider(look(), insetStart, insetEnd, width);
}
ImVec2 FluentSkin::dividerSize(float width) const { return fluent::dividerSize(look(), width); }
void FluentSkin::verticalDivider(float insetTop, float insetBottom, float height) const {
    fluent::verticalDivider(look(), insetTop, insetBottom, height);
}
ImVec2 FluentSkin::verticalDividerSize(float height) const { return fluent::verticalDividerSize(look(), height); }
void FluentSkin::tableHeaderCell(std::string_view text, float rowH, const TableHeaderOptions& o) const {
    fluent::tableHeaderCell(look(), text, rowH, o);
}
void FluentSkin::tableCell(std::string_view text, float rowH, std::optional<Color> color, float align) const {
    fluent::tableCell(look(), text, rowH, color, align);
}
void FluentSkin::chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const {
    fluent::chart(look(), id, values, o);
}
ImVec2 FluentSkin::chartSize(const ChartOptions& o) const { return fluent::chartSize(look(), o); }
void FluentSkin::brokenImage(ImVec2 a, ImVec2 b, float radius) const { fluent::brokenImage(look(), a, b, radius); }
Skin::TitleBarChrome FluentSkin::titleBarChrome() const { return fluent::titleBarChrome(look()); }
bool FluentSkin::captionButton(const char* id, CaptionButton kind, ImVec2 size, bool active) const {
    return fluent::captionButton(look(), id, kind, size, active);
}
Skin::TopAppBarChrome FluentSkin::topAppBarChrome(TopAppBarVariant variant) const {
    return fluent::topAppBarChrome(look(), variant);
}
Skin::TableChrome FluentSkin::tableChrome() const { return fluent::tableChrome(look()); }
Color FluentSkin::separatorTextColor() const { return fluent::separatorTextColor(look()); }
std::optional<Color> FluentSkin::linkColor() const { return fluent::linkColor(look()); }
// ======== end (C) ========

// ======== (D) docking ========
Skin::DockChrome FluentSkin::dockChrome() const { return fluent::dockChrome(look()); }
void FluentSkin::dockTab(ImDrawList* dl, const DockTab& tab) const { fluent::dockTab(look(), dl, tab); }
void FluentSkin::dockFloatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const {
    fluent::dockFloatingFrame(look(), dl, a, b, radius);
}
// ======== end (D) ========

} // namespace imlui
