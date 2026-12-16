// The Lua names of the built-in enums that live below the element layer (the controls' vocabulary, the theme's, the
// image's): an EnumNames<E> per enum, so an element property or a function argument of that type reads and
// pushes its names as strings, a script's typo is reported with the names it takes, and the Lua definitions get an
// `---@alias` of the enum's name (the editor completes the names). An enum declared in an element's own module
// (ListView::Position) has its EnumNames there. An enum several elements share that has no lower home is declared
// here too (FieldVariant).
//
// The groups are in delimited sections, so they are written in parallel without touching each other's lines:
// (A) controls, (B) inputs, text and data, (C) layout and theme. Add a group's lines just above its "end" marker.
export module imlui.ui.enum_names;

import std;

import imlui.types.lua_convert;
// ---- (A) controls: imports
import imlui.controls;
// ---- end (A)
// ---- (B) inputs, text and data: imports
import imlui.image.fill_mode;
import imlui.theme.typography;
// ---- end (B)
// ---- (C) layout and theme: imports
import imlui.theme.theme;
import imlui.types.props;
import imlui.runtime.animation;
import imlui.ui.size_class;
// ---- end (C)

// -- Button
template <>
struct imlui::EnumNames<imlui::ButtonVariant> {
    static constexpr std::string_view name = "ButtonVariant";
    static constexpr std::string_view doc = "A Button's emphasis.";
    static constexpr std::pair<imlui::ButtonVariant, std::string_view> values[] = {
        {imlui::ButtonVariant::Filled, "filled"},     {imlui::ButtonVariant::Tonal, "tonal"},
        {imlui::ButtonVariant::Outlined, "outlined"}, {imlui::ButtonVariant::Text, "text"},
        {imlui::ButtonVariant::Elevated, "elevated"}, {imlui::ButtonVariant::Fab, "fab"},
    };
};

// ---- (A) controls
// -- IconButton
template <>
struct imlui::EnumNames<imlui::IconButtonVariant> {
    static constexpr std::string_view name = "IconButtonVariant";
    static constexpr std::string_view doc = "An IconButton's emphasis.";
    static constexpr std::pair<imlui::IconButtonVariant, std::string_view> values[] = {
        {imlui::IconButtonVariant::Standard, "standard"},
        {imlui::IconButtonVariant::Filled, "filled"},
        {imlui::IconButtonVariant::Tonal, "tonal"},
        {imlui::IconButtonVariant::Outlined, "outlined"},
    };
};

// -- Card
template <>
struct imlui::EnumNames<imlui::CardVariant> {
    static constexpr std::string_view name = "CardVariant";
    static constexpr std::string_view doc = "A Card's container style.";
    static constexpr std::pair<imlui::CardVariant, std::string_view> values[] = {
        {imlui::CardVariant::Elevated, "elevated"},
        {imlui::CardVariant::Filled, "filled"},
        {imlui::CardVariant::Outlined, "outlined"},
    };
};

// -- Chip
template <>
struct imlui::EnumNames<imlui::ChipVariant> {
    static constexpr std::string_view name = "ChipVariant";
    static constexpr std::string_view doc = "A Chip's kind: only a filter chip toggles.";
    static constexpr std::pair<imlui::ChipVariant, std::string_view> values[] = {
        {imlui::ChipVariant::Filter, "filter"},
        {imlui::ChipVariant::Assist, "assist"},
        {imlui::ChipVariant::Suggestion, "suggestion"},
        {imlui::ChipVariant::Input, "input"},
    };
};

// -- TabBar
template <>
struct imlui::EnumNames<imlui::TabsVariant> {
    static constexpr std::string_view name = "TabBarVariant";
    static constexpr std::string_view doc = "A TabBar's style.";
    static constexpr std::pair<imlui::TabsVariant, std::string_view> values[] = {
        {imlui::TabsVariant::Primary, "primary"},
        {imlui::TabsVariant::Secondary, "secondary"},
    };
};

// -- TopAppBar
template <>
struct imlui::EnumNames<imlui::TopAppBarVariant> {
    static constexpr std::string_view name = "TopAppBarVariant";
    static constexpr std::string_view doc = "A TopAppBar's size and title placement.";
    static constexpr std::pair<imlui::TopAppBarVariant, std::string_view> values[] = {
        {imlui::TopAppBarVariant::Small, "small"},
        {imlui::TopAppBarVariant::Center, "center"},
        {imlui::TopAppBarVariant::Medium, "medium"},
        {imlui::TopAppBarVariant::Large, "large"},
    };
};

// -- Snackbar
template <>
struct imlui::EnumNames<imlui::ToastIntent> {
    static constexpr std::string_view name = "ToastIntent";
    static constexpr std::string_view doc =
        "A snackbar's intent: its icon and color under design \"fluent\" (Material ignores it).";
    static constexpr std::pair<imlui::ToastIntent, std::string_view> values[] = {
        {imlui::ToastIntent::Info, "info"},
        {imlui::ToastIntent::Success, "success"},
        {imlui::ToastIntent::Warning, "warning"},
        {imlui::ToastIntent::Error, "error"},
    };
};

// -- ScrollView
template <>
struct imlui::EnumNames<imlui::Overscroll> {
    static constexpr std::string_view name = "Overscroll";
    static constexpr std::string_view doc =
        "How a scroll view shows a finger pulling it past its end: stretching its content, shifting it, or not at all.";
    static constexpr std::pair<imlui::Overscroll, std::string_view> values[] = {{imlui::Overscroll::Stretch, "stretch"},
                                                                                {imlui::Overscroll::Bounce, "bounce"},
                                                                                {imlui::Overscroll::None, "none"}};
};
template <>
struct imlui::EnumNames<imlui::Scrollbars> {
    static constexpr std::string_view name = "Scrollbars";
    static constexpr std::string_view doc =
        "How a scrolling view shows that it scrolls: scrollbars in a gutter of their own, a thin thumb over its edge "
        "only while it scrolls (a phone's), or nothing.";
    static constexpr std::pair<imlui::Scrollbars, std::string_view> values[] = {
        {imlui::Scrollbars::Bars, "bars"}, {imlui::Scrollbars::Overlay, "overlay"}, {imlui::Scrollbars::None, "none"}};
};
// ---- end (A)

// ---- (B) inputs, text and data
export namespace imlui {

/// The container style of the text-field-like inputs (TextField, TextArea, ComboBox, SpinBox).
enum class FieldVariant { Filled, Outlined };

} // namespace imlui

// -- TextField, TextArea, ComboBox, SpinBox
template <>
struct imlui::EnumNames<imlui::FieldVariant> {
    static constexpr std::string_view name = "FieldVariant";
    static constexpr std::string_view doc = "A text field's container: filled or outlined.";
    static constexpr std::pair<imlui::FieldVariant, std::string_view> values[] = {
        {imlui::FieldVariant::Filled, "filled"},
        {imlui::FieldVariant::Outlined, "outlined"},
    };
};

// -- TextField, TextArea, ComboBox, SpinBox, ColorPicker, DatePicker, TimePicker (imlui.controls)
template <>
struct imlui::EnumNames<imlui::LabelPosition> {
    static constexpr std::string_view name = "LabelPosition";
    static constexpr std::string_view doc = "Where a field's label goes: above it, or at its side.";
    static constexpr std::pair<imlui::LabelPosition, std::string_view> values[] = {
        {imlui::LabelPosition::Top, "top"},
        {imlui::LabelPosition::Side, "side"},
    };
};

// -- Image
template <>
struct imlui::EnumNames<imlui::FillMode> {
    static constexpr std::string_view name = "FillMode";
    static constexpr std::string_view doc = "How an Image fills its size when the aspect ratios differ.";
    static constexpr std::pair<imlui::FillMode, std::string_view> values[] = {
        {imlui::FillMode::Stretch, "stretch"},
        {imlui::FillMode::Fit, "fit"},
        {imlui::FillMode::Crop, "crop"},
        {imlui::FillMode::Tile, "tile"},
        {imlui::FillMode::Fit, "preserveAspectFit"}, // QML's names
        {imlui::FillMode::Crop, "preserveAspectCrop"},
    };
};

// -- Text, ui.textSize, the Canvas painter's text
template <>
struct imlui::EnumNames<imlui::TextStyle> {
    static constexpr std::string_view name = "TextStyle";
    static constexpr std::string_view doc =
        "A text style: a role of the type scale, whose font and sizes are the design's.";
    static constexpr std::pair<imlui::TextStyle, std::string_view> values[] = {
        {imlui::TextStyle::DisplayLarge, "displayLarge"},     {imlui::TextStyle::DisplayMedium, "displayMedium"},
        {imlui::TextStyle::DisplaySmall, "displaySmall"},     {imlui::TextStyle::HeadlineLarge, "headlineLarge"},
        {imlui::TextStyle::HeadlineMedium, "headlineMedium"}, {imlui::TextStyle::HeadlineSmall, "headlineSmall"},
        {imlui::TextStyle::TitleLarge, "titleLarge"},         {imlui::TextStyle::TitleMedium, "titleMedium"},
        {imlui::TextStyle::TitleSmall, "titleSmall"},         {imlui::TextStyle::BodyLarge, "bodyLarge"},
        {imlui::TextStyle::BodyMedium, "bodyMedium"},         {imlui::TextStyle::BodySmall, "bodySmall"},
        {imlui::TextStyle::LabelLarge, "labelLarge"},         {imlui::TextStyle::LabelMedium, "labelMedium"},
        {imlui::TextStyle::LabelSmall, "labelSmall"},
    };
    static_assert(std::size(values) == static_cast<std::size_t>(imlui::TextStyle::Count), "a name per style");
};

// -- TextField, TextArea: the on-screen keyboard (imlui.input.keyboard, through imlui.controls)
template <>
struct imlui::EnumNames<imlui::keyboard::InputType> {
    static constexpr std::string_view name = "InputType";
    static constexpr std::string_view doc = "The kind of text a field takes, which picks a phone's keyboard.";
    static constexpr std::pair<imlui::keyboard::InputType, std::string_view> values[] = {
        {imlui::keyboard::InputType::Text, "text"},       {imlui::keyboard::InputType::Number, "number"},
        {imlui::keyboard::InputType::Decimal, "decimal"}, {imlui::keyboard::InputType::Email, "email"},
        {imlui::keyboard::InputType::Url, "url"},         {imlui::keyboard::InputType::Phone, "phone"},
    };
};

template <>
struct imlui::EnumNames<imlui::keyboard::Capitalize> {
    static constexpr std::string_view name = "Capitalize";
    static constexpr std::string_view doc = "Which letters a phone's keyboard capitalizes as it types.";
    static constexpr std::pair<imlui::keyboard::Capitalize, std::string_view> values[] = {
        {imlui::keyboard::Capitalize::None, "none"},
        {imlui::keyboard::Capitalize::Sentences, "sentences"},
        {imlui::keyboard::Capitalize::Words, "words"},
        {imlui::keyboard::Capitalize::Characters, "characters"},
    };
};

template <>
struct imlui::EnumNames<imlui::keyboard::ImeAction> {
    static constexpr std::string_view name = "ImeAction";
    static constexpr std::string_view doc = "A phone keyboard's action key, which accepts the field.";
    static constexpr std::pair<imlui::keyboard::ImeAction, std::string_view> values[] = {
        {imlui::keyboard::ImeAction::Done, "done"},     {imlui::keyboard::ImeAction::Next, "next"},
        {imlui::keyboard::ImeAction::Search, "search"}, {imlui::keyboard::ImeAction::Go, "go"},
        {imlui::keyboard::ImeAction::Send, "send"},
    };
};
// ---- end (B)

// ---- (C) layout and theme
// -- the stacks' `align` (Column, Card, ScrollView, Window, Dialog, ...) and Text's
template <>
struct imlui::EnumNames<imlui::Align> {
    static constexpr std::string_view name = "Align";
    static constexpr std::string_view doc = "Where each child (a Text: its line) goes across the width.";
    static constexpr std::pair<imlui::Align, std::string_view> values[] = {
        {imlui::Align::Start, "start"}, {imlui::Align::Center, "center"}, {imlui::Align::End, "end"}};
};

// -- the direction of RadioGroup, Divider and KeyHints (`orientation`)
template <>
struct imlui::EnumNames<imlui::Orientation> {
    static constexpr std::string_view name = "Orientation";
    static constexpr std::string_view doc = "The direction a layout runs in.";
    static constexpr std::pair<imlui::Orientation, std::string_view> values[] = {
        {imlui::Orientation::Horizontal, "horizontal"}, {imlui::Orientation::Vertical, "vertical"}};
};

// -- the theme's `preset`
template <>
struct imlui::EnumNames<imlui::ThemePreset> {
    static constexpr std::string_view name = "ThemePreset";
    static constexpr std::string_view doc =
        "How ImGui's own style is set: from the design and the scheme, or a stock ImGui style.";
    static constexpr std::pair<imlui::ThemePreset, std::string_view> values[] = {
        {imlui::ThemePreset::Design, "design"},
        {imlui::ThemePreset::ImguiDark, "imgui-dark"},
        {imlui::ThemePreset::ImguiLight, "imgui-light"},
        {imlui::ThemePreset::ImguiClassic, "imgui-classic"},
    };
};

// -- an animation's easing (motion::tween): the names are motion::easingNames, which C++ reads too
// (motion::easingByName)
template <>
struct imlui::EnumNames<imlui::motion::Easing> {
    static constexpr std::string_view name = "Easing";
    static constexpr std::string_view doc = "An animation's curve: the progress drawn over its duration.";
    static constexpr const auto& values = imlui::motion::easingNames;
};

// -- a Material 3 window size class (NavigationSuite's drawerFrom): the names sizeClass() returns
template <>
struct imlui::EnumNames<imlui::SizeClass> {
    static constexpr std::string_view name = "SizeClass";
    static constexpr std::string_view doc = "A window size class, by width: compact < 600dp, medium < 840, "
                                            "expanded < 1200, large < 1600, extraLarge.";
    static constexpr std::pair<imlui::SizeClass, std::string_view> values[] = {
        {imlui::SizeClass::Compact, "compact"},       {imlui::SizeClass::Medium, "medium"},
        {imlui::SizeClass::Expanded, "expanded"},     {imlui::SizeClass::Large, "large"},
        {imlui::SizeClass::ExtraLarge, "extraLarge"},
    };
};
// ---- end (C)
