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
// What goes through the skin: a call that decides a look (a control's shape, colors, metrics or its natural size:
// buttons, toggles, fields, menus, cards, dialogs, tooltips, dividers, ...; an element's chrome). What stays a direct
// md:: call: drawing helpers that decide nothing (fillRoundRect, strokeRoundRect, fillCircle, strokeCircle, hLine,
// vLine, drawIcon, text and icon items, itemWidth, scopedWindowName, the constants) and the widgets' own stacks
// (pushSurface/popSurface/surfaceColor carry the color an element chose; cardDepth/surfaceDepth and their restores undo
// a render pass an error cut short). The md:: widgets keep calling each other inside (a snackbar's action is
// md::button): a skin overrides such a composite whole.
export module imlui.skin.base;

import std;

import imgui;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.widgets.button;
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

    // Buttons
    virtual bool button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const;
    [[nodiscard]] virtual ImVec2 buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                            std::string_view iconName) const;
    virtual bool iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                            bool selected, std::optional<Color> tint) const;
    [[nodiscard]] virtual ImVec2 iconButtonSize() const;

    // Selection controls
    virtual bool checkbox(const char* label, bool* v) const;
    [[nodiscard]] virtual ImVec2 checkboxSize(const char* label) const;
    virtual bool radio(const char* label, bool selected) const;
    [[nodiscard]] virtual ImVec2 radioSize(const char* label) const;
    virtual bool switchToggle(const char* label, bool* v, bool withIcons) const;
    [[nodiscard]] virtual ImVec2 switchSize(const char* label) const;
    virtual bool chip(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon) const;
    [[nodiscard]] virtual ImVec2 chipSize(const char* label, bool selected, ChipVariant variant,
                                          std::string_view leadingIcon) const;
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

    // Inputs
    virtual TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) const;
    [[nodiscard]] virtual ImVec2 textFieldSize(const TextFieldOptions& o) const;
    virtual bool spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals,
                         std::string_view label, float width, bool outlined) const;
    [[nodiscard]] virtual ImVec2 spinBoxSize(std::string_view label, float width, bool outlined) const;
    virtual bool dropdown(const char* id, const std::vector<std::string>& items, int* current, const DropdownOptions& o,
                          const std::vector<std::string>& icons) const;
    [[nodiscard]] virtual ImVec2 dropdownSize(const DropdownOptions& o) const;
    virtual bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width) const;
    [[nodiscard]] virtual ImVec2 colorFieldSize(Color c, std::string_view label, float width) const;

    // Lists and menus
    virtual bool listItem(const char* id, const ListItemOptions& o) const;
    [[nodiscard]] virtual ImVec2 listItemSize(const ListItemOptions& o) const;
    virtual bool expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                          float width) const;
    [[nodiscard]] virtual ImVec2 expanderSize(std::string_view supporting, float width) const;
    virtual bool menuItem(const char* id, std::string_view label, std::string_view leadingIcon,
                          std::string_view trailing, bool selected, bool closeOnClick, bool reserveIcon) const;
    /// A menu-bar menu or a submenu (md::beginMenu); endMenu() after it returned true.
    virtual bool beginMenu(const char* label, float minWidth) const;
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
    virtual bool snackbar(std::string_view message, std::string_view action, float t, bool closeIcon,
                          bool* closed) const;
    virtual void tooltip(std::string_view s) const;

    // Dividers, tables and charts
    virtual void divider(float insetStart, float insetEnd, float width) const;
    [[nodiscard]] virtual ImVec2 dividerSize(float width) const;
    virtual void tableHeaderCell(std::string_view text, float rowH) const;
    virtual void tableCell(std::string_view text, float rowH, std::optional<Color> color) const;
    virtual void chart(const char* id, const std::vector<float>& values, const ChartOptions& o) const;
    [[nodiscard]] virtual ImVec2 chartSize(const ChartOptions& o) const;
    /// The placeholder of an Image whose file is missing or can't be decoded, filling [a, b] (pixels) with corner
    /// radius `radius` (pixels): a container with a broken-image icon of at most 24dp. The size is the element's.
    virtual void brokenImage(ImVec2 a, ImVec2 b, float radius) const;
    // Tokens and element chrome

    /// The skin's metrics, what its controls draw with. Here (Material): materialTokensFor(theme()), Material 3's
    /// metrics with the theme's `tokens` overrides; every forward to an md:: widget makes them the widgets' tokens
    /// (md::pushTokens()), so a subclass overriding tokens() restyles the Material controls too. FluentSkin:
    /// fluentTokensFor(theme()).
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
        Color title;
    };
    /// A Table's look.
    struct TableChrome {
        Color border;           ///< the rules between rows (TableBorderLight and TableBorderStrong)
        Color header;           ///< ImGuiCol_Header: the selected row's background
        Color selectedText;     ///< the selected row's text
        float cellPaddingX = 0; ///< pixels
        float headerHeight = 0; ///< pixels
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
    [[nodiscard]] virtual TopAppBarChrome topAppBarChrome(TopAppBarVariant variant) const;
    [[nodiscard]] virtual TableChrome tableChrome() const;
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

/// materialTokensFor(theme()), made again when the theme changed (themeGeneration()): Skin::tokens()'s default.
const SkinTokens& materialThemeTokens() {
    static SkinTokens tokens;
    static std::uint64_t generation = std::numeric_limits<std::uint64_t>::max();
    if (generation != themeGeneration()) {
        generation = themeGeneration();
        tokens = materialTokensFor(theme());
    }
    return tokens;
}

} // namespace

std::string_view Skin::name() const { return "material"; }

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

bool Skin::checkbox(const char* label, bool* v) const {
    const TokenScope scope{tokens()};
    return md::checkbox(label, v);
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
bool Skin::chip(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon) const {
    const TokenScope scope{tokens()};
    return md::chip(label, selected, variant, leadingIcon);
}
ImVec2 Skin::chipSize(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon) const {
    const TokenScope scope{tokens()};
    return md::chipSize(label, selected, variant, leadingIcon);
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

TextFieldResult Skin::textField(const char* id, std::string& value, const TextFieldOptions& o) const {
    const TokenScope scope{tokens()};
    return md::textField(id, value, o);
}
ImVec2 Skin::textFieldSize(const TextFieldOptions& o) const {
    const TokenScope scope{tokens()};
    return md::textFieldSize(o);
}
bool Skin::spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals,
                   std::string_view label, float width, bool outlined) const {
    const TokenScope scope{tokens()};
    return md::spinBox(id, v, vmin, vmax, step, decimals, label, width, outlined);
}
ImVec2 Skin::spinBoxSize(std::string_view label, float width, bool outlined) const {
    const TokenScope scope{tokens()};
    return md::spinBoxSize(label, width, outlined);
}
bool Skin::dropdown(const char* id, const std::vector<std::string>& items, int* current, const DropdownOptions& o,
                    const std::vector<std::string>& icons) const {
    const TokenScope scope{tokens()};
    return md::dropdown(id, items, current, o, icons);
}
ImVec2 Skin::dropdownSize(const DropdownOptions& o) const {
    const TokenScope scope{tokens()};
    return md::dropdownSize(o);
}
bool Skin::colorField(const char* id, Color* c, std::string_view label, bool alpha, float width) const {
    const TokenScope scope{tokens()};
    return md::colorField(id, c, label, alpha, width);
}
ImVec2 Skin::colorFieldSize(Color c, std::string_view label, float width) const {
    const TokenScope scope{tokens()};
    return md::colorFieldSize(c, label, width);
}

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
bool Skin::menuItem(const char* id, std::string_view label, std::string_view leadingIcon, std::string_view trailing,
                    bool selected, bool closeOnClick, bool reserveIcon) const {
    const TokenScope scope{tokens()};
    return md::menuItem(id, label, leadingIcon, trailing, selected, closeOnClick, reserveIcon);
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
bool Skin::snackbar(std::string_view message, std::string_view action, float t, bool closeIcon, bool* closed) const {
    const TokenScope scope{tokens()};
    return md::snackbar(message, action, t, closeIcon, closed);
}
void Skin::tooltip(std::string_view s) const {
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
void Skin::tableHeaderCell(std::string_view text, float rowH) const {
    const TokenScope scope{tokens()};
    md::tableHeaderCell(text, rowH);
}
void Skin::tableCell(std::string_view text, float rowH, std::optional<Color> color) const {
    const TokenScope scope{tokens()};
    md::tableCell(text, rowH, color);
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

const SkinTokens& Skin::tokens() const { return materialThemeTokens(); }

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
            .title = md::scheme().onSurface};
}

Skin::TableChrome Skin::tableChrome() const {
    const TokenScope scope{tokens()};
    const Scheme& s = md::scheme();
    return {.border = s.outlineVariant,
            .header = s.secondaryContainer,
            .selectedText = s.onSecondaryContainer,
            .cellPaddingX = md::controlPadding(16),
            .headerHeight = md::controlHeight(16)};
}

Color Skin::separatorTextColor() const { return md::scheme().onSurfaceVariant; }
std::optional<Color> Skin::linkColor() const { return std::nullopt; }

} // namespace imlui
