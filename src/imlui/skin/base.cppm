// The Skin class: what the controls look like. A Skin draws and measures every control the elements show, and gives
// the chrome some elements draw themselves (bar and window backgrounds, table rules); the theme picks the active one by
// name (Theme::design, Lua `theme { design = "fluent" }`, resolved by imlui.skin.registry).
//
// Skin is abstract and draws nothing itself: each skin implements every control, so the library has no look of its
// own, and a program carries only the looks it chose. Material's is MaterialSkin (the add-on imlui_skin_material,
// src/imlui/skin/material/), Fluent's FluentSkin (imlui_skin_fluent); a skin that keeps most of one of them derives
// from it and overrides what it draws differently (the tests' "flat" skin derives from MaterialSkin). Elements call
// `skin().button(...)` and `skin().buttonSize(...)`, so a size always comes from the skin that draws.
//
// What goes through the skin: a call that decides a look (a control's shape, colors, metrics or its natural size:
// buttons, toggles, fields, menus, cards, dialogs, tooltips, dividers, focus rings, ...; an element's chrome). What
// stays a direct call into the core: drawing helpers that decide nothing (draw::fillRoundRect, draw::drawIcon, ...),
// text and icon items (text::text, text::icon), layout::itemWidth, widgets::scopedWindowName, and the widgets' own
// stacks (widgets::pushSurface/popSurface/surfaceColor carry the color an element chose; cardDepth/surfaceDepth and
// their restores undo a render pass an error cut short).
export module imlui.skin.base;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.skin_tokens;
import imlui.theme.theme;

export namespace imlui {

/// Draws and measures the controls. Abstract: a skin implements every control (each draw function together with its
/// size function, so layouts measure what is drawn) and every piece of chrome; only tokens() and the declarations the
/// skin test kit reads (drawOutset(), scopeDepths(), restoreScopes()) have defaults. A skin that keeps most of
/// another's look derives from that skin instead (MaterialSkin, FluentSkin) and overrides what it draws differently.
/// No defaults on the parameters, so a call reads the same through any subclass.
class Skin {
public:
    virtual ~Skin() = default;

    /// The skin's name (its design's: "material", "fluent"). Informational: the registry selects skins by the name
    /// they're registered under.
    [[nodiscard]] virtual std::string_view name() const = 0;
    /// The icon names the skin's controls draw, each one of its own pack's (Design::iconPack) names (MaterialSkin's:
    /// Material Icons' names). The skin test kit checks that its pack has every one and that its controls draw no
    /// other.
    [[nodiscard]] virtual std::span<const std::string_view> iconNames() const = 0;

    /// How far a control of `kind` may draw past its ImGui item rect, in any state, pixels at the current scale: what
    /// it draws outside on purpose (a shadow, a focus ring around it, a thumb or a value label that overhangs a track).
    /// The skin test kit checks that nothing a control draws into its window lies further out. Here: none.
    [[nodiscard]] virtual Outset drawOutset(ControlKind kind) const;

    /// One of the skin's own scopes, those it opens and closes around a call (MaterialSkin's: the tokens its Material
    /// widgets draw with, the controls a composite nests), and how deep it is now.
    struct ScopeDepth {
        std::string_view name;
        std::size_t depth = 0;
    };
    /// The skin's own scopes and their depths: the skin test kit checks they are the same after every call as before,
    /// as it checks ImGui's stacks. Here: none.
    [[nodiscard]] virtual std::vector<ScopeDepth> scopeDepths() const;
    /// Closes the skin's scopes down to `depths` (scopeDepths() taken before a call): what a call that failed left
    /// open. Here: nothing to do.
    virtual void restoreScopes(std::span<const ScopeDepth> depths) const;

    /// The keyboard focus indicator around the control [a, b] whose corner radius is `radius` (pixels): what an
    /// element that takes clicks itself (pointer props) draws while it has the keyboard focus. MaterialSkin: Material
    /// 3's focus ring; FluentSkin: Fluent's focus rectangle.
    virtual void focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const = 0;

    // Buttons
    virtual bool button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const = 0;
    [[nodiscard]] virtual ImVec2 buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                            std::string_view iconName) const = 0;
    virtual bool iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                            bool selected, std::optional<Color> tint) const = 0;
    [[nodiscard]] virtual ImVec2 iconButtonSize() const = 0;

    // Selection controls
    /// `mixed`: the indeterminate state, drawn whatever `*v` is (the caller passes `*v` false, so a click checks it).
    virtual bool checkbox(const char* label, bool* v, bool mixed) const = 0;
    [[nodiscard]] virtual ImVec2 checkboxSize(const char* label) const = 0;
    virtual bool radio(const char* label, bool selected) const = 0;
    [[nodiscard]] virtual ImVec2 radioSize(const char* label) const = 0;
    virtual bool switchToggle(const char* label, bool* v, bool withIcons) const = 0;
    [[nodiscard]] virtual ImVec2 switchSize(const char* label) const = 0;
    /// `dismissible`: a trailing dismiss button of its own (ChipResult::dismissed).
    virtual ChipResult chip(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                            bool dismissible) const = 0;
    [[nodiscard]] virtual ImVec2 chipSize(const char* label, bool selected, ChipVariant variant,
                                          std::string_view leadingIcon, bool dismissible) const = 0;
    virtual bool segmented(const char* id, const std::vector<std::string>& items, int* current, float width,
                           const std::vector<std::string>& icons) const = 0;
    [[nodiscard]] virtual ImVec2 segmentedSize(const std::vector<std::string>& items, float width) const = 0;

    // Ranges
    virtual bool slider(const char* id, double* v, double vmin, double vmax, double step, float width,
                        const char* valueFormat) const = 0;
    [[nodiscard]] virtual ImVec2 sliderSize(float width) const = 0;
    virtual void progress(float fraction, float width) const = 0;
    [[nodiscard]] virtual ImVec2 progressSize(float width) const = 0;
    /// `thickness` in dp; 0 or less: the design's default (Material's 4dp).
    virtual void circularProgress(float fraction, float diameter, float thickness) const = 0;
    [[nodiscard]] virtual ImVec2 circularProgressSize(float diameter) const = 0;
    /// A ScrollView's pull-to-refresh indicator (its `onRefresh`), drawn on `dl` centered at `center` (pixels):
    /// `progress` is how far the pull went toward the threshold (1 there, more past it), `spinning` while it refreshes
    /// (asks for frames). Material 3: a 40dp surfaceContainerHigh disc with a primary arc
    virtual void refreshIndicator(ImDrawList* dl, ImVec2 center, float progress, bool spinning) const = 0;
    /// The refresh indicator's diameter, pixels.
    [[nodiscard]] virtual float refreshIndicatorSize() const = 0;

    // Inputs
    virtual TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) const = 0;
    [[nodiscard]] virtual ImVec2 textFieldSize(const TextFieldOptions& o) const = 0;
    virtual bool spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals,
                         std::string_view label, float width, bool outlined, const FieldOptions& field) const = 0;
    [[nodiscard]] virtual ImVec2 spinBoxSize(std::string_view label, float width, bool outlined,
                                             const FieldOptions& field) const = 0;
    virtual bool dropdown(const char* id, const std::vector<std::string>& items, int* current, const DropdownOptions& o,
                          const std::vector<std::string>& icons) const = 0;
    [[nodiscard]] virtual ImVec2 dropdownSize(const DropdownOptions& o) const = 0;
    virtual bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                            const FieldOptions& field) const = 0;
    [[nodiscard]] virtual ImVec2 colorFieldSize(Color c, std::string_view label, float width,
                                                const FieldOptions& field) const = 0;

    // Dates and times. The fields themselves are textField()s (TextFieldOptions::opener) with dateIcon or timeIcon.
    /// A month's days, with a way to the other months and years. `st` is the caller's, between frames.
    virtual CalendarResult calendar(const char* id, CalendarState& st, const CalendarOptions& o) const = 0;
    [[nodiscard]] virtual ImVec2 calendarSize(const CalendarOptions& o) const = 0;
    /// The popup `popupId` of a date field whose box is [a, b], when it is open: call it every frame, in the ID scope
    /// ImGui::OpenPopup(popupId) was called in. It fits the window, and closes itself once a date is picked.
    virtual DatePopupResult datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                                      const CalendarOptions& o) const = 0;
    /// The same for a time field.
    virtual TimePopupResult timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                                      const TimePopupOptions& o) const = 0;

    // Lists and menus
    virtual bool listItem(const char* id, const ListItemOptions& o) const = 0;
    [[nodiscard]] virtual ImVec2 listItemSize(const ListItemOptions& o) const = 0;
    virtual bool expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                          float width) const = 0;
    [[nodiscard]] virtual ImVec2 expanderSize(std::string_view supporting, float width) const = 0;
    virtual bool menuItem(const char* id, const MenuItemOptions& o) const = 0;
    /// A menu-bar menu or a submenu; endMenu() after it returned true.
    virtual bool beginMenu(const char* label, float minWidth) const = 0;
    /// A submenu's split row; endMenu() after it returned `open`.
    virtual SplitMenuResult beginSplitMenu(const char* label, float minWidth) const = 0;
    virtual void endMenu() const = 0;
    /// A dropdown-style menu under [a, b]; endAnchoredMenu() after it returned true.
    virtual bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const = 0;
    virtual void endAnchoredMenu() const = 0;

    // Navigation
    virtual bool tabs(const char* id, const std::vector<TabInfo>& items, int* current, bool secondary,
                      float width) const = 0;
    [[nodiscard]] virtual ImVec2 tabsSize(const std::vector<TabInfo>& items, bool secondary, float width) const = 0;
    virtual bool navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                std::string_view badge, float width) const = 0;
    [[nodiscard]] virtual ImVec2 navigationItemSize(float width) const = 0;
    virtual bool navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                   std::string_view badge, float width) const = 0;
    [[nodiscard]] virtual ImVec2 navigationBarItemSize(float width) const = 0;
    /// The NavigationBar's container `width` (pixels, resolved) wide; its destinations are placed in it.
    [[nodiscard]] virtual ImVec2 navigationBarSize(float width) const = 0;
    virtual bool navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                    std::string_view badge, float width) const = 0;
    [[nodiscard]] virtual ImVec2 navigationRailItemSize(float width) const = 0;
    virtual bool beginModalDrawer(const char* id, bool* open, float width) const = 0;
    virtual void endModalDrawer() const = 0;

    // Containers and messages
    virtual bool beginCard(const char* id, CardVariant variant, float width, float padding, float height,
                           std::optional<Color> color, float rounding) const = 0;
    virtual void endCard() const = 0;
    [[nodiscard]] virtual ImVec2 cardSize(float width, float padding, float height, float contentHeight) const = 0;
    virtual bool beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) const = 0;
    virtual void endDialog() const = 0;
    /// A modal bottom sheet (BottomSheet): returns true while its content renders, then
    /// endBottomSheet().
    virtual bool beginBottomSheet(const char* id, bool* open, const BottomSheetOptions& o) const = 0;
    virtual void endBottomSheet() const = 0;
    virtual SnackbarResult snackbar(const SnackbarContent& content, float t) const = 0;
    virtual void tooltip(std::string_view s, TooltipAppearance appearance) const = 0;

    // Dividers, tables and charts
    virtual void divider(float insetStart, float insetEnd, float width) const = 0;
    [[nodiscard]] virtual ImVec2 dividerSize(float width) const = 0;
    /// A vertical divider `height` high (the Divider element's `vertical`), inset from the top and the bottom (dp).
    virtual void verticalDivider(float insetTop, float insetBottom, float height) const = 0;
    [[nodiscard]] virtual ImVec2 verticalDividerSize(float height) const = 0;
    virtual void tableHeaderCell(std::string_view text, float rowH, const TableHeaderOptions& o) const = 0;
    /// `align`: the text's place across the cell (0 start, 0.5 center, 1 end).
    virtual void tableCell(std::string_view text, float rowH, std::optional<Color> color, float align) const = 0;
    virtual void chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const = 0;
    [[nodiscard]] virtual ImVec2 chartSize(const ChartOptions& o) const = 0;
    /// The placeholder of an Image whose file is missing or can't be decoded, filling [a, b] (pixels) with corner
    /// radius `radius` (pixels): a container with a broken-image icon of at most 24dp. The size is the element's.
    virtual void brokenImage(ImVec2 a, ImVec2 b, float radius) const = 0;
    // Tokens and element chrome

    /// The skin's metrics, what its controls draw with. Here: designTokens(theme()), the tokens of the theme's design
    /// with the theme's `tokens` overrides. MaterialSkin makes them its controls' tokens for each call, so a subclass
    /// overriding tokens() restyles them too. FluentSkin draws with them too.
    [[nodiscard]] virtual const SkinTokens& tokens() const;

    // Element chrome: what elements draw themselves around the controls (bars, window backgrounds, table rules). Sizes
    // are pixels (dp-scaled), like the size functions'.

    /// A Window element's look.
    struct WindowChrome {
        Color background;     ///< WindowBg, and the surface its children's cutouts take
        Color titleBar;       ///< TitleBg
        Color titleBarActive; ///< TitleBgActive
        Color border;         ///< Border
        float borderSize = 0; ///< WindowBorderSize, pixels
    };
    /// A TopAppBar's look for its `variant` ("small", "center", "medium", "large").
    struct TopAppBarChrome {
        float rowHeight = 0; ///< the top row (navigation icon, actions, a small title), pixels
        float height = 0;    ///< the whole bar, pixels
        Color background;    ///< used when the bar has no `color`
        /// While content scrolls under the bar (and it has no `scrolledColor`); the same as `background` for a design
        /// whose bar doesn't change.
        Color scrolledBackground;
        Color title;
    };
    /// A Table's look.
    struct TableChrome {
        Color border;           ///< the rules between rows (TableBorderLight and TableBorderStrong)
        Color header;           ///< ImGuiCol_Header: the selected row's background
        Color selectedText;     ///< the selected row's text
        float cellPaddingX = 0; ///< pixels
        float headerHeight = 0; ///< pixels
        Color headerHovered;    ///< the background of a header cell that sorts, under the mouse
        Color headerPressed;    ///< ... and pressed
        float rowHeight = 0;    ///< the rows' height when the Table sets no `rowHeight`, pixels; 0: its 52dp
    };

    /// The ApplicationWindow's background when it has no `color`; nullopt: the ImGui style's WindowBg (what the
    /// preset and the `imgui` overrides made it).
    [[nodiscard]] virtual std::optional<Color> applicationBackground() const = 0;
    [[nodiscard]] virtual WindowChrome windowChrome() const = 0;
    /// Draws a floating Window's shadow, from inside the window right after its Begin (a docked one has none).
    /// MaterialSkin: none, its windows have their outline.
    virtual void windowShadow() const = 0;
    /// A ScrollView's corner radius when it has no `rounding`, pixels.
    [[nodiscard]] virtual float scrollViewRounding() const = 0;
    /// How a ScrollView without `overscroll` shows a finger pulling it past its end: Material stretches the content
    /// (Android 12's stretch).
    [[nodiscard]] virtual Overscroll overscroll() const = 0;
    /// The NavigationBar's container color when it has no `color`.
    [[nodiscard]] virtual Color navigationBarColor() const = 0;
    /// The NavigationRail's container color when it has no `color`.
    [[nodiscard]] virtual Color navigationRailColor() const = 0;
    /// MaterialSkin (Material 3): 64dp rows; the current surface at rest, surfaceContainer while content scrolls under
    /// it.
    [[nodiscard]] virtual TopAppBarChrome topAppBarChrome(TopAppBarVariant variant) const = 0;
    [[nodiscard]] virtual TableChrome tableChrome() const = 0;
    /// The trailing icons of a date field and of a time field (icon names).
    struct PickerChrome {
        std::string_view dateIcon;
        std::string_view timeIcon;
    };
    /// MaterialSkin: "calendar_today" and "schedule".
    [[nodiscard]] virtual PickerChrome pickerChrome() const = 0;
    /// A Separator's label color.
    [[nodiscard]] virtual Color separatorTextColor() const = 0;
    /// A Link's text color; nullopt: the ImGui style's TextLink.
    [[nodiscard]] virtual std::optional<Color> linkColor() const = 0;
    /// How long a Snackbar takes to come in and to go, seconds: its `t` runs from 0 to 1 over `enterSeconds` after it
    /// shows, and back to 0 over `exitSeconds` once it goes. Material: 0.18 and 0.15.
    struct SnackbarTiming {
        double enterSeconds = 0.18;
        double exitSeconds = 0.15;
    };
    [[nodiscard]] virtual SnackbarTiming snackbarTiming() const = 0;
    /// A Dialog's actions row (its `actions`), pixels: `gap` from the content above to the row, `spacing` between two
    /// actions. And the lines a Dialog whose content scrolls draws across its width between the content and the title
    /// above it (while scrolled down) and the actions below it (while there is more below): `divider` `dividerSize`
    /// thick (0: none). MaterialSkin (Material 3's basic dialog): 24dp and 8dp, 1dp outlineVariant dividers.
    struct DialogActionsChrome {
        float gap = 0;
        float spacing = 0;
        Color divider;
        float dividerSize = 0;
    };
    [[nodiscard]] virtual DialogActionsChrome dialogActionsChrome() const = 0;

    /// A TitleBar's look, pixels: the bar's height when it sets none, the padding before its content, and its caption
    /// buttons (minimize, maximize or restore, close) at its right end: each `button` big (a height of 0: the bar's
    /// height), `buttonGap` apart, the last one `buttonInset` from the bar's right end.
    struct TitleBarChrome {
        float height = 0;
        float padding = 0;
        ImVec2 button{};
        float buttonGap = 0;
        float buttonInset = 0;
    };
    /// MaterialSkin: a 48dp bar, 16dp of padding, standard icon buttons (48dp targets) 4dp from the right end.
    [[nodiscard]] virtual TitleBarChrome titleBarChrome() const = 0;
    /// Draws a caption button `size` big at the cursor (one item) and returns whether it was clicked. `active`: the
    /// window has the focus; its glyph is dimmed when not. MaterialSkin: a standard icon button ("remove",
    /// "crop_square", "filter_none", "close"), its icon in onSurfaceVariant at 38% while the window is inactive.
    virtual bool captionButton(const char* id, CaptionButton kind, ImVec2 size, bool active) const = 0;

    // Docking: the look of the areas Windows dock into (ImGui's dock nodes, a DockSpace's and a floating group's) and
    // of their tab bars. ImGui still lays them out, moves the splitters and handles the tabs; imlui.ui.dock_chrome
    // makes ImGui's own drawing of them transparent and draws this look instead, at the end of each frame. Sizes are
    // pixels.

    /// A dock area's look.
    struct DockChrome {
        Color pane;             ///< an area's surface: its tab bar and its docked window lie on it
        float paneRounding = 0; ///< the pane's corner radius
        Color background;       ///< under a floating group's areas, its gaps
        /// Under a DockSpace's areas, its gaps; none: they show what is under the DockSpace (the app's background).
        std::optional<Color> dockSpace;
        Color divider;                ///< the line along the bottom of a tab bar, the pane's width
        float dividerSize = 0;        ///< its thickness; 0: none
        Color indicator;              ///< the selected tab's line along the bottom of its tab
        float indicatorSize = 0;      ///< its thickness
        float indicatorInset = 0;     ///< how far inside the tab's sides it ends (at most a quarter of the tab)
        float indicatorRounding = 0;  ///< its corner radius
        Color handle;                 ///< a hovered splitter's handle: a pill in the middle of the gap
        Color handleActive;           ///< a dragged splitter's
        float handleSize = 0;         ///< the pill's thickness, across the gap
        float handleLength = 0;       ///< its length along the gap, hovered
        float handleActiveLength = 0; ///< dragged
    };
    /// One tab of a dock area's tab bar, as dockTab() draws it. ImGui's tab is there (it takes the clicks and drags),
    /// drawn transparent.
    struct DockTab {
        ImGuiID id = 0;                   ///< the tab's ImGui ID (a key for its animations)
        ImVec2 min, max;                  ///< the tab
        std::string_view label;           ///< its window's title (the part ImGui shows)
        float labelMin = 0, labelMax = 0; ///< the x range its label lies in (inside the padding, before a close button)
        bool selected = false;            ///< the tab whose window the area shows
        bool hovered = false;             ///< the mouse is over it (or its close button)
        bool pressed = false;             ///< held: clicked, or being dragged
        bool focused = false;             ///< has the keyboard focus, with ImGui's nav cursor showing
        bool closeButton = false;         ///< its close button shows (a closable Window's tab: selected, or hovered)
        bool closeHovered = false, closePressed = false;
        ImVec2 closeMin, closeMax; ///< the close button (ImGui's: the font size square)
    };

    /// The dock look. MaterialSkin: Material 3's pane layout. Each area is a pane of a Window's background
    /// (surfaceContainerLow) with the shape scale's medium corners (12dp) on the app's background, the gaps between
    /// them (ImGui's DockingSeparatorSize, the theme's `spacing`, 8dp) just that background; secondary tabs (a 2dp
    /// primary line under the selected tab's whole width) over a 1dp outlineVariant divider; a hovered splitter shows
    /// a 4dp primary pill, 40dp long (48dp dragged).
    [[nodiscard]] virtual DockChrome dockChrome() const = 0;
    /// Draws a dock tab's look over ImGui's transparent tab, in its tab bar's draw list: what changes with its state
    /// (a state layer, the label, the close button's glyph, a focus ring). The selected tab's indicator is drawn
    /// after it, from dockChrome(). MaterialSkin: a secondary tab, its label in Title Small, onSurface selected and
    /// onSurfaceVariant not, the state layer (onSurface, primary when selected) of 8% hovered and 10% pressed, the
    /// focus ring inside the tab.
    virtual void dockTab(ImDrawList* dl, const DockTab& tab) const = 0;
    /// Draws what sets a floating group of dock areas (the rect [a, b], corner radius `radius`, pixels) apart from
    /// what is under it, as a floating Window is: into its draw list, over its areas' panes (a shadow draws only
    /// outside the rect). MaterialSkin: a floating Window's outline (windowChrome()'s border).
    virtual void dockFloatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const = 0;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// designTokens(theme()), made again when the theme changed (themeGeneration()): Skin::tokens()'s default.
const SkinTokens& designThemeTokens() {
    static SkinTokens tokens;
    static std::uint64_t generation = std::numeric_limits<std::uint64_t>::max();
    if (generation != themeGeneration()) {
        generation = themeGeneration();
        tokens = designTokens(theme());
    }
    return tokens;
}

} // namespace

const SkinTokens& Skin::tokens() const { return designThemeTokens(); }

Outset Skin::drawOutset(ControlKind) const { return {}; }

std::vector<Skin::ScopeDepth> Skin::scopeDepths() const { return {}; }

void Skin::restoreScopes(std::span<const ScopeDepth>) const {}

} // namespace imlui
