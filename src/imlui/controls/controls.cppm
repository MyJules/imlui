// The controls' vocabulary: the variants, options and results a control is drawn with, whatever the skin. The Skin
// interface (imlui.skin.base) takes and returns these, the elements hold them, and each skin's widgets (md:: for
// Material, fluent:: for Fluent) draw them. Their Lua names are in imlui.ui.enum_names.
//
// Below the widgets and the skins (both import it), so it decides no look and imports nothing that draws.
export module imlui.controls;

import std;

import imlui.color;

export namespace imlui {

/// A common button's emphasis; its Lua names ("filled", "tonal", ...) are in imlui.ui.enum_names.
enum class ButtonVariant { Filled, Tonal, Outlined, Text, Elevated, Fab };

/// An icon button's emphasis; its Lua names ("standard", "filled", ...) are in imlui.ui.enum_names.
enum class IconButtonVariant { Standard, Filled, Tonal, Outlined };

/// A chip's kind; its Lua names ("filter", "assist", ...) are in imlui.ui.enum_names.
enum class ChipVariant { Filter, Assist, Suggestion, Input };

/// A card's container style; its Lua names ("elevated", "filled", "outlined") are in imlui.ui.enum_names.
enum class CardVariant { Elevated, Filled, Outlined };

/// A tabs header's style; its Lua names ("primary", "secondary") are in imlui.ui.enum_names. The skin's tabs() take
/// it as `secondary`.
enum class TabsVariant { Primary, Secondary };

/// A top app bar's size and title placement; its Lua names ("small", "center", ...) are in imlui.ui.enum_names. The
/// TopAppBar element draws the bar itself, with the skin's Skin::topAppBarChrome for this variant.
enum class TopAppBarVariant { Small, Center, Medium, Large };

/// How a scroll view shows a touch pulling it past its end; its Lua names ("stretch", "bounce", "none") are in
/// imlui.ui.enum_names. The skin picks one (Skin::overscroll) when the view's `overscroll` is unset.
enum class Overscroll { Stretch, Bounce, None };

/// A window caption button of a TitleBar: minimize, maximize, restore (shown instead of maximize while the window is
/// maximized) or close.
enum class CaptionButton { Minimize, Maximize, Restore, Close };

/// A snackbar's intent (Fluent UI React v9's Toast `intent`): under design "fluent" its icon and the icon's color;
/// Material 3's snackbar has none and ignores it. Its Lua names ("info", "success", ...) are in imlui.ui.enum_names.
enum class ToastIntent { Info, Success, Warning, Error };

/// A tooltip's appearance (Fluent UI React v9's Tooltip `appearance`): `Inverted` is a dark tooltip in both themes
/// under design "fluent"; Material's plain tooltip is already the inverse surface and draws both alike. The renderer
/// reads it from the common `tooltipAppearance` prop ("normal", "inverted").
enum class TooltipAppearance { Normal, Inverted };

/// What a snackbar shows.
struct SnackbarContent {
    std::string_view message{}; ///< the first line(s): Fluent's ToastTitle
    std::string_view body{};    ///< below the message, "" for none: Fluent's ToastBody
    std::string_view action{};  ///< the action's label, "" for none
    ToastIntent intent = ToastIntent::Info;
    bool closeIcon = false;
};

/// What a snackbar did this frame.
struct SnackbarResult {
    bool acted = false;  ///< the action was clicked
    bool closed = false; ///< the close icon was clicked
};

/// One tab of a tabs header.
struct TabInfo {
    std::string label, icon;
};

/// A text field's content and decoration.
struct TextFieldOptions {
    std::string_view label, placeholder, leadingIcon, trailingIcon, supporting;
    bool outlined = false, password = false, multiline = false, readOnly = false, error = false;
    /// resolveSize values (itemWidth): a width of 0 is the natural 280dp, -1 fills (the TextField element passes -1
    /// when its width is unset).
    float width = 0, height = 0;
};

/// What a text field did this frame.
struct TextFieldResult {
    bool changed = false;
    bool accepted = false;        ///< Enter pressed (single line)
    bool committed = false;       ///< the input lost focus (Enter, Tab, a click elsewhere) after an edit
    bool trailingClicked = false; ///< trailing icon clicked
};

/// A dropdown's (combo box's) anchor: a text-field look.
struct DropdownOptions {
    std::string_view label, leadingIcon, supporting;
    bool outlined = false, error = false;
    float width = 0;
};

/// A one- or two-line list item.
struct ListItemOptions {
    std::string_view headline, supporting, leadingIcon, trailingText, trailingIcon;
    bool selected = false;
    float width = -1.0f;
};

/// A line or bar chart's range, kind, size, color and title.
struct ChartOptions {
    float min = 0, max = 1;
    bool autoRange = true;
    bool bars = false;
    bool fill = true;
    float width = -1.0f, height = 0.0f;
    std::optional<Color> color;
    std::string_view title;
};

} // namespace imlui
