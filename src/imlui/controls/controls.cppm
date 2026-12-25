// The controls' vocabulary: the variants, options and results a control is drawn with, whatever the skin. The Skin
// interface (imlui.skin.base) takes and returns these, the elements hold them, and each skin's widgets (the add-on
// skins': Material's, Fluent's, an app's) draw them. Their Lua names are in imlui.ui.enum_names.
//
// Below the widgets and the skins (both import it), so it decides no look and imports nothing that draws.
export module imlui.controls;

import std;

import imlui.calendar;
import imlui.color;
export import imlui.controls.styled_line;
export import imlui.input.keyboard;
import imlui.text.edit_buffer;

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

/// How a scrolling view shows that it scrolls; its Lua names ("bars", "overlay", "none") are in imlui.ui.enum_names.
/// Unset is the ApplicationWindow's (imlui.ui.scroll_indicator), bars when it has none.
enum class Scrollbars { Bars, Overlay, None };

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

/// A bottom sheet's layout options.
struct BottomSheetOptions {
    float maxWidth = 640.0f; ///< dp; the sheet is centered when the window is wider
    float padding = 16.0f;   ///< dp, around the content (below the handle strip when it has one)
    bool dragHandle = true;  ///< draws the handle in a 48dp strip at the sheet's top
};

/// What a snackbar shows.
struct SnackbarContent {
    std::string_view message{}; ///< the first line(s): Fluent's ToastTitle
    std::string_view body{};    ///< below the message, "" for none: Fluent's ToastBody
    std::string_view action{};  ///< the action's label, "" for none
    ToastIntent intent = ToastIntent::Info;
    bool closeIcon = false;
};

/// Where a control drew something, in ImGui's screen pixels. Empty (no width or height): not drawn.
struct DrawnRect {
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
    [[nodiscard]] constexpr bool empty() const { return width <= 0.0f || height <= 0.0f; }
};

/// What a snackbar did this frame, and where it drew its parts: the element records them, so UI tests find the bar
/// and click its action (rectOf(snackbar, "action")). A skin that leaves them empty leaves the snackbar unfound.
struct SnackbarResult {
    bool acted = false;  ///< the action was clicked
    bool closed = false; ///< the close icon was clicked
    DrawnRect bar;       ///< the bar
    DrawnRect action;    ///< the action button, empty without an action
    DrawnRect close;     ///< the close icon button, empty without one
};

/// One tab of a tabs header.
struct TabInfo {
    std::string label, icon;
};

/// How a number shows as text (a slider's value label).
struct ValueFormat {
    /// `format`: a printf format with one floating conversion ("%.1f dB"); "" or null: no text.
    ValueFormat(const char* format) : printf{format ? format : ""} {}
    /// `text` makes the text; where it gives none, `format` does.
    ValueFormat(const char* format, std::function<std::optional<std::string>(double)> text)
        : printf{format ? format : ""}, text{std::move(text)} {}

    const char* printf;
    std::function<std::optional<std::string>(double)> text;
};

/// What a chip did this frame.
struct ChipResult {
    bool clicked = false;   ///< the chip itself (not its dismiss button) was clicked or activated
    bool dismissed = false; ///< a dismissible chip's dismiss button was clicked, or Delete / Backspace pressed on it
};

/// Where a labeled field's label goes.
enum class LabelPosition {
    Top,  ///< above the control (Material: floating in it)
    Side, ///< at the left of the control, in a column a third of the field's width (v9's Field
          ///< `orientation="horizontal"`). Material's label sits in the field, so the Material skin ignores it.
};

/// A labeled field's label options, the same for every field (text field, spin box, dropdown, color field).
struct FieldOptions {
    /// Marks the label as required: an asterisk after it (Fluent: v9's red one, Material: in the label's color).
    bool required = false;
    LabelPosition labelPosition = LabelPosition::Top;
};

/// A text field that opens something below it (a calendar, a list of times), by its trailing icon and the Down key.
enum class FieldOpener {
    None,   ///< a plain text field
    Typed,  ///< the text is typed in
    Button, ///< the text isn't typed in: the whole field is a button that opens (not editable, or touched)
};

/// How a text field being edited takes a value set from elsewhere (TextFieldOptions::reload).
enum class FieldReload {
    None,      ///< it keeps its own text while it is edited
    SelectAll, ///< shown, all of it selected
    KeepCaret, ///< shown, the caret where it was (at most at the end), nothing selected
};

/// What a text field keeps of its editing for as long as it lives (TextFieldOptions::session): the editor's buffer
/// (its text, selection and undo history), made by the editor when the field is first edited, or by its owner. The
/// editor edits it in place of a buffer of its own, so the history and the selection outlive the editing.
struct TextEditSession {
    std::shared_ptr<text::EditBuffer> buffer;
    /// The owner selected while the field wasn't edited: its next activation that isn't a click keeps that selection
    /// (a single line isn't all selected). The editor clears it when the field activates.
    bool keepSelection = false;
};

/// A text field's content and decoration.
struct TextFieldOptions {
    std::string_view label, placeholder, leadingIcon, trailingIcon, supporting;
    FieldOptions field;
    bool outlined = false, password = false, multiline = false, readOnly = false, error = false;
    /// Several lines: long lines wrap at the field's width; false: they scroll sideways.
    bool wrap = true;
    /// resolveSize values (itemWidth): a width of 0 is the natural 280dp, -1 fills (the TextField element passes -1
    /// when its width is unset).
    float width = 0, height = 0;
    /// The on-screen keyboard it asks for while it is edited (its type, capitalization, autocorrection, action key).
    /// The input (widgets::textFieldInput) sets password, passwordVisible and multiline from the options above.
    keyboard::Options keyboard;
    /// A single line: the plain arrow keys (no modifier, repeats too) are reported in TextFieldResult::arrow instead of
    /// moving the caret or the keyboard focus.
    bool arrowKeys = false;
    /// A single line that opens something below: reported in TextFieldResult::opened. `open`: it is open now, and the
    /// field looks focused.
    FieldOpener opener = FieldOpener::None;
    bool open = false;
    /// The value was set from elsewhere: shown even while the field is being edited, which otherwise keeps its own
    /// text (and writes it back as an edit on every frame).
    FieldReload reload = FieldReload::None;
    /// A single line whose text doesn't fit: its end shows while it isn't edited, not its start (a path). The terminal
    /// skin's alone.
    bool showEnd = false;
    /// At most this many characters (code points) typed or pasted; unset: no limit.
    std::optional<std::uint32_t> maxLength;
    /// Whether a character typed or pasted may go in; empty: all may. Called only during the skin's call.
    std::function<bool(char32_t)> filter;
    /// Where the field keeps its editing between editings (TextEditSession); null: the editor's own, for a while.
    TextEditSession* session = nullptr;
};

/// An arrow key, by its direction.
enum class ArrowKey { None, Left, Right, Up, Down };

/// What a text field did this frame.
struct TextFieldResult {
    bool changed = false;
    bool accepted = false;           ///< Enter pressed (a single line's)
    bool canceled = false;           ///< Escape pressed while it was edited, which ended the editing
    bool committed = false;          ///< the input lost focus (Enter, Tab, a click elsewhere) after an edit
    bool trailingClicked = false;    ///< trailing icon clicked
    bool active = false;             ///< being edited (the on-screen keyboard keeps the field in view)
    ArrowKey arrow = ArrowKey::None; ///< pressed while it was edited (TextFieldOptions::arrowKeys)
    bool opened = false;             ///< asked to open what is below it (TextFieldOptions::opener)
    DrawnRect box;                   ///< the field without a label or supporting text around it: a popup's anchor
    DrawnRect trailing;              ///< its trailing icon's button, empty without one
};

/// A part of a picker, for UI tests (rectOf(picker, "next")): the element records it. A day is named by its date
/// ("2026-12-07"), a month and a year by theirs ("2026-12", "2026"), a time by its time ("14:30").
struct PickerPart {
    std::string name;
    DrawnRect rect;
};

/// What a calendar shows: a month's days, a year's months, or years.
enum class CalendarView { Days, Months, Years };

/// A calendar's state between frames, kept by its element.
struct CalendarState {
    calendar::Month month{}; ///< shown; not ok(): not set yet (widgets::syncCalendar())
    calendar::Date focus{};  ///< the day the arrow keys move
    CalendarView view = CalendarView::Days;
    int firstYear = 0;                      ///< the first of the years shown
    std::optional<calendar::Date> selected; ///< CalendarOptions::selected, the last frame's: a new one is shown
    bool grabFocus = false;                 ///< the view takes the keyboard focus on the next frame
};

/// A calendar's content.
struct CalendarOptions {
    std::optional<calendar::Date> selected;
    calendar::Date today{};
    calendar::DateLimits limits;
    /// Whether a day within the limits can be picked; empty: each one can.
    std::function<bool(const calendar::Date&)> enabled;
    const calendar::Locale* locale = nullptr; ///< never null where a skin draws with it
    float width = 0.0f;                       ///< resolved like layout::itemWidth(); 0: the design's
    float maxHeight = 0.0f;                   ///< its rows get lower to fit in that many pixels; 0: no limit
    bool large = false;                       ///< cells a finger hits (a phone, a tablet)
    bool monthsBeside = false;                ///< room for the months next to the days (a design that has that)
    bool inPopup = false;                     ///< the only content of a popup: it takes the keyboard focus
    bool clearable = false;                   ///< in a popup: offer to clear the date
};

/// What a calendar did this frame.
struct CalendarResult {
    std::optional<calendar::Date> picked; ///< a day was picked
    bool byKeyboard = false;              ///< with the keyboard
    bool cleared = false;
    std::vector<PickerPart> parts;
};

/// A date field's popup between frames.
struct DatePopupState {
    CalendarState calendar;
    std::optional<calendar::Date> pending; ///< picked and not taken yet, in a design that asks for OK
    bool shown = false;                    ///< it was open on the last frame
};

/// What a date field's popup did this frame.
struct DatePopupResult {
    bool open = false;
    std::optional<calendar::Date> picked; ///< taken; the popup closes
    bool cleared = false;                 ///< to be emptied; the popup closes
    std::vector<PickerPart> parts;
};

/// A time field's popup.
struct TimePopupOptions {
    std::optional<calendar::Time> selected;
    calendar::Time initial{}; ///< where it starts when nothing is selected
    calendar::TimeLimits limits;
    /// `selected` may be chosen as it is though `limits` lack it: without `seconds` they start at a whole minute, and it
    /// may be in the part of a minute before.
    bool selectedAllowed = false;
    int minuteStep = 0;   ///< between the times a list offers, and what Up and Down add; 0: the design's
    bool seconds = false; ///< seconds too
    const calendar::Locale* locale = nullptr;
    bool large = false;
    bool clearable = false;
};

/// A time field's popup between frames.
struct TimePopupState {
    std::array<std::array<char, 3>, 3> text{}; ///< the hour's, the minute's and the second's digits, 0-terminated
    bool pm = false;
    int grabFocus = -1;  ///< the box that takes the keyboard focus on the next frame
    bool shown = false;  ///< the boxes were filled
    bool listed = false; ///< a list was scrolled to the time it starts at
    float scroll = 0.0f; ///< a list's
};

/// What a time field's popup did this frame.
struct TimePopupResult {
    bool open = false;
    std::optional<calendar::Time> picked;
    bool cleared = false;
    std::vector<PickerPart> parts;
};

/// A dropdown's (combo box's) anchor: a text-field look.
struct DropdownOptions {
    std::string_view label, leadingIcon, supporting;
    FieldOptions field;
    bool outlined = false, error = false;
    float width = 0;
};

/// A one- or two-line list item.
struct ListItemOptions {
    std::string_view headline, supporting, leadingIcon, trailingText, trailingIcon;
    /// The headline and the supporting text in parts (a ListItem's `spans`, `supportingSpans`): drawn in place of
    /// `headline` and `supporting`, which hold their plain text (so a skin that ignores them shows that). nullptr: the
    /// plain text.
    const StyledLine* headlineSpans = nullptr;
    const StyledLine* supportingSpans = nullptr;
    bool trailingButton = false; ///< the trailing icon is a button of its own (ListItemResult::trailingClicked)
    bool selected = false;
    float width = -1.0f;
};

/// What a list item did this frame.
struct ListItemResult {
    bool clicked = false;         ///< the item itself (not its trailing button) was clicked or activated
    bool trailingClicked = false; ///< its trailing icon was, with ListItemOptions::trailingButton
    DrawnRect trailing;           ///< that button, empty without one: UI tests click it (rectOf(item, "trailing"))
};

/// A menu row (a MenuItem): its texts, its slots, its check mark and whether choosing it closes the menu.
struct MenuItemOptions {
    std::string_view label, icon;
    std::string_view keys;       ///< at the end: the item's keys as labelled ("Ctrl+S", "⌘S")
    std::string_view supporting; ///< a second line under the label
    bool reserveIcon = false;    ///< keep the icon slot without an icon, so labels line up
    bool checkable = false;      ///< shows `checked` with a check mark (and makes the menu keep its checkmark column)
    bool checked = false;
    bool selected = false; ///< the selected row's fill (a combo box's current item)
    bool closeOnClick = true;
};

/// What a split submenu row (Skin::beginSplitMenu) did this frame.
struct SplitMenuResult {
    bool open = false;      ///< the submenu is open: render its items, then endMenu()
    bool clicked = false;   ///< the main part was chosen (the menu closes)
};

/// The controls a skin draws as one ImGui item, by kind: what Skin::drawOutset() is asked about.
enum class ControlKind {
    Button,
    IconButton,
    Checkbox,
    Radio,
    Switch,
    Chip,
    Segmented,
    Slider,
    Progress,
    CircularProgress,
    TextField,
    SpinBox,
    Dropdown,
    ListItem,
    Expander,
    MenuItem,
    Tabs,
    NavigationItem,
    NavigationBarItem,
    NavigationRailItem,
    Divider,
    CaptionButton,
    Card,
};

/// How far a drawing reaches past a rect on each side, pixels (Skin::drawOutset()).
struct Outset {
    float left = 0, top = 0, right = 0, bottom = 0;
};

/// A padding: a length on each side, in dp or pixels as the function that takes it says (a card's, Skin::beginCard).
struct Insets {
    float left = 0, top = 0, right = 0, bottom = 0;
    /// The same length on every side.
    [[nodiscard]] static constexpr Insets all(float v) { return {v, v, v, v}; }
    [[nodiscard]] bool any() const { return left > 0 || top > 0 || right > 0 || bottom > 0; }
};

} // namespace imlui
