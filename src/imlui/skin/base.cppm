// The Skin class: what the controls look like. A Skin draws and measures every control the elements show, and gives
// the chrome some elements draw themselves (bar and window backgrounds, table rules); the theme picks the active one by
// name (Theme::design, Lua `theme { design = "material" }`, resolved by imlui.skin.registry).
//
// Skin itself is the Material skin ("material"): each virtual calls the control's md:: widget, with tokens() as the
// widgets' tokens (md::pushTokens()) for the call. Another look subclasses it and overrides only the controls it
// draws differently; everything else stays Material, drawn with its tokens() ("material" itself is made from
// MaterialSkin, imlui.skin.material.material_skin, a final subclass that only names itself). Elements call
// `skin().button(...)` and `skin().buttonSize(...)` instead of md::, so a size always comes from the skin that draws.
//
// A skin's controls fall back to Material's: the Skin base class's bodies are Material's md:: widgets (which stay in
// src/imlui/widgets/), on purpose the explicit fallback a new skin inherits. A design's data has no fallback and lives
// in its folder: Material's tokens, type scale, seed, faces, icons and ImGui style in src/imlui/skin/material/
// (imlui.skin.material.design), Fluent's in src/imlui/skin/fluent/; what the base class draws with comes from the
// theme's design (designTokens(theme())), never from Material's data directly.
//
// What goes through the skin: a call that decides a look (a control's shape, colors, metrics or its natural size:
// buttons, toggles, fields, menus, cards, dialogs, tooltips, dividers, ...; an element's chrome). What stays a direct
// md:: call: drawing helpers that decide nothing (fillRoundRect, strokeRoundRect, fillCircle, strokeCircle, hLine,
// vLine, drawIcon, text and icon items, itemWidth, scopedWindowName, the constants) and the widgets' own stacks
// (pushSurface/popSurface/surfaceColor carry the color an element chose; cardDepth/surfaceDepth and their restores undo
// a render pass an error cut short). The controls the md:: composites nest (a snackbar's close button, a spin box's
// steppers, a dropdown's menu and rows, a color field's hex box, a date or time popup's actions) are the skin's too:
// the forwards to those composites make the skin their md::NestedControls, so a subclass overriding iconButton()
// restyles the steppers.
export module imlui.skin.base;

import std;

import imgui;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets.bottom_sheet;
import imlui.widgets.button;
import imlui.widgets.calendar;
import imlui.widgets.card;
import imlui.widgets.chart;
import imlui.widgets.color_field;
import imlui.widgets.common;
import imlui.widgets.dialog;
import imlui.widgets.dropdown;
import imlui.widgets.list;
import imlui.widgets.menu;
import imlui.widgets.navigation;
import imlui.widgets.navigation_drawer;
import imlui.widgets.nested_controls;
import imlui.widgets.progress;
import imlui.widgets.selection;
import imlui.widgets.slider;
import imlui.widgets.snackbar;
import imlui.widgets.spin_box;
import imlui.widgets.surface;
import imlui.widgets.table;
import imlui.widgets.tabs;
import imlui.widgets.text;
import imlui.widgets.text_field;
import imlui.widgets.time_popup;
import imlui.controls;

export namespace imlui {

/// Draws and measures the controls. The base class is the Material skin; a subclass overrides what it draws
/// differently (each draw function together with its size function, so layouts measure what is drawn). The
/// parameters are the md:: widgets' (see their docs); no defaults, so a call reads the same through any subclass.
class Skin {
public:
    virtual ~Skin() = default;

    /// The skin's name ("material"). Informational: the registry selects skins by the name they're registered under.
    [[nodiscard]] virtual std::string_view name() const;
    /// The icon names the skin's controls draw, each one of its own pack's (Design::iconPack) names: the Skin base
    /// class's, Material's controls (the md:: widgets), draw Material Icons' names. A skin that draws other names lists
    /// them; the skin conformance suite checks that its pack has every one and that its controls draw no other.
    [[nodiscard]] virtual std::span<const std::string_view> iconNames() const;

    // Buttons
    virtual bool button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const;
    [[nodiscard]] virtual ImVec2 buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                            std::string_view iconName) const;
    virtual bool iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                            bool selected, std::optional<Color> tint) const;
    [[nodiscard]] virtual ImVec2 iconButtonSize() const;

    // Selection controls
    /// `mixed`: the indeterminate state, drawn whatever `*v` is (the caller passes `*v` false, so a click checks it).
    virtual bool checkbox(const char* label, bool* v, bool mixed) const;
    [[nodiscard]] virtual ImVec2 checkboxSize(const char* label) const;
    virtual bool radio(const char* label, bool selected) const;
    [[nodiscard]] virtual ImVec2 radioSize(const char* label) const;
    virtual bool switchToggle(const char* label, bool* v, bool withIcons) const;
    [[nodiscard]] virtual ImVec2 switchSize(const char* label) const;
    /// `dismissible`: a trailing dismiss button of its own (ChipResult::dismissed).
    virtual ChipResult chip(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                            bool dismissible) const;
    [[nodiscard]] virtual ImVec2 chipSize(const char* label, bool selected, ChipVariant variant,
                                          std::string_view leadingIcon, bool dismissible) const;
    virtual bool segmented(const char* id, const std::vector<std::string>& items, int* current, float width,
                           const std::vector<std::string>& icons) const;
    [[nodiscard]] virtual ImVec2 segmentedSize(const std::vector<std::string>& items, float width) const;

    // Ranges
    virtual bool slider(const char* id, double* v, double vmin, double vmax, double step, float width,
                        const char* valueFormat) const;
    [[nodiscard]] virtual ImVec2 sliderSize(float width) const;
    virtual void progress(float fraction, float width) const;
    [[nodiscard]] virtual ImVec2 progressSize(float width) const;
    /// `thickness` in dp; 0 or less: the design's default (Material's 4dp).
    virtual void circularProgress(float fraction, float diameter, float thickness) const;
    [[nodiscard]] virtual ImVec2 circularProgressSize(float diameter) const;
    /// A ScrollView's pull-to-refresh indicator (its `onRefresh`), drawn on `dl` centered at `center` (pixels):
    /// `progress` is how far the pull went toward the threshold (1 there, more past it), `spinning` while it refreshes
    /// (asks for frames). Material 3: a 40dp surfaceContainerHigh disc with a primary arc (md::refreshIndicator).
    virtual void refreshIndicator(ImDrawList* dl, ImVec2 center, float progress, bool spinning) const;
    /// The refresh indicator's diameter, pixels.
    [[nodiscard]] virtual float refreshIndicatorSize() const;

    // Inputs
    virtual TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) const;
    [[nodiscard]] virtual ImVec2 textFieldSize(const TextFieldOptions& o) const;
    virtual bool spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals,
                         std::string_view label, float width, bool outlined, const FieldOptions& field) const;
    [[nodiscard]] virtual ImVec2 spinBoxSize(std::string_view label, float width, bool outlined,
                                             const FieldOptions& field) const;
    virtual bool dropdown(const char* id, const std::vector<std::string>& items, int* current, const DropdownOptions& o,
                          const std::vector<std::string>& icons) const;
    [[nodiscard]] virtual ImVec2 dropdownSize(const DropdownOptions& o) const;
    virtual bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                            const FieldOptions& field) const;
    [[nodiscard]] virtual ImVec2 colorFieldSize(Color c, std::string_view label, float width,
                                                const FieldOptions& field) const;

    // Dates and times. The fields themselves are textField()s (TextFieldOptions::opener) with dateIcon or timeIcon.
    /// A month's days, with a way to the other months and years. `st` is the caller's, between frames.
    virtual CalendarResult calendar(const char* id, CalendarState& st, const CalendarOptions& o) const;
    [[nodiscard]] virtual ImVec2 calendarSize(const CalendarOptions& o) const;
    /// The popup `popupId` of a date field whose box is [a, b], when it is open: call it every frame, in the ID scope
    /// ImGui::OpenPopup(popupId) was called in. It fits the window, and closes itself once a date is picked.
    virtual DatePopupResult datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                                      const CalendarOptions& o) const;
    /// The same for a time field.
    virtual TimePopupResult timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                                      const TimePopupOptions& o) const;

    // Lists and menus
    virtual bool listItem(const char* id, const ListItemOptions& o) const;
    [[nodiscard]] virtual ImVec2 listItemSize(const ListItemOptions& o) const;
    virtual bool expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                          float width) const;
    [[nodiscard]] virtual ImVec2 expanderSize(std::string_view supporting, float width) const;
    virtual bool menuItem(const char* id, const MenuItemOptions& o) const;
    /// A menu-bar menu or a submenu (md::beginMenu); endMenu() after it returned true.
    virtual bool beginMenu(const char* label, float minWidth) const;
    /// A submenu's split row (md::beginSplitMenu); endMenu() after it returned `open`.
    virtual SplitMenuResult beginSplitMenu(const char* label, float minWidth) const;
    virtual void endMenu() const;
    /// A dropdown-style menu under [a, b] (md::beginAnchoredMenu); endAnchoredMenu() after it returned true.
    virtual bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const;
    virtual void endAnchoredMenu() const;

    // Navigation
    virtual bool tabs(const char* id, const std::vector<TabInfo>& items, int* current, bool secondary,
                      float width) const;
    [[nodiscard]] virtual ImVec2 tabsSize(const std::vector<TabInfo>& items, bool secondary, float width) const;
    virtual bool navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                std::string_view badge, float width) const;
    [[nodiscard]] virtual ImVec2 navigationItemSize(float width) const;
    virtual bool navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                   std::string_view badge, float width) const;
    [[nodiscard]] virtual ImVec2 navigationBarItemSize(float width) const;
    /// The NavigationBar's container `width` (pixels, resolved) wide; its destinations are placed in it.
    [[nodiscard]] virtual ImVec2 navigationBarSize(float width) const;
    virtual bool navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                    std::string_view badge, float width) const;
    [[nodiscard]] virtual ImVec2 navigationRailItemSize(float width) const;
    virtual bool beginModalDrawer(const char* id, bool* open, float width) const;
    virtual void endModalDrawer() const;

    // Containers and messages
    virtual bool beginCard(const char* id, CardVariant variant, float width, float padding, float height,
                           std::optional<Color> color, float rounding) const;
    virtual void endCard() const;
    [[nodiscard]] virtual ImVec2 cardSize(float width, float padding, float height, float contentHeight) const;
    virtual bool beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) const;
    virtual void endDialog() const;
    /// A modal bottom sheet (BottomSheet, md::beginBottomSheet): returns true while its content renders, then
    /// endBottomSheet().
    virtual bool beginBottomSheet(const char* id, bool* open, const md::BottomSheetOptions& o) const;
    virtual void endBottomSheet() const;
    virtual SnackbarResult snackbar(const SnackbarContent& content, float t) const;
    virtual void tooltip(std::string_view s, TooltipAppearance appearance) const;

    // Dividers, tables and charts
    virtual void divider(float insetStart, float insetEnd, float width) const;
    [[nodiscard]] virtual ImVec2 dividerSize(float width) const;
    virtual void tableHeaderCell(std::string_view text, float rowH, const TableHeaderOptions& o) const;
    /// `align`: the text's place across the cell (0 start, 0.5 center, 1 end).
    virtual void tableCell(std::string_view text, float rowH, std::optional<Color> color, float align) const;
    virtual void chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const;
    [[nodiscard]] virtual ImVec2 chartSize(const ChartOptions& o) const;
    /// The placeholder of an Image whose file is missing or can't be decoded, filling [a, b] (pixels) with corner
    /// radius `radius` (pixels): a container with a broken-image icon of at most 24dp. The size is the element's.
    virtual void brokenImage(ImVec2 a, ImVec2 b, float radius) const;
    // Tokens and element chrome

    /// The skin's metrics, what its controls draw with. Here: designTokens(theme()), the tokens of the theme's design
    /// (material::tokens() for "material" and for a skin registered without a design of its own) with the theme's
    /// `tokens` overrides; every forward to an md:: widget makes them the widgets' tokens (md::pushTokens()), so a
    /// subclass overriding tokens() restyles the Material controls too. FluentSkin: fluent::tokensFor(theme()).
    [[nodiscard]] virtual const SkinTokens& tokens() const;

    // Element chrome: what elements draw themselves around the controls (bars, window backgrounds, table rules). The
    // Material defaults are the values those elements always used. Sizes are pixels (dp-scaled), like the size
    // functions'.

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
    [[nodiscard]] virtual std::optional<Color> applicationBackground() const;
    [[nodiscard]] virtual WindowChrome windowChrome() const;
    /// Draws a floating Window's shadow, from inside the window right after its Begin (a docked one has none). Here
    /// (Material): none, its windows have their outline.
    virtual void windowShadow() const;
    /// A ScrollView's corner radius when it has no `rounding`, pixels.
    [[nodiscard]] virtual float scrollViewRounding() const;
    /// How a ScrollView without `overscroll` shows a finger pulling it past its end: Material stretches the content
    /// (Android 12's stretch).
    [[nodiscard]] virtual Overscroll overscroll() const;
    /// The NavigationBar's container color when it has no `color`.
    [[nodiscard]] virtual Color navigationBarColor() const;
    /// The NavigationRail's container color when it has no `color`.
    [[nodiscard]] virtual Color navigationRailColor() const;
    /// Here (Material 3): 64dp rows; the current surface at rest, surfaceContainer while content scrolls under it.
    [[nodiscard]] virtual TopAppBarChrome topAppBarChrome(TopAppBarVariant variant) const;
    [[nodiscard]] virtual TableChrome tableChrome() const;
    /// The trailing icons of a date field and of a time field (icon names).
    struct PickerChrome {
        std::string_view dateIcon;
        std::string_view timeIcon;
    };
    /// Here (Material): "calendar_today" and "schedule".
    [[nodiscard]] virtual PickerChrome pickerChrome() const;
    /// A Separator's label color.
    [[nodiscard]] virtual Color separatorTextColor() const;
    /// A Link's text color; nullopt: the ImGui style's TextLink.
    [[nodiscard]] virtual std::optional<Color> linkColor() const;
    /// How long a Snackbar takes to come in and to go, seconds: its `t` runs from 0 to 1 over `enterSeconds` after it
    /// shows, and back to 0 over `exitSeconds` once it goes. Material: 0.18 and 0.15.
    struct SnackbarTiming {
        double enterSeconds = 0.18;
        double exitSeconds = 0.15;
    };
    [[nodiscard]] virtual SnackbarTiming snackbarTiming() const;
    /// A Dialog's actions row (its `actions`), pixels: `gap` from the content above to the row, `spacing` between two
    /// actions. And the lines a Dialog whose content scrolls draws across its width between the content and the title
    /// above it (while scrolled down) and the actions below it (while there is more below): `divider` `dividerSize`
    /// thick (0: none). Here (Material 3's basic dialog): 24dp and 8dp, 1dp outlineVariant dividers.
    struct DialogActionsChrome {
        float gap = 0;
        float spacing = 0;
        Color divider;
        float dividerSize = 0;
    };
    [[nodiscard]] virtual DialogActionsChrome dialogActionsChrome() const;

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
    /// Here (Material): a 48dp bar, 16dp of padding, standard icon buttons (48dp targets) 4dp from the right end.
    [[nodiscard]] virtual TitleBarChrome titleBarChrome() const;
    /// Draws a caption button `size` big at the cursor (one item) and returns whether it was clicked. `active`: the
    /// window has the focus; its glyph is dimmed when not. Here (Material): a standard icon button ("remove",
    /// "crop_square", "filter_none", "close"), its icon in onSurfaceVariant at 38% while the window is inactive.
    virtual bool captionButton(const char* id, CaptionButton kind, ImVec2 size, bool active) const;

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

    /// The dock look. Here (Material): Material 3's pane layout. Each area is a pane of a Window's background
    /// (surfaceContainerLow) with the shape scale's medium corners (12dp) on the app's background, the gaps between
    /// them (ImGui's DockingSeparatorSize, the theme's `spacing`, 8dp) just that background; secondary tabs (a 2dp
    /// primary line under the selected tab's whole width) over a 1dp outlineVariant divider; a hovered splitter shows
    /// a 4dp primary pill, 40dp long (48dp dragged).
    [[nodiscard]] virtual DockChrome dockChrome() const;
    /// Draws a dock tab's look over ImGui's transparent tab, in its tab bar's draw list: what changes with its state
    /// (a state layer, the label, the close button's glyph, a focus ring). The selected tab's indicator is drawn
    /// after it, from dockChrome(). Here (Material): a secondary tab, its label in Title Small, onSurface selected and
    /// onSurfaceVariant not, the state layer (onSurface, primary when selected) of 8% hovered and 10% pressed, the
    /// focus ring inside the tab.
    virtual void dockTab(ImDrawList* dl, const DockTab& tab) const;
    /// Draws what sets a floating group of dock areas (the rect [a, b], corner radius `radius`, pixels) apart from
    /// what is under it, as a floating Window is: into its draw list, over its areas' panes (a shadow draws only
    /// outside the rect). Here (Material): a floating Window's outline (windowChrome()'s border).
    virtual void dockFloatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Makes `t` the tokens of the md:: widgets the forward calls, for its duration.
class TokenScope {
public:
    explicit TokenScope(const SkinTokens& t) { md::pushTokens(t); }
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

std::string_view Skin::name() const { return "material"; }

std::span<const std::string_view> Skin::iconNames() const {
    // Material Icons' names, exactly the ones the md:: widgets and this class draw: a checkbox's and a menu's check, a
    // chip's close, a field's reveal pair, the spin buttons, the dropdown and calendar arrows, the list's expanders,
    // the table's sort arrows, the color field's palette and tag, the pickers' icons, the broken image and the caption
    // buttons. The conformance suite checks that a control draws no other; keep it in step when one starts to.
    static constexpr std::array<std::string_view, 21> names{
        "add",           "arrow_downward", "arrow_drop_down", "arrow_drop_up", "arrow_upward",
        "broken_image",  "calendar_today", "check",           "chevron_left",  "chevron_right",
        "close",         "crop_square",    "expand_less",     "expand_more",   "filter_none",
        "palette",       "remove",         "schedule",        "tag",           "visibility",
        "visibility_off"};
    return names;
}

bool Skin::button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const {
    const TokenScope scope{tokens()};
    return md::button(label, variant, size, iconName);
}
ImVec2 Skin::buttonSize(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const {
    const TokenScope scope{tokens()};
    return md::buttonSize(label, variant, size, iconName);
}
bool Skin::iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle, bool selected,
                      std::optional<Color> tint) const {
    const TokenScope scope{tokens()};
    return md::iconButton(id, iconName, variant, toggle, selected, tint);
}
ImVec2 Skin::iconButtonSize() const {
    const TokenScope scope{tokens()};
    return md::iconButtonSize();
}

bool Skin::checkbox(const char* label, bool* v, bool mixed) const {
    const TokenScope scope{tokens()};
    return md::checkbox(label, v, mixed);
}
ImVec2 Skin::checkboxSize(const char* label) const {
    const TokenScope scope{tokens()};
    return md::checkboxSize(label);
}
bool Skin::radio(const char* label, bool selected) const {
    const TokenScope scope{tokens()};
    return md::radio(label, selected);
}
ImVec2 Skin::radioSize(const char* label) const {
    const TokenScope scope{tokens()};
    return md::radioSize(label);
}
bool Skin::switchToggle(const char* label, bool* v, bool withIcons) const {
    const TokenScope scope{tokens()};
    return md::switchToggle(label, v, withIcons);
}
ImVec2 Skin::switchSize(const char* label) const {
    const TokenScope scope{tokens()};
    return md::switchSize(label);
}
ChipResult Skin::chip(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                      bool dismissible) const {
    const TokenScope scope{tokens()};
    return md::chip(label, selected, variant, leadingIcon, dismissible);
}
ImVec2 Skin::chipSize(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                      bool dismissible) const {
    const TokenScope scope{tokens()};
    return md::chipSize(label, selected, variant, leadingIcon, dismissible);
}
bool Skin::segmented(const char* id, const std::vector<std::string>& items, int* current, float width,
                     const std::vector<std::string>& icons) const {
    const TokenScope scope{tokens()};
    return md::segmented(id, items, current, width, icons);
}
ImVec2 Skin::segmentedSize(const std::vector<std::string>& items, float width) const {
    const TokenScope scope{tokens()};
    return md::segmentedSize(items, width);
}

bool Skin::slider(const char* id, double* v, double vmin, double vmax, double step, float width,
                  const char* valueFormat) const {
    const TokenScope scope{tokens()};
    return md::slider(id, v, vmin, vmax, step, width, valueFormat);
}
ImVec2 Skin::sliderSize(float width) const {
    const TokenScope scope{tokens()};
    return md::sliderSize(width);
}
void Skin::progress(float fraction, float width) const {
    const TokenScope scope{tokens()};
    md::progress(fraction, width);
}
ImVec2 Skin::progressSize(float width) const {
    const TokenScope scope{tokens()};
    return md::progressSize(width);
}
void Skin::circularProgress(float fraction, float diameter, float thickness) const {
    const TokenScope scope{tokens()};
    md::circularProgress(fraction, diameter, thickness > 0.0f ? thickness : 4.0f);
}
ImVec2 Skin::circularProgressSize(float diameter) const {
    const TokenScope scope{tokens()};
    return md::circularProgressSize(diameter);
}
void Skin::refreshIndicator(ImDrawList* dl, ImVec2 center, float progress, bool spinning) const {
    const TokenScope scope{tokens()};
    md::refreshIndicator(dl, center, progress, spinning);
}
float Skin::refreshIndicatorSize() const {
    const TokenScope scope{tokens()};
    return md::refreshIndicatorSize();
}

TextFieldResult Skin::textField(const char* id, std::string& value, const TextFieldOptions& o) const {
    const TokenScope scope{tokens()};
    return md::textField(id, value, o);
}
ImVec2 Skin::textFieldSize(const TextFieldOptions& o) const {
    const TokenScope scope{tokens()};
    return md::textFieldSize(o);
}
bool Skin::spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals,
                   std::string_view label, float width, bool outlined, const FieldOptions& field) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens()};
    return md::spinBox(id, v, vmin, vmax, step, decimals, label, width, outlined, field);
}
// Material's label is inside the field: the field options don't change its size (the asterisk is in the label).
ImVec2 Skin::spinBoxSize(std::string_view label, float width, bool outlined, const FieldOptions&) const {
    const TokenScope scope{tokens()};
    return md::spinBoxSize(label, width, outlined);
}
bool Skin::dropdown(const char* id, const std::vector<std::string>& items, int* current, const DropdownOptions& o,
                    const std::vector<std::string>& icons) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens()};
    return md::dropdown(id, items, current, o, icons);
}
ImVec2 Skin::dropdownSize(const DropdownOptions& o) const {
    const TokenScope scope{tokens()};
    return md::dropdownSize(o);
}
bool Skin::colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                      const FieldOptions& field) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens()};
    return md::colorField(id, c, label, alpha, width, field);
}
ImVec2 Skin::colorFieldSize(Color c, std::string_view label, float width, const FieldOptions& field) const {
    const TokenScope scope{tokens()};
    return md::colorFieldSize(c, label, width, field);
}

CalendarResult Skin::calendar(const char* id, CalendarState& st, const CalendarOptions& o) const {
    const TokenScope scope{tokens()};
    return md::calendar(id, st, o);
}
ImVec2 Skin::calendarSize(const CalendarOptions& o) const {
    const TokenScope scope{tokens()};
    return md::calendarSize(o);
}
DatePopupResult Skin::datePopup(const char* popupId, ImVec2 a, ImVec2 b, DatePopupState& st,
                                const CalendarOptions& o) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens()};
    return md::datePopup(popupId, a, b, st, o);
}
TimePopupResult Skin::timePopup(const char* popupId, ImVec2 a, ImVec2 b, TimePopupState& st,
                                const TimePopupOptions& o) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens()};
    return md::timePopup(popupId, a, b, st, o);
}
Skin::PickerChrome Skin::pickerChrome() const { return {.dateIcon = "calendar_today", .timeIcon = "schedule"}; }

bool Skin::listItem(const char* id, const ListItemOptions& o) const {
    const TokenScope scope{tokens()};
    return md::listItem(id, o);
}
ImVec2 Skin::listItemSize(const ListItemOptions& o) const {
    const TokenScope scope{tokens()};
    return md::listItemSize(o);
}
bool Skin::expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                    float width) const {
    const TokenScope scope{tokens()};
    return md::expander(id, title, supporting, open, width);
}
ImVec2 Skin::expanderSize(std::string_view supporting, float width) const {
    const TokenScope scope{tokens()};
    return md::expanderSize(supporting, width);
}
bool Skin::menuItem(const char* id, const MenuItemOptions& o) const {
    const TokenScope scope{tokens()};
    return md::menuItem(id, o);
}
SplitMenuResult Skin::beginSplitMenu(const char* label, float minWidth) const {
    const TokenScope scope{tokens()};
    return md::beginSplitMenu(label, minWidth);
}
bool Skin::beginMenu(const char* label, float minWidth) const {
    const TokenScope scope{tokens()};
    return md::beginMenu(label, minWidth);
}
void Skin::endMenu() const {
    const TokenScope scope{tokens()};
    md::endMenu();
}
bool Skin::beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const {
    const TokenScope scope{tokens()};
    return md::beginAnchoredMenu(popupId, a, b, minWidth);
}
void Skin::endAnchoredMenu() const {
    const TokenScope scope{tokens()};
    md::endAnchoredMenu();
}

bool Skin::tabs(const char* id, const std::vector<TabInfo>& items, int* current, bool secondary, float width) const {
    const TokenScope scope{tokens()};
    return md::tabs(id, items, current, secondary, width);
}
ImVec2 Skin::tabsSize(const std::vector<TabInfo>& items, bool secondary, float width) const {
    const TokenScope scope{tokens()};
    return md::tabsSize(items, secondary, width);
}
bool Skin::navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                          std::string_view badge, float width) const {
    const TokenScope scope{tokens()};
    return md::navigationItem(id, iconName, label, selected, badge, width);
}
ImVec2 Skin::navigationItemSize(float width) const {
    const TokenScope scope{tokens()};
    return md::navigationItemSize(width);
}
bool Skin::navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                             std::string_view badge, float width) const {
    const TokenScope scope{tokens()};
    return md::navigationBarItem(id, iconName, label, selected, badge, width);
}
ImVec2 Skin::navigationBarItemSize(float width) const {
    const TokenScope scope{tokens()};
    return md::navigationBarItemSize(width);
}
ImVec2 Skin::navigationBarSize(float width) const {
    const TokenScope scope{tokens()};
    return md::navigationBarSize(width);
}
bool Skin::navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                              std::string_view badge, float width) const {
    const TokenScope scope{tokens()};
    return md::navigationRailItem(id, iconName, label, selected, badge, width);
}
ImVec2 Skin::navigationRailItemSize(float width) const {
    const TokenScope scope{tokens()};
    return md::navigationRailItemSize(width);
}
bool Skin::beginModalDrawer(const char* id, bool* open, float width) const {
    const TokenScope scope{tokens()};
    return md::beginModalDrawer(id, open, width);
}
void Skin::endModalDrawer() const {
    const TokenScope scope{tokens()};
    md::endModalDrawer();
}

bool Skin::beginCard(const char* id, CardVariant variant, float width, float padding, float height,
                     std::optional<Color> color, float rounding) const {
    const TokenScope scope{tokens()};
    return md::beginCard(id, variant, width, padding, height, color, rounding);
}
void Skin::endCard() const {
    const TokenScope scope{tokens()};
    md::endCard();
}
ImVec2 Skin::cardSize(float width, float padding, float height, float contentHeight) const {
    const TokenScope scope{tokens()};
    return md::cardSize(width, padding, height, contentHeight);
}
bool Skin::beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) const {
    const TokenScope scope{tokens()};
    return md::beginDialog(title, open, width, heroIcon);
}
void Skin::endDialog() const {
    const TokenScope scope{tokens()};
    md::endDialog();
}
bool Skin::beginBottomSheet(const char* id, bool* open, const md::BottomSheetOptions& o) const {
    const TokenScope scope{tokens()};
    return md::beginBottomSheet(id, open, o);
}
void Skin::endBottomSheet() const {
    const TokenScope scope{tokens()};
    md::endBottomSheet();
}
SnackbarResult Skin::snackbar(const SnackbarContent& content, float t) const {
    const NestedScope nested{*this};
    const TokenScope scope{tokens()};
    return md::snackbar(content, t);
}
// Material's plain tooltip is already the inverse surface: both appearances draw it.
void Skin::tooltip(std::string_view s, TooltipAppearance) const {
    const TokenScope scope{tokens()};
    md::tooltip(s);
}

void Skin::divider(float insetStart, float insetEnd, float width) const {
    const TokenScope scope{tokens()};
    md::divider(insetStart, insetEnd, width);
}
ImVec2 Skin::dividerSize(float width) const {
    const TokenScope scope{tokens()};
    return md::dividerSize(width);
}
void Skin::tableHeaderCell(std::string_view text, float rowH, const TableHeaderOptions& o) const {
    const TokenScope scope{tokens()};
    md::tableHeaderCell(text, rowH, o);
}
void Skin::tableCell(std::string_view text, float rowH, std::optional<Color> color, float align) const {
    const TokenScope scope{tokens()};
    md::tableCell(text, rowH, color, align);
}
void Skin::chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const {
    const TokenScope scope{tokens()};
    md::chart(id, values, o);
}
ImVec2 Skin::chartSize(const ChartOptions& o) const {
    const TokenScope scope{tokens()};
    return md::chartSize(o);
}
void Skin::brokenImage(ImVec2 a, ImVec2 b, float radius) const {
    const Scheme& s = md::scheme();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    md::fillRoundRect(dl, a, b, radius, s.surfaceContainerHighest);
    const float icon = std::min(24.0f, std::min(b.x - a.x, b.y - a.y) / dp(1.0f) * 0.6f);
    md::drawIcon(dl, "broken_image", {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}, icon, s.onSurfaceVariant);
}

const SkinTokens& Skin::tokens() const { return designThemeTokens(); }

std::optional<Color> Skin::applicationBackground() const { return std::nullopt; }

Skin::WindowChrome Skin::windowChrome() const {
    const Scheme& s = md::scheme();
    return {.background = s.surfaceContainerLow,
            .titleBar = s.surfaceContainer,
            .titleBarActive = s.surfaceContainerHigh,
            .border = s.outlineVariant,
            .borderSize = dp(1)};
}

void Skin::windowShadow() const {}

Skin::SnackbarTiming Skin::snackbarTiming() const { return {}; }
Skin::DialogActionsChrome Skin::dialogActionsChrome() const {
    return {.gap = dp(24), .spacing = dp(8), .divider = md::scheme().outlineVariant, .dividerSize = dp(1)};
}
float Skin::scrollViewRounding() const { return dp(md::shape().medium); }
Overscroll Skin::overscroll() const { return Overscroll::Stretch; }
Color Skin::navigationBarColor() const { return md::scheme().surfaceContainer; }
Color Skin::navigationRailColor() const { return md::scheme().surface; }

Skin::TopAppBarChrome Skin::topAppBarChrome(TopAppBarVariant variant) const {
    const float row = dp(64);
    return {.rowHeight = row,
            .height = variant == TopAppBarVariant::Medium  ? dp(112)
                      : variant == TopAppBarVariant::Large ? dp(152)
                                                           : row,
            .background = md::surfaceColor(),
            // Material 3's on-scroll container (what elevation level 2 tints a surface to).
            .scrolledBackground = md::scheme().surfaceContainer,
            .title = md::scheme().onSurface};
}

Skin::TableChrome Skin::tableChrome() const {
    const TokenScope scope{tokens()};
    const Scheme& s = md::scheme();
    return {.border = s.outlineVariant,
            .header = s.secondaryContainer,
            .selectedText = s.onSecondaryContainer,
            .cellPaddingX = md::controlPadding(16),
            .headerHeight = md::controlHeight(16),
            .headerHovered = s.onSurface.withAlpha(0.08f),
            .headerPressed = s.onSurface.withAlpha(0.10f)};
}

Skin::TitleBarChrome Skin::titleBarChrome() const {
    const TokenScope scope{tokens()};
    return {.height = dp(48), .padding = dp(16), .button = md::iconButtonSize(), .buttonGap = 0, .buttonInset = dp(4)};
}

bool Skin::captionButton(const char* id, CaptionButton kind, ImVec2 /*size*/, bool active) const {
    const TokenScope scope{tokens()};
    const std::string_view icon = kind == CaptionButton::Minimize   ? "remove"
                                  : kind == CaptionButton::Maximize ? "crop_square"
                                  : kind == CaptionButton::Restore  ? "filter_none"
                                                                    : "close";
    const std::optional<Color> tint =
        active ? std::nullopt : std::optional<Color>{md::scheme().onSurfaceVariant.withAlpha(0.38f)};
    return md::iconButton(id, icon, IconButtonVariant::Standard, false, false, tint);
}

Color Skin::separatorTextColor() const { return md::scheme().onSurfaceVariant; }
std::optional<Color> Skin::linkColor() const { return std::nullopt; }

Skin::DockChrome Skin::dockChrome() const {
    const Scheme& s = md::scheme();
    const ImVec4& windowBg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    return {.pane = windowChrome().background,
            .paneRounding = dp(md::shape().medium),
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

void Skin::dockTab(ImDrawList* dl, const DockTab& tab) const {
    const TokenScope scope{tokens()};
    const Scheme& s = md::scheme();
    const float layer = md::stateLayer(tab.id, tab.hovered, tab.pressed);
    if (layer > 0)
        md::fillRoundRect(dl, tab.min, tab.max, 0.0f, (tab.selected ? s.primary : s.onSurface).withAlpha(layer));
    const Color fg = tab.selected ? s.onSurface : s.onSurfaceVariant;
    constexpr TextStyle style = TextStyle::TitleSmall;
    // Centered in its room when it fits (ImGui sized the tab for its own font), else cut with an ellipsis.
    const float room = tab.labelMax - tab.labelMin, w = md::measure(style, tab.label).x;
    const float x = w < room ? std::round(tab.labelMin + (room - w) * 0.5f) : tab.labelMin;
    md::drawTextFit(dl, style, {x, md::textTop(style, (tab.min.y + tab.max.y) * 0.5f)}, room, fg, tab.label);
    if (tab.closeButton) {
        const ImVec2 c{(tab.closeMin.x + tab.closeMax.x) * 0.5f, (tab.closeMin.y + tab.closeMax.y) * 0.5f};
        const float side = tab.closeMax.x - tab.closeMin.x;
        if (tab.closeHovered || tab.closePressed)
            md::fillCircle(dl, c, side * 0.5f + dp(2), s.onSurface.withAlpha(tab.closePressed ? 0.10f : 0.08f));
        md::drawIcon(dl, "close", c, side / dp(1.0f), fg);
    }
    if (tab.focused) {
        // Inside the tab: its tab bar clips what lies outside.
        const float in = md::focusRingWidth() + md::focusRingOffset();
        md::focusRing(dl, {tab.min.x + in, tab.min.y + in}, {tab.max.x - in, tab.max.y - in}, 0.0f);
    }
}

void Skin::dockFloatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const {
    const WindowChrome w = windowChrome();
    if (w.borderSize > 0) md::strokeRoundRect(dl, a, b, radius, w.border, std::max(1.0f, std::round(w.borderSize)));
}

} // namespace imlui
