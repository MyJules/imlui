// The skin test kit: tests that prove a skin works, whatever it is, with nothing in them specific to one skin. Part of
// imlui_testing, so imlui's own skins and an app's or a third party's run the same code: imlui_add_skin_tests
// (cmake/ImluiSkinTests.cmake) makes a GoogleTest program of it for the skins it names (skin_tests_main.cpp registers a
// test per check and skin, `SkinTest.<Check>/<skin>`); this module itself knows no test framework (a check reports its
// failures into a SkinTestReport). docs/development.md, "The skin test kit", lists what each check does. In short:
//
//   - Footprints, DisabledFootprints, Cards: every control's ImGui item rect is exactly its size function's, where the
//     cursor was, at three labels, three icons, off and on, three widths, in light and dark, at the small, medium and
//     large token presets, at DPI scale 1.5 and zoom 0.8, and disabled; a card around its content is cardSize().
//   - Balanced stacks (in every check that draws): ImGui's stacks, imlui's surfaces and cards and the skin's own scopes
//     (Skin::scopeDepths()) are the same after every call and begin/end pair as before; ImGui's recoverable errors fail
//     instead of asserting.
//   - States, Dialogs, Menus, Overlays: each control hovered, pressed, clicked, focused by Tab and disabled under the
//     mouse; dialogs, drawers, menus, snackbars, tooltips, table cells, dock tabs in each state.
//   - ChromeQueries: every chrome query and the tokens are finite, non-negative and colors in range.
//   - Icons (and every check's end): each name Skin::iconNames() lists is in the skin's own pack, at a design size at
//     least; the controls draw no other.
//   - TextStyles: the design's text faces are the font files it names (not ImGui's default font), and every text style
//     of its type ramp draws, at its size, with every glyph of a sample in the face.
//   - TextContrast: text drawn by the controls (labels on their fills, field text, placeholders, supporting text) and
//     body text on the skin's surfaces (the window, cards, a dialog) meets WCAG 2's 4.5:1 (3:1 for large text), in
//     light and dark; disabled text, which WCAG exempts, at least disabledTextContrast. Measured with
//     imlui.testing.contrast.
//   - VisibleFocus: for every control Tab gives the keyboard focus to, what's drawn changes.
//   - Bounds: nothing a control draws into its window lies outside its item rect, past what the skin declares it may
//     (Skin::drawOutset(): a shadow, a focus ring), in its normal, hovered and focused states.
//   - SkinSwitch: from the Lua side, a page with an element of every registered type switched between this skin and
//     every other skin of the program and back, in light and dark: no script error, no counter of the leak suite's
//     (imlui.testing.leak_metrics) growing, and every element laid out at the same size once back.
//   - DeclaredTokens: every token the design takes, the shared ones and its skin's own (Design::skinTokens), changes
//     what it draws when set to another value alone, in light or dark: the overlays, menus, dialogs and every
//     control's states drawn, each frame's draw lists hashed and compared where the default theme draws the same
//     twice (what moves with the clock is left out), and ImGui's style. A token whose spec gives a reason
//     (TokenSpec::unchecked) is listed as skipped.
//   - TokenDefaults: every token set explicitly to the default tokensOf() lists changes nothing drawn.
//   - FeatureLooks: for each linked feature with controls (LinkedFeature::controls, which the drawing checks draw too),
//     where the skin's look of it comes from, noted: its own, inherited (from a base skin, imlui_skin's BASE), or the
//     feature's neutral look; a feature requireOwnLooks() names (imlui_add_skin_tests' REQUIRE_OWN) fails unless own.
//
// Lua designs (imlui_add_skin_tests' DESIGNS: scripts that call registerDesign, loadDesignScripts()) are checked like
// skins, `SkinTest.<Check>/<design>`: each check runs the scripts first (each one's folder mounted at
// app:/designs/<n>/), TextStyles checks the design's fonts, Icons that each of its icon aliases draws, and SkinSwitch
// switches between the designs and the skins they are built on too.
export module imlui.testing.skin_tests;

import std;

import lua;
import imgui;
import imlui.calendar;
import imlui.color;
import imlui.controls;
import imlui.features.linked;
import imlui.features.looks;
import imlui.lua.design_table;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.font_library;
import imlui.theme.icon_pack;
import imlui.theme.icons;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.theme_for;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.widgets.card;
import imlui.widgets.surface;
import imlui.testing.contrast;
import imlui.testing.draw_signature;
import imlui.testing.headless_frame;
import imlui.testing.leak_metrics;

export namespace imlui::testing {

/// What one check of the kit found on one skin: its failures, each a message, and its notes (what it measured, for the
/// log).
class SkinTestReport {
public:
    void fail(std::string message);
    void note(std::string message);
    [[nodiscard]] const std::vector<std::string>& failures() const { return m_failures; }
    [[nodiscard]] const std::vector<std::string>& notes() const { return m_notes; }

private:
    std::vector<std::string> m_failures;
    std::vector<std::string> m_notes;
};

/// One check of the kit.
struct SkinTest {
    std::string_view name;    ///< "Footprints", "TextContrast", ...: `SkinTest.<name>/<skin>` in GoogleTest
    std::string_view summary; ///< what it checks, in a line
    void (*run)(std::string_view skin, SkinTestReport& report) = nullptr;
};

/// Every check, in the order they run.
[[nodiscard]] std::span<const SkinTest> skinTests();

/// The skins a test program checks: the skins it links (imlui_set_skins' list, linkedSkins()), in order.
[[nodiscard]] std::vector<std::string> skinsUnderTest();

/// Runs the design scripts `files` (Lua files that call registerDesign, imlui_add_skin_tests' DESIGNS), the n-th with
/// its folder mounted at app:/designs/<n>/ (so its relative font names resolve there, each script's apart), and keeps
/// them: every check runs them again first, in its own Lua state. Returns the Lua designs they registered, in the
/// order they registered them, or the first script's error. Main thread only, before the checks run.
[[nodiscard]] std::expected<std::vector<std::string>, std::string>
loadDesignScripts(std::vector<std::filesystem::path> files);
/// The Lua designs a test program checks: loadDesignScripts()'s.
[[nodiscard]] std::vector<std::string> designsUnderTest();

/// Makes the check FeatureLooks fail for a skin whose look of one of `features` is a base's or the feature's neutral one
/// (imlui_add_skin_tests' REQUIRE_OWN). Main thread only, before the checks run.
void requireOwnLooks(std::vector<std::string> features);

/// Runs `test` on the registered skin `skin` in a headless frame of its own, its findings in `report`. Never throws: a
/// check that can't go on (an exception included) is a failure. Main thread only, one at a time.
void runSkinTest(const SkinTest& test, std::string_view skin, SkinTestReport& report);

/// The least contrast the kit asks of disabled text. WCAG 2 sets none (1.4.3 exempts the text of an inactive control,
/// so its 3:1 for large text doesn't apply either), and the designs dim it on purpose below 3:1: Material 3's 38% of
/// onSurface measures 2.15:1 at its lowest (light) and Fluent 2's neutralForegroundDisabled 1.58:1 (#BDBDBD on a
/// subtle fill, light). This only asks that it still shows as text: a disabled label drawn in its own background's
/// color (1:1, the bug that set it) fails.
inline constexpr float disabledTextContrast = 1.5f;

} // namespace imlui::testing

module :private;

// The checks' own names live in a namespace of their own: no other module declares anything in it, so its anonymous
// namespace can't clash with another module's (CODE_STYLE.md).
namespace imlui::testing::skin_kit {

namespace {

// ------------------------------------------------------------------ design scripts

/// loadDesignScripts()'s files and the designs they registered.
std::vector<std::filesystem::path> kitDesignScripts;
std::vector<std::string> kitDesigns;

/// Mounts each design script's folder at a folder of its own, app:/designs/<n>/ in `h` (two scripts of one file name,
/// or two folders with files of one name, stay apart), and runs each script there (ui.__load, as an app's own script
/// is loaded): its designs registered again, in this Lua state. The first error, "" when none.
std::string runDesignScripts(HeadlessFrame& h) {
    for (std::size_t i = 0; i < kitDesignScripts.size(); ++i) {
        const std::filesystem::path& file = kitDesignScripts[i];
        const std::string folder = std::format("app:/designs/{}/", i + 1);
        h.resources().mount(folder, std::make_shared<DirectoryMount>(file.parent_path()));
        const std::string error =
            h.run(std::format("ui.__load([==[{}{}]==])", folder, file.filename().generic_string()));
        if (!error.empty()) return std::format("{}: {}", file.generic_string(), error);
    }
    return {};
}

// ------------------------------------------------------------------ reporting

/// The report of the check running (runSkinTest()).
SkinTestReport* kitReport = nullptr;

/// Thrown to end a check that can't go on (its failure already reported).
struct KitAbort {};

/// A failure, its message streamed in: `fail() << "what" << value;`, reported when the statement ends.
class KitFailure {
public:
    KitFailure() = default;
    ~KitFailure() {
        if (kitReport) kitReport->fail(m_text.str());
    }
    KitFailure(const KitFailure&) = delete;
    KitFailure& operator=(const KitFailure&) = delete;
    KitFailure(KitFailure&&) = delete;
    KitFailure& operator=(KitFailure&&) = delete;

    template <class T>
    KitFailure& operator<<(const T& v) {
        m_text << v;
        return *this;
    }

private:
    std::ostringstream m_text;
};

KitFailure fail() { return {}; }

void note(std::string text) {
    if (kitReport) kitReport->note(std::move(text));
}

/// Fails with `what` and ends the check unless `ok`.
void require(bool ok, std::string_view what) {
    if (ok) return;
    fail() << what;
    throw KitAbort{};
}

void expectNear(float value, float expected, float tolerance, std::string_view what) {
    if (!(std::abs(value - expected) <= tolerance)) fail() << what << ": " << value << ", expected " << expected;
}

/// The display, pixels: room for a control's variants stacked, the longest label included.
constexpr float displayW = 1600.0f, displayH = 2400.0f;

/// How far a footprint may be from the size function's, pixels: none (both come from the same arithmetic).
constexpr float footprintTolerance = 0.01f;

/// Draws what the check sets (`body`) through the active skin, in the root window.
class KitComposite final : public Element {
public:
    static void declare(TypeBuilder<KitComposite>&) {}
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return ImVec2{displayW, displayH}; }
    void render(Frame&) override {
        if (body) body(skin());
    }

    static inline std::function<void(const Skin&)> body;
};

// ------------------------------------------------------------------ stacks

/// Everything a call must leave as it found it.
struct KitStacks {
    ImGuiErrorRecoveryState imgui{};
    ImGuiWindow* window = nullptr;
    int itemWidths = 0;
    std::size_t surfaces = 0;
    std::size_t cards = 0;
    std::vector<Skin::ScopeDepth> scopes;
};

KitStacks kitStacks() {
    KitStacks s;
    ImGui::ErrorRecoveryStoreState(&s.imgui);
    s.window = ImGui::GetCurrentWindow();
    s.itemWidths = s.window->DC.ItemWidthStack.Size;
    s.surfaces = widgets::surfaceDepth();
    s.cards = widgets::cardDepth();
    s.scopes = skin().scopeDepths();
    return s;
}

/// What differs between `a` (before) and `b` (after), "" when nothing.
std::string stackDiff(const KitStacks& a, const KitStacks& b) {
    std::string out;
    const auto cmp = [&](std::string_view name, auto x, auto y) {
        if (x != y) out += std::format(" {} {} -> {};", name, x, y);
    };
    cmp("windows", a.imgui.SizeOfWindowStack, b.imgui.SizeOfWindowStack);
    cmp("ids", a.imgui.SizeOfIDStack, b.imgui.SizeOfIDStack);
    cmp("trees", a.imgui.SizeOfTreeStack, b.imgui.SizeOfTreeStack);
    cmp("colors", a.imgui.SizeOfColorStack, b.imgui.SizeOfColorStack);
    cmp("styleVars", a.imgui.SizeOfStyleVarStack, b.imgui.SizeOfStyleVarStack);
    cmp("fonts", a.imgui.SizeOfFontStack, b.imgui.SizeOfFontStack);
    cmp("focusScopes", a.imgui.SizeOfFocusScopeStack, b.imgui.SizeOfFocusScopeStack);
    cmp("groups", a.imgui.SizeOfGroupStack, b.imgui.SizeOfGroupStack);
    cmp("itemFlags", a.imgui.SizeOfItemFlagsStack, b.imgui.SizeOfItemFlagsStack);
    cmp("popups", a.imgui.SizeOfBeginPopupStack, b.imgui.SizeOfBeginPopupStack);
    cmp("disabled", a.imgui.SizeOfDisabledStack, b.imgui.SizeOfDisabledStack);
    cmp("itemWidths", a.itemWidths, b.itemWidths);
    cmp("surfaces", a.surfaces, b.surfaces);
    cmp("cards", a.cards, b.cards);
    for (const Skin::ScopeDepth& before : a.scopes) {
        const auto it = std::ranges::find(b.scopes, before.name, &Skin::ScopeDepth::name);
        cmp(before.name, before.depth, it == b.scopes.end() ? std::size_t{0} : it->depth);
    }
    if (a.window != b.window) out += " the current window changed;";
    return out;
}

/// Puts the stacks back to `s` after a call left them changed (as imlui.lua.protected_render does after a Lua error),
/// so one unbalanced call is a failure of its own instead of an ImGui assertion later in the frame.
void recover(const KitStacks& s) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const auto callback = g.ErrorCallback; // the stacks found changed were reported already
    g.ErrorCallback = nullptr;
    ImGuiIO& io = ImGui::GetIO();
    const bool asserts = io.ConfigErrorRecoveryEnableAssert, log = io.ConfigErrorRecoveryEnableDebugLog,
               tip = io.ConfigErrorRecoveryEnableTooltip;
    io.ConfigErrorRecoveryEnableAssert = io.ConfigErrorRecoveryEnableDebugLog = io.ConfigErrorRecoveryEnableTooltip =
        false;
    ImGui::ErrorRecoveryTryToRecoverState(&s.imgui);
    io.ConfigErrorRecoveryEnableAssert = asserts;
    io.ConfigErrorRecoveryEnableDebugLog = log;
    io.ConfigErrorRecoveryEnableTooltip = tip;
    g.ErrorCallback = callback;
    while (ImGui::GetCurrentWindow()->DC.ItemWidthStack.Size > s.itemWidths)
        ImGui::PopItemWidth();
    widgets::restoreSurfaceDepth(s.surfaces);
    widgets::restoreCardDepth(s.cards);
    skin().restoreScopes(s.scopes);
}

/// The errors ImGui recovered from in a check (its recoverable user errors: an End() finding a PushID() left open
/// inside a popup a composite drew, ...). The kit turns ImGui's assertion on them off, so a skin's mistake is a
/// failure naming it instead of an abort.
std::vector<std::string> kitImGuiErrors;

/// Records ImGui's recoverable errors instead of asserting on them (in the current context).
void catchImGuiErrors() {
    kitImGuiErrors.clear();
    ImGuiContext& g = *ImGui::GetCurrentContext();
    g.ErrorCallback = [](ImGuiContext*, void*, const char* msg) { kitImGuiErrors.emplace_back(msg); };
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigErrorRecoveryEnableAssert = false;
    io.ConfigErrorRecoveryEnableDebugLog = false;
    io.ConfigErrorRecoveryEnableTooltip = false;
}

/// The unbalanced calls a check found, and how many of them it lists.
int unbalancedCalls = 0;
constexpr int maxReported = 20;

/// Runs `call` and fails, naming `what`, when it left a stack changed (and puts the stacks back).
template <class F>
void balanced(std::string_view what, F&& call) {
    const KitStacks before = kitStacks();
    std::forward<F>(call)();
    if (const std::string diff = stackDiff(before, kitStacks()); !diff.empty()) {
        if (++unbalancedCalls <= maxReported)
            fail() << what << " left the stacks changed:" << diff;
        else if (unbalancedCalls == maxReported + 1)
            fail() << "more calls left the stacks changed (only the first " << maxReported << " are listed)";
        recover(before);
    }
}

// ------------------------------------------------------------------ the controls

/// The labels each control is drawn with: a word, none (an ID only, as an element without text passes), and one longer
/// than the display is wide.
constexpr std::array<const char*, 3> labels{
    "Label",
    "##empty",
    "A long label that runs well past the natural width of every control, so that each of them has to decide whether "
    "it grows with it, cuts it or wraps it, and still takes the room it said it would take, whatever it decides##long",
};
/// The app icons the tests pass: none, a real glyph and a name no pack has. The real one is qualified,
/// "<the skin's pack>:home" (set in SetUp; "app_icon:home", a placeholder, when the pack has no "home"), so the
/// recorder tells it from the names a skin draws itself, which are plain: a skin that drew "home" for a control is
/// still checked against its iconNames().
std::array<std::string, 3> icons{"", "app_icon:home", "no_such_icon_name"};
/// The widths (the md:: convention): natural, fixed, fill.
constexpr std::array<float, 3> widths{0.0f, 240.0f, -1.0f};

/// `width` as an element that resolves its width passes it: a fixed one as it is, else the room at the cursor.
float resolvedWidth(float width) { return width > 0.0f ? width : ImGui::GetContentRegionAvail().x; }
/// A navigation bar or rail destination's width: the NavigationBar and NavigationRail elements pass their share of
/// the bar, never 0 or -1; 96 stands for it at a natural width.
float destinationWidth(float width) { return width > 0.0f ? width : 96.0f; }

/// The center of the last item.
ImVec2 itemCenter() {
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    return {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
}

/// The part of `label` a control shows (before "##").
std::string_view visible(const char* label) {
    const std::string_view s{label};
    return s.substr(0, s.find("##"));
}

/// The values a control edits, one set per variant (kept across frames, as an element keeps them).
struct Values {
    bool b = false;
    double d = 40.0;
    int i = 0;
    std::string text = "Text";
    Color color{0.2f, 0.4f, 0.6f, 1.0f};
};

/// One way to draw a control.
struct Args {
    const char* label;
    std::string_view icon;
    bool on; ///< checked, selected, outlined, toggled: the control's second look
    float width;
    Values& v;
};

using Draw = std::function<void(const Skin&, Args&)>;
using Size = std::function<ImVec2(const Skin&, const Args&)>;

/// A control: how to draw it and, when it has one, its size function for the same arguments.
struct Control {
    std::string name;
    Draw draw;
    Size size{};                            ///< empty: the control has no size function (a menu row)
    ControlKind kind = ControlKind::Button; ///< what drawOutset() is asked about (controls() sets it from the name)
    Outset (*outset)() = nullptr;           ///< a feature's control: its look's drawOutset(), instead of the skin's
};

/// What `c` may draw past its item rect: its feature look's outset, else the skin's for its kind.
Outset outsetOf(const Skin& s, const Control& c) { return c.outset ? c.outset() : s.drawOutset(c.kind); }

/// The kind of the control named `name` (controls()' names: "<kind> <variant>").
ControlKind kindOf(std::string_view name) {
    static constexpr std::array<std::pair<std::string_view, ControlKind>, 25> kinds{{
        {"button", ControlKind::Button},
        {"iconButton", ControlKind::IconButton},
        {"checkbox", ControlKind::Checkbox},
        {"radio", ControlKind::Radio},
        {"switch", ControlKind::Switch},
        {"chip", ControlKind::Chip},
        {"segmented", ControlKind::Segmented},
        {"slider", ControlKind::Slider},
        {"progress", ControlKind::Progress},
        {"circularProgress", ControlKind::CircularProgress},
        {"textField", ControlKind::TextField},
        {"spinBox", ControlKind::SpinBox},
        {"dropdown", ControlKind::Dropdown},
        {"colorField", ControlKind::ColorField},
        {"calendar", ControlKind::Calendar},
        {"listItem", ControlKind::ListItem},
        {"expander", ControlKind::Expander},
        {"menuItem", ControlKind::MenuItem},
        {"tabs", ControlKind::Tabs},
        {"navigationItem", ControlKind::NavigationItem},
        {"navigationBarItem", ControlKind::NavigationBarItem},
        {"navigationRailItem", ControlKind::NavigationRailItem},
        {"divider", ControlKind::Divider},
        {"captionButton", ControlKind::CaptionButton},
        {"card", ControlKind::Card},
    }};
    const std::string_view first = name.substr(0, name.find(' '));
    for (const auto& [prefix, kind] : kinds)
        if (first == prefix) return kind;
    return ControlKind::Button;
}

/// The items of a segmented button or a dropdown with `label`.
std::vector<std::string> itemsFor(const Args& a) { return {std::string{visible(a.label)}, "Two", "Three"}; }

constexpr calendar::Date calendarDay{std::chrono::year{2026}, std::chrono::December, std::chrono::day{18}};
CalendarOptions calendarOptions(const Args& a) {
    static const calendar::Locale english;
    CalendarOptions o;
    o.selected = calendarDay;
    o.today = calendar::addDays(calendarDay, -11);
    o.limits.min = calendar::addDays(calendarDay, -20);
    o.locale = &english;
    o.width = a.width;
    o.large = a.on;
    o.clearable = a.on;
    return o;
}

TextFieldOptions textFieldOptions(const Args& a, bool multiline, bool password) {
    TextFieldOptions o;
    o.label = visible(a.label);
    o.placeholder = "Placeholder";
    o.leadingIcon = a.icon;
    o.trailingIcon = a.on ? a.icon : std::string_view{};
    o.supporting = a.on ? "Supporting text" : "";
    o.field = {.required = a.on, .horizontal = a.on};
    o.outlined = a.on;
    o.password = password;
    o.multiline = multiline;
    o.error = a.on && !multiline;
    o.width = a.width;
    o.height = multiline ? 96.0f : 0.0f;
    return o;
}

DropdownOptions dropdownOptions(const Args& a) {
    DropdownOptions o;
    o.label = visible(a.label);
    o.leadingIcon = a.icon;
    o.supporting = a.on ? "Supporting text" : "";
    o.field = {.required = a.on, .horizontal = a.on};
    o.outlined = a.on;
    o.width = a.width;
    return o;
}

ListItemOptions listItemOptions(const Args& a) {
    ListItemOptions o;
    o.headline = visible(a.label);
    o.supporting = a.on ? "Supporting text" : "";
    o.leadingIcon = a.icon;
    o.trailingText = a.on ? "9+" : "";
    o.trailingIcon = a.icon;
    o.selected = a.on;
    o.width = a.width;
    return o;
}

std::vector<TabInfo> tabsFor(const Args& a) {
    return {{std::string{visible(a.label)}, std::string{a.icon}}, {"Two", std::string{a.icon}}, {"Three", ""}};
}

/// The caption button `size` a TitleBar gives the skin's buttons (a height of 0: the bar's).
ImVec2 captionSize(const Skin& s) {
    const Skin::TitleBarChrome c = s.titleBarChrome();
    return {c.button.x, c.button.y > 0.0f ? c.button.y : c.height};
}

/// Every control with a draw function, with its size function where it has one.
std::vector<Control> controls() {
    std::vector<Control> out;
    constexpr std::array<std::pair<ButtonVariant, const char*>, 6> buttons{{{ButtonVariant::Filled, "filled"},
                                                                            {ButtonVariant::Tonal, "tonal"},
                                                                            {ButtonVariant::Outlined, "outlined"},
                                                                            {ButtonVariant::Text, "text"},
                                                                            {ButtonVariant::Elevated, "elevated"},
                                                                            {ButtonVariant::Fab, "fab"}}};
    for (const auto& [variant, name] : buttons)
        out.push_back({std::format("button {}", name),
                       [variant](const Skin& s, Args& a) { s.button(a.label, variant, {a.width, 0.0f}, a.icon); },
                       [variant](const Skin& s, const Args& a) {
                           return s.buttonSize(a.label, variant, {a.width, 0.0f}, a.icon);
                       }});
    constexpr std::array<std::pair<IconButtonVariant, const char*>, 4> iconButtons{
        {{IconButtonVariant::Standard, "standard"},
         {IconButtonVariant::Filled, "filled"},
         {IconButtonVariant::Tonal, "tonal"},
         {IconButtonVariant::Outlined, "outlined"}}};
    for (const auto& [variant, name] : iconButtons)
        out.push_back({std::format("iconButton {}", name),
                       [variant](const Skin& s, Args& a) {
                           s.iconButton("##ib", a.icon, variant, a.on, a.on,
                                        a.on ? std::optional{Color{0.8f, 0.1f, 0.1f, 1.0f}} : std::nullopt);
                       },
                       [](const Skin& s, const Args&) { return s.iconButtonSize(); }});
    out.push_back({"checkbox",
                   [](const Skin& s, Args& a) {
                       a.v.b = a.on;
                       s.checkbox(a.label, &a.v.b, false);
                   },
                   [](const Skin& s, const Args& a) { return s.checkboxSize(a.label); }});
    out.push_back({"checkbox mixed",
                   [](const Skin& s, Args& a) {
                       a.v.b = false;
                       s.checkbox(a.label, &a.v.b, true);
                   },
                   [](const Skin& s, const Args& a) { return s.checkboxSize(a.label); }});
    out.push_back({"radio", [](const Skin& s, Args& a) { s.radio(a.label, a.on); },
                   [](const Skin& s, const Args& a) { return s.radioSize(a.label); }});
    out.push_back({"switch",
                   [](const Skin& s, Args& a) {
                       a.v.b = a.on;
                       s.switchToggle(a.label, &a.v.b, a.on);
                   },
                   [](const Skin& s, const Args& a) { return s.switchSize(a.label); }});
    constexpr std::array<std::pair<ChipVariant, const char*>, 4> chips{{{ChipVariant::Filter, "filter"},
                                                                        {ChipVariant::Assist, "assist"},
                                                                        {ChipVariant::Suggestion, "suggestion"},
                                                                        {ChipVariant::Input, "input"}}};
    for (const auto& [variant, name] : chips)
        out.push_back({std::format("chip {}", name),
                       [variant](const Skin& s, Args& a) {
                           s.chip(a.label, a.on, variant, a.icon, variant == ChipVariant::Input);
                       },
                       [variant](const Skin& s, const Args& a) {
                           return s.chipSize(a.label, a.on, variant, a.icon, variant == ChipVariant::Input);
                       }});
    out.push_back({"segmented",
                   [](const Skin& s, Args& a) {
                       const std::vector<std::string> items = itemsFor(a);
                       a.v.i = a.on ? 1 : 0;
                       s.segmented("##seg", items, &a.v.i, a.width,
                                   a.icon.empty() ? std::vector<std::string>{}
                                                  : std::vector<std::string>(3, std::string{a.icon}));
                   },
                   [](const Skin& s, const Args& a) { return s.segmentedSize(itemsFor(a), a.width); }});
    out.push_back(
        {"slider",
         [](const Skin& s, Args& a) { s.slider("##slider", &a.v.d, 0.0, 100.0, a.on ? 10.0 : 0.0, a.width, "%.0f"); },
         [](const Skin& s, const Args& a) { return s.sliderSize(a.width); }});
    out.push_back({"progress", [](const Skin& s, Args& a) { s.progress(a.on ? -1.0f : 0.4f, a.width); },
                   [](const Skin& s, const Args& a) { return s.progressSize(a.width); }});
    out.push_back({"circularProgress",
                   [](const Skin& s, Args& a) {
                       s.circularProgress(a.on ? -1.0f : 0.6f, a.width > 0.0f ? 64.0f : 0.0f, a.on ? 6.0f : 0.0f);
                   },
                   [](const Skin& s, const Args& a) { return s.circularProgressSize(a.width > 0.0f ? 64.0f : 0.0f); }});
    out.push_back({"textField",
                   [](const Skin& s, Args& a) { s.textField("##tf", a.v.text, textFieldOptions(a, false, false)); },
                   [](const Skin& s, const Args& a) { return s.textFieldSize(textFieldOptions(a, false, false)); }});
    out.push_back({"textField password",
                   [](const Skin& s, Args& a) { s.textField("##tf", a.v.text, textFieldOptions(a, false, true)); },
                   [](const Skin& s, const Args& a) { return s.textFieldSize(textFieldOptions(a, false, true)); }});
    out.push_back({"textField multiline",
                   [](const Skin& s, Args& a) { s.textField("##tf", a.v.text, textFieldOptions(a, true, false)); },
                   [](const Skin& s, const Args& a) { return s.textFieldSize(textFieldOptions(a, true, false)); }});
    out.push_back({"spinBox",
                   [](const Skin& s, Args& a) {
                       s.spinBox("##spin", &a.v.d, 0.0, 100.0, 1.0, a.on ? 2 : 0, visible(a.label), a.width, a.on,
                                 {.required = a.on, .horizontal = a.on});
                   },
                   [](const Skin& s, const Args& a) {
                       return s.spinBoxSize(visible(a.label), a.width, a.on, {.required = a.on, .horizontal = a.on});
                   }});
    out.push_back({"dropdown",
                   [](const Skin& s, Args& a) {
                       const std::vector<std::string> items = itemsFor(a);
                       s.dropdown("##dd", items, &a.v.i, dropdownOptions(a),
                                  a.icon.empty() ? std::vector<std::string>{}
                                                 : std::vector<std::string>(3, std::string{a.icon}));
                   },
                   [](const Skin& s, const Args& a) { return s.dropdownSize(dropdownOptions(a)); }});
    out.push_back({"colorField",
                   [](const Skin& s, Args& a) {
                       s.colorField("##color", &a.v.color, visible(a.label), a.on, a.width,
                                    {.required = a.on, .horizontal = a.on});
                   },
                   [](const Skin& s, const Args& a) {
                       return s.colorFieldSize(a.v.color, visible(a.label), a.width,
                                               {.required = a.on, .horizontal = a.on});
                   }});
    // A picker's field: the text typed in, or the whole field a button.
    for (const auto& [opener, name] :
         {std::pair{FieldOpener::Typed, "typed"}, std::pair{FieldOpener::Button, "button"}})
        out.push_back({std::format("textField opener {}", name),
                       [opener](const Skin& s, Args& a) {
                           TextFieldOptions o = textFieldOptions(a, false, false);
                           o.trailingIcon = s.pickerChrome().dateIcon;
                           o.opener = opener;
                           s.textField("##tf", a.v.text, o);
                       },
                       [](const Skin& s, const Args& a) {
                           TextFieldOptions o = textFieldOptions(a, false, false);
                           o.trailingIcon = s.pickerChrome().dateIcon;
                           return s.textFieldSize(o);
                       }});
    for (const CalendarView view : {CalendarView::Days, CalendarView::Months, CalendarView::Years})
        out.push_back({std::format("calendar {}", static_cast<int>(view)),
                       [view](const Skin& s, Args& a) {
                           CalendarState st;
                           st.month = calendar::monthOf(calendarDay);
                           st.focus = calendarDay;
                           st.selected = calendarDay;
                           st.view = view;
                           st.firstYear = 2020;
                           s.calendar("##calendar", st, calendarOptions(a));
                       },
                       [](const Skin& s, const Args& a) { return s.calendarSize(calendarOptions(a)); }});
    out.push_back({"listItem", [](const Skin& s, Args& a) { s.listItem("##li", listItemOptions(a)); },
                   [](const Skin& s, const Args& a) { return s.listItemSize(listItemOptions(a)); }});
    out.push_back(
        {"expander",
         [](const Skin& s, Args& a) {
             a.v.b = a.on;
             s.expander("##exp", visible(a.label), a.on ? "Supporting text" : "", &a.v.b, a.width);
         },
         [](const Skin& s, const Args& a) { return s.expanderSize(a.on ? "Supporting text" : "", a.width); }});
    out.push_back({"tabs",
                   [](const Skin& s, Args& a) {
                       a.v.i = a.on ? 1 : 0;
                       s.tabs("##tabs", tabsFor(a), &a.v.i, a.on, a.width);
                   },
                   [](const Skin& s, const Args& a) { return s.tabsSize(tabsFor(a), a.on, a.width); }});
    out.push_back({"navigationItem",
                   [](const Skin& s, Args& a) {
                       s.navigationItem("##nav", a.icon, visible(a.label), a.on, a.on ? "3" : "", a.width);
                   },
                   [](const Skin& s, const Args& a) { return s.navigationItemSize(a.width); }});
    out.push_back({"navigationBarItem",
                   [](const Skin& s, Args& a) {
                       s.navigationBarItem("##nav", a.icon, visible(a.label), a.on, a.on ? "." : "",
                                           destinationWidth(a.width));
                   },
                   [](const Skin& s, const Args& a) { return s.navigationBarItemSize(destinationWidth(a.width)); }});
    out.push_back({"navigationRailItem",
                   [](const Skin& s, Args& a) {
                       s.navigationRailItem("##nav", a.icon, visible(a.label), a.on, a.on ? "12" : "",
                                            destinationWidth(a.width));
                   },
                   [](const Skin& s, const Args& a) { return s.navigationRailItemSize(destinationWidth(a.width)); }});
    // The Divider element passes a resolved width (its `width`, or the room it has), never 0 or -1.
    out.push_back(
        {"divider",
         [](const Skin& s, Args& a) { s.divider(a.on ? 16.0f : 0.0f, a.on ? 8.0f : 0.0f, resolvedWidth(a.width)); },
         [](const Skin& s, const Args& a) { return s.dividerSize(resolvedWidth(a.width)); }});
    // Vertical: the Divider element passes its resolved height (its `height`, or 24dp), never 0 or -1.
    out.push_back(
        {"divider vertical",
         [](const Skin& s, Args& a) {
             s.verticalDivider(a.on ? 8.0f : 0.0f, a.on ? 4.0f : 0.0f, a.width > 0.0f ? a.width : dp(24));
         },
         [](const Skin& s, const Args& a) { return s.verticalDividerSize(a.width > 0.0f ? a.width : dp(24)); }});
    // The linked features' controls (LinkedFeature::controls), drawn by the feature's look for the active skin.
    for (const LinkedFeature& f : linkedFeatures()) {
        if (!f.controls) continue;
        for (const FeatureControl& fc : f.controls()) {
            const auto args = [](const Args& a) {
                return FeatureControlArgs{.label = a.label, .icon = a.icon, .on = a.on, .width = a.width};
            };
            Control c{std::format("{} {}", f.name, fc.name), [draw = fc.draw, args](const Skin&, Args& a) {
                          draw(args(a));
                      }};
            if (fc.size) c.size = [size = fc.size, args](const Skin&, const Args& a) { return size(args(a)); };
            if (fc.outset) c.outset = fc.outset;
            out.push_back(std::move(c));
        }
    }
    constexpr std::array<std::pair<CaptionButton, const char*>, 4> captions{{{CaptionButton::Minimize, "minimize"},
                                                                             {CaptionButton::Maximize, "maximize"},
                                                                             {CaptionButton::Restore, "restore"},
                                                                             {CaptionButton::Close, "close"}}};
    for (const auto& [kind, name] : captions)
        out.push_back({std::format("captionButton {}", name),
                       [kind](const Skin& s, Args& a) { s.captionButton("##caption", kind, captionSize(s), a.on); },
                       [](const Skin& s, const Args&) { return captionSize(s); }});
    out.push_back({"menuItem", [](const Skin& s, Args& a) {
                       MenuItemOptions o;
                       o.label = visible(a.label);
                       o.icon = a.icon;
                       o.shortcut = a.on ? "Ctrl+S" : "";
                       o.subText = a.on ? "Second line" : "";
                       o.reserveIcon = true;
                       o.checkable = a.on;
                       o.checked = a.on;
                       o.selected = a.on;
                       s.menuItem("##mi", o);
                   }});
    for (Control& c : out)
        c.kind = kindOf(c.name);
    return out;
}

// ------------------------------------------------------------------ looks

/// The token presets: Fluent 2's small, medium and large sizes (docs/theming.md, Tokens), generic tokens any design
/// takes.
struct Preset {
    const char* name;
    const char* tokens;
};
constexpr std::array<Preset, 3> presets{{
    {"small", "{ controlHeight = 24, paddingX = 8, iconSize = 16 }"},
    {"medium", "{}"},
    {"large", "{ controlHeight = 40, paddingX = 16, iconSize = 24 }"},
}};

/// A theme mode, a preset and a scale the footprints are checked at.
struct Look {
    bool dark = false;
    const Preset* preset = &presets[1];
    float scale = 1.0f; ///< the monitor's (setContentScale)
    float zoom = 1.0f;  ///< the user's (setZoom)

    [[nodiscard]] std::string name() const {
        return std::format("{} {} scale {} zoom {}", dark ? "dark" : "light", preset->name, scale, zoom);
    }
};

std::vector<Look> footprintLooks() {
    std::vector<Look> out;
    for (const bool dark : {false, true})
        for (const Preset& p : presets)
            out.push_back({.dark = dark, .preset = &p});
    for (const bool dark : {false, true}) {
        out.push_back({.dark = dark, .scale = 1.5f});
        out.push_back({.dark = dark, .zoom = 0.8f});
    }
    return out;
}

// ------------------------------------------------------------------ draw lists

/// What a frame drew, as one number: each draw list's drawListSignature() (not texture coordinates, nor where a font
/// atlas repacked mid-frame split a command), in order.
std::uint64_t drawSignature(const ImDrawData& data) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (const ImDrawList* list : data.CmdLists) {
        h ^= drawListSignature(*list);
        h *= 0x100000001b3ull;
    }
    return h;
}

/// A rect that grows to hold what is added to it.
struct KitExtent {
    int triangles = 0; ///< how many visible triangles it spans
    ImVec2 min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    ImVec2 max{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    [[nodiscard]] bool empty() const { return min.x > max.x || min.y > max.y; }
};

/// Where the triangles of `dl`'s indices [from, to) show: each triangle's visible vertices (alpha above 0: an
/// anti-aliased fringe fades out to its outer ones) clipped to its command's clip rect.
KitExtent drawnExtent(const ImDrawList& dl, unsigned from, unsigned to) {
    KitExtent e;
    for (const ImDrawCmd& cmd : dl.CmdBuffer) {
        if (cmd.UserCallback) continue;
        const unsigned b = std::max(cmd.IdxOffset, from), end = std::min(cmd.IdxOffset + cmd.ElemCount, to);
        for (unsigned i = b; i + 3 <= end; i += 3) {
            KitExtent t;
            for (unsigned k = 0; k < 3; ++k) {
                const ImDrawVert& v =
                    dl.VtxBuffer[static_cast<int>(cmd.VtxOffset + dl.IdxBuffer[static_cast<int>(i + k)])];
                if ((v.col >> 24) == 0) continue;
                t.min = {std::min(t.min.x, v.pos.x), std::min(t.min.y, v.pos.y)};
                t.max = {std::max(t.max.x, v.pos.x), std::max(t.max.y, v.pos.y)};
            }
            if (t.empty()) continue;
            t.min = {std::max(t.min.x, cmd.ClipRect.x), std::max(t.min.y, cmd.ClipRect.y)};
            t.max = {std::min(t.max.x, cmd.ClipRect.z), std::min(t.max.y, cmd.ClipRect.w)};
            if (t.empty()) continue;
            e.min = {std::min(e.min.x, t.min.x), std::min(e.min.y, t.min.y)};
            e.max = {std::max(e.max.x, t.max.x), std::max(e.max.y, t.max.y)};
            ++e.triangles;
        }
    }
    return e;
}

/// What a run of the token checks' scenario drew: the ImGui style (styleSignature) and, per frame, each draw list's
/// signature, in the frame's order.
struct KitFrames {
    std::uint64_t style = 0;
    std::vector<std::vector<std::uint64_t>> frames;
};

/// ImGui's style as one number: its colors as ImGui draws them (8 bits a channel) and its metrics.
std::uint64_t styleSignature(const ImGuiStyle& st) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const auto mix = [&](std::uint32_t v) {
        h ^= v;
        h *= 0x100000001b3ull;
    };
    const auto mixF = [&](float v) { mix(std::bit_cast<std::uint32_t>(v)); };
    const auto mixV = [&](ImVec2 v) {
        mixF(v.x);
        mixF(v.y);
    };
    for (const ImVec4& c : st.Colors)
        mix(ImGui::ColorConvertFloat4ToU32(c));
    for (const float v :
         {st.Alpha, st.DisabledAlpha, st.WindowRounding, st.WindowBorderSize, st.ChildRounding, st.ChildBorderSize,
          st.PopupRounding, st.PopupBorderSize, st.FrameRounding, st.FrameBorderSize, st.IndentSpacing,
          st.ScrollbarSize, st.ScrollbarRounding, st.GrabMinSize, st.GrabRounding, st.TabRounding, st.TabBorderSize})
        mixF(v);
    for (const ImVec2 v : {st.WindowPadding, st.WindowMinSize, st.FramePadding, st.ItemSpacing, st.ItemInnerSpacing,
                           st.CellPadding, st.TouchExtraPadding, st.ButtonTextAlign, st.SelectableTextAlign})
        mixV(v);
    return h;
}

/// Where `run` draws differently from `base` (frame index; -1 for the style), counting only what `base` and `again`
/// (the same run done twice) agree on: what moves with the clock (a spinner) is left out. nullopt: nowhere.
std::optional<std::ptrdiff_t> firstDifference(const KitFrames& base, const KitFrames& again, const KitFrames& run) {
    if (base.style == again.style && run.style != base.style) return -1;
    const std::size_t n = std::min({base.frames.size(), again.frames.size(), run.frames.size()});
    for (std::size_t f = 0; f < n; ++f) {
        const std::vector<std::uint64_t>&b = base.frames[f], &a = again.frames[f], &r = run.frames[f];
        if (a.size() != b.size()) continue; // not the same twice
        if (r.size() != b.size()) return static_cast<std::ptrdiff_t>(f);
        for (std::size_t l = 0; l < b.size(); ++l)
            if (a[l] == b[l] && r[l] != b[l]) return static_cast<std::ptrdiff_t>(f);
    }
    return std::nullopt;
}

/// How many of `base`'s draw lists `again` drew the same: what the token checks compare.
std::size_t stableLists(const KitFrames& base, const KitFrames& again) {
    std::size_t out = 0;
    for (std::size_t f = 0; f < std::min(base.frames.size(), again.frames.size()); ++f)
        if (base.frames[f].size() == again.frames[f].size())
            for (std::size_t l = 0; l < base.frames[f].size(); ++l)
                out += base.frames[f][l] == again.frames[f][l] ? 1 : 0;
    return out;
}

/// `value` as a Lua literal.
std::string luaLiteral(const TokenValue& value) {
    if (const float* f = std::get_if<float>(&value)) return std::format("{}", *f);
    if (const bool* b = std::get_if<bool>(&value)) return *b ? "true" : "false";
    return std::format("\"{}\"", std::get<std::string>(value));
}

/// Values of token `spec` other than `value`, clearly so, as Lua literals, to try in order: a number moved by 30% of
/// its range up, then down (each within the range: a radius past a pill's may change nothing one way), a bool flipped,
/// another choice, magenta (green for a magenta token).
std::vector<std::string> perturbedTokens(const TokenSpec& spec, const TokenValue& value) {
    switch (spec.kind) {
    case TokenKind::Number: {
        const float v = std::get<float>(value), step = (spec.max - spec.min) * 0.3f;
        std::vector<std::string> out;
        for (const float p : {std::min(v + step, spec.max), std::max(v - step, spec.min)})
            if (p != v) out.push_back(luaLiteral(p));
        return out;
    }
    case TokenKind::Bool: return {luaLiteral(!std::get<bool>(value))};
    case TokenKind::Enum:
        for (const std::string_view choice : spec.choices)
            if (choice != std::get<std::string>(value)) return {luaLiteral(std::string{choice})};
        return {};
    case TokenKind::Color:
        return {luaLiteral(std::string{std::get<std::string>(value).starts_with("#FF00FF") ? "#00FF00" : "#FF00FF"})};
    }
    return {};
}

// ------------------------------------------------------------------ the fixture

/// A skin under test in a headless frame: registers SkinKitComposite, selects the skin, records the icons its controls
/// draw; finish() checks what every check checks at its end.
class Fixture {
public:
    explicit Fixture(std::string_view skinName);
    ~Fixture();
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;
    Fixture(Fixture&&) = delete;
    Fixture& operator=(Fixture&&) = delete;

    /// What every check checks at its end: the icons drawn, no script error, no ImGui error.
    void finish();

    void footprints();
    void disabledFootprints();
    void states();
    void cards();
    void dialogs();
    void menus();
    void overlays();
    void chromeQueries();
    void iconsResolve();
    void textStyles();
    void textContrast();
    void visibleFocus();
    void bounds();
    void declaredTokens();
    void tokenDefaults();
    void featureLooks();

private:
    /// Makes `look` the theme (between frames, as the Engine does), with the skin under test.
    void apply(const Look& look);
    /// Renders `frames` frames drawing `body` at the root window's start.
    void render(std::function<void(const Skin&)> body, int frames = 1);
    /// A key pressed and released (two frames of `body`).
    void key(ImGuiKey k, const std::function<void(const Skin&)>& body);
    static void mouse(ImVec2 at, std::optional<bool> down = std::nullopt);
    static ImVec2 away() { return {displayW - 2.0f, displayH - 2.0f}; }
    /// Draws every variant of `c` stacked down the window and checks each one's footprint and stacks.
    void checkFootprints(const Control& c, const std::string& at, bool disabled);
    /// states(), dialogs(), menus() and overlays() in one mode, its theme applied already: the token checks' scenario.
    void statesIn(bool dark);
    void dialogsIn(bool dark);
    void menusIn(bool dark);
    void overlaysIn(bool dark);
    /// The token scenario in mode `dark` with `tokens` (a Lua expression, "" for none) the theme's: overlays, menus,
    /// dialogs, states, each frame's draw lists hashed; after each part, stops early once `enough(what it recorded)`.
    KitFrames recordScenario(bool dark, const std::string& tokens,
                             const std::function<bool(const KitFrames&)>& enough = {});

    std::string m_skin;
    std::string m_tokens; ///< apply()'s theme `tokens` (a Lua expression) when not empty, over its look's preset
    std::function<void()> m_afterRender; ///< called after each frame's ImGui::Render, while its draw data is there
    HeadlessFrame m_h;
    std::array<Values, labels.size() * icons.size() * 2> m_values{};
    std::string m_iconPack;                        ///< the skin's design's pack
    std::set<std::string, std::less<>> m_declared; ///< its iconNames()
    std::set<std::string, std::less<>> m_drawn;    ///< the icons its controls drew
};

Fixture::Fixture(std::string_view skinName)
    : m_skin{skinName},
      m_h{HeadlessFrame::Options{
          .width = displayW, .height = displayH, .builtins = true, .applyThemes = false, .afterRender = [this] {
              if (m_afterRender) m_afterRender();
          }}} {
    m_h.registerType<KitComposite>("SkinKitComposite");
    unbalancedCalls = 0;
    catchImGuiErrors();
    require(runDesignScripts(m_h).empty(), "the design scripts didn't run");
    require(skinOf(m_skin).has_value(), std::format("no skin or design '{}' is registered", m_skin));
    require(m_h.run("root = SkinKitComposite {}").empty(), "the composite element didn't start");
    apply({});
    require(!skin().name().empty(), "the skin has no name");
    m_iconPack = std::string{activeIconPack()};
    for (const std::string_view name : skin().iconNames())
        m_declared.emplace(name);
    icons[1] = !m_iconPack.empty() && iconPackCode(m_iconPack, "home") != 0 ? std::format("{}:home", m_iconPack)
                                                                            : std::string{"app_icon:home"};
    // Every icon the controls draw from here on, the app icons the checks pass left out (by their exact names):
    // checked in finish().
    setIconDrawRecorder([this](std::string_view name) {
        if (name != icons[1] && name != icons[2]) m_drawn.emplace(name);
    });
}

Fixture::~Fixture() {
    setIconDrawRecorder({});
    KitComposite::body = nullptr;
    m_afterRender = nullptr;
    setZoom(1.0f);
    setContentScale(1.0f);
    setTheme(Theme{});
    applyPendingTheme();
}

void Fixture::finish() {
    // The skin draws only the names it lists, from its own pack.
    for (const std::string& name : m_drawn) {
        if (!m_declared.contains(name))
            fail() << m_skin << " draws icon '" << name << "', which its iconNames() doesn't list";
        if (!m_iconPack.empty() && iconPackCode(m_iconPack, name) == 0)
            fail() << m_skin << " draws icon '" << name << "', which its pack '" << m_iconPack << "' lacks";
    }
    if (!luaui::errors().empty())
        fail() << luaui::errors().size() << " script errors, the first: " << luaui::errors().front();
    if (!kitImGuiErrors.empty())
        fail() << kitImGuiErrors.size() << " ImGui errors, the first: " << kitImGuiErrors.front();
}

void Fixture::apply(const Look& look) {
    setContentScale(look.scale);
    setZoom(look.zoom);
    const std::string error =
        m_h.run(std::format(R"(theme {{ design = "{}", dark = {}, tokens = {} }})", m_skin, look.dark,
                            m_tokens.empty() ? std::string_view{look.preset->tokens} : std::string_view{m_tokens}));
    require(error.empty(), std::format("the theme didn't apply: {}", error));
    require(applyPendingTheme(), "the theme didn't change");
    require(theme().design == m_skin, std::format("the theme's design is '{}', not '{}'", theme().design, m_skin));
}

void Fixture::render(std::function<void(const Skin&)> body, int frames) {
    KitComposite::body = std::move(body);
    m_h.renderFrames("root", frames);
    KitComposite::body = nullptr;
}

void Fixture::key(ImGuiKey k, const std::function<void(const Skin&)>& body) {
    ImGui::GetIO().AddKeyEvent(k, true);
    render(body);
    ImGui::GetIO().AddKeyEvent(k, false);
    render(body);
}

void Fixture::mouse(ImVec2 at, std::optional<bool> down) {
    ImGui::GetIO().AddMousePosEvent(at.x, at.y);
    if (down) ImGui::GetIO().AddMouseButtonEvent(0, *down);
}

void Fixture::checkFootprints(const Control& c, const std::string& at, bool disabled) {
    const std::string where = std::format("{} under {}", at, m_skin);
    int failures = 0;
    const auto body = [&](bool check) {
        return [&, check](const Skin& s) {
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            float y = origin.y;
            std::size_t n = 0;
            for (std::size_t li = 0; li < labels.size(); ++li)
                for (std::size_t ii = 0; ii < icons.size(); ++ii)
                    for (const bool on : {false, true}) {
                        Args a{.label = labels[li],
                               .icon = icons[ii],
                               .on = on,
                               .width = widths[n % widths.size()],
                               .v = m_values[n]};
                        const std::string what =
                            std::format("{} (label {}, icon '{}', {}, width {}{}) at {}", c.name, li, a.icon,
                                        on ? "on" : "off", a.width, disabled ? ", disabled" : "", where);
                        ImGui::PushID(static_cast<int>(n++));
                        const ImVec2 pos{origin.x, y};
                        ImGui::SetCursorScreenPos(pos);
                        const std::optional<ImVec2> size = c.size ? std::optional{c.size(s, a)} : std::nullopt;
                        if (disabled) ImGui::BeginDisabled();
                        balanced(what, [&] { c.draw(s, a); });
                        if (disabled) ImGui::EndDisabled();
                        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                        ImGui::PopID();
                        // Whole pixels, as the layouts place their children.
                        y = std::round(std::max(y, max.y) + 8.0f);
                        if (!check || !size || failures > 8) continue;
                        const ImVec2 drawn{max.x - min.x, max.y - min.y};
                        const bool ok = std::abs(min.x - pos.x) <= footprintTolerance &&
                                        std::abs(min.y - pos.y) <= footprintTolerance &&
                                        std::abs(drawn.x - size->x) <= footprintTolerance &&
                                        std::abs(drawn.y - size->y) <= footprintTolerance;
                        if (!ok) {
                            ++failures;
                            fail() << what << ": drew " << drawn.x << " x " << drawn.y << " at +" << (min.x - pos.x)
                                   << ", +" << (min.y - pos.y) << ", its size function says " << size->x << " x "
                                   << size->y;
                        }
                    }
        };
    };
    mouse(away());
    render(body(false)); // a first frame: what settles on it (an auto-fit, an animation's start)
    render(body(true));
}

// Every control's item rect is its size function's, where the cursor was, at every look.
void Fixture::footprints() {
    const std::vector<Control> all = controls();
    for (const Look& look : footprintLooks()) {
        apply(look);
        for (const Control& c : all)
            checkFootprints(c, look.name(), false);
    }
}

// Disabled, the same footprints.
void Fixture::disabledFootprints() {
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
        for (const Control& c : controls())
            checkFootprints(c, Look{.dark = dark}.name(), true);
    }
}

// Each control hovered, pressed, clicked, focused by Tab and disabled under the mouse, checked and not, in light and
// dark: no assertion, no script error, the stacks balanced on every frame.
void Fixture::states() {
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
        statesIn(dark);
    }
}

void Fixture::statesIn(bool dark) {
    for (const Control& c : controls())
        for (const bool on : {false, true}) {
            Values values;
            bool disabled = false;
            ImVec2 center{};
            const std::string what = std::format("{} ({}) {}", c.name, on ? "on" : "off", dark ? "dark" : "light");
            const auto body = [&](const Skin& s) {
                Args a{.label = labels[0], .icon = icons[1], .on = on, .width = 0.0f, .v = values};
                if (disabled) ImGui::BeginDisabled();
                balanced(what, [&] { c.draw(s, a); });
                if (disabled) ImGui::EndDisabled();
                center = itemCenter();
            };
            mouse(away());
            render(body, 2);
            mouse(center);
            render(body, 2); // hovered
            mouse(center, true);
            render(body, 2); // pressed
            mouse(center, false);
            render(body, 2); // clicked: a popup may open
            key(ImGuiKey_Escape, body);
            mouse(away(), true);
            render(body); // a click elsewhere: no focus
            mouse(away(), false);
            render(body);
            key(ImGuiKey_Tab, body); // keyboard focus, the focus ring showing
            render(body, 2);
            key(ImGuiKey_Escape, body);
            disabled = true;
            mouse(center);
            render(body, 2);
            mouse(center, true);
            render(body);
            mouse(center, false);
            render(body);
            mouse(away());
            if (!luaui::errors().empty()) fail() << what << ": " << luaui::errors().front();
        }
}

// A card's footprint is cardSize() around its content; the begin/end pair balances whether the card shows or not.
void Fixture::cards() {
    constexpr float content = 40.0f;
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
        for (const CardVariant variant : {CardVariant::Elevated, CardVariant::Filled, CardVariant::Outlined})
            for (const float width : {0.0f, 240.0f, -1.0f})
                for (const float height : {0.0f, 120.0f}) {
                    const std::string what =
                        std::format("card {} width {} height {}", static_cast<int>(variant), width, height);
                    ImVec2 size{}, drawn{};
                    const auto body = [&](const Skin& s) {
                        const ImVec2 at = ImGui::GetCursorScreenPos();
                        size = s.cardSize(width, 16.0f, height, content);
                        balanced(what, [&] {
                            if (s.beginCard("##card", variant, width, 16.0f, height,
                                            dark ? std::optional{Color{0.3f, 0.3f, 0.3f, 1.0f}} : std::nullopt,
                                            dark ? 4.0f : -1.0f))
                                ImGui::Dummy({50.0f, content});
                            s.endCard();
                        });
                        drawn = ImGui::GetItemRectSize();
                        expectNear(ImGui::GetItemRectMin().x, at.x, footprintTolerance, what);
                        // Clipped away (begin returns false): balanced as well.
                        ImGui::SetCursorScreenPos({at.x, displayH + 500.0f});
                        balanced(what + " clipped", [&] {
                            if (s.beginCard("##clipped", variant, width, 16.0f, height, std::nullopt, -1.0f))
                                ImGui::Dummy({50.0f, content});
                            s.endCard();
                        });
                    };
                    render(body, 3);
                    expectNear(drawn.x, size.x, footprintTolerance, what + ": width");
                    expectNear(drawn.y, size.y, footprintTolerance, what + ": height");
                }
    }
}

// Dialogs and modal drawers: closed (begin false), opening, open, closed by Escape; balanced on every frame.
void Fixture::dialogs() {
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
        dialogsIn(dark);
    }
}

void Fixture::dialogsIn(bool dark) {
    bool dialogOpen = false, drawerOpen = false;
    bool which = false; // false: the dialog, true: the drawer
    std::string hero, text = "Text";
    const auto body = [&](const Skin& s) {
        if (!which)
            balanced("dialog", [&] {
                if (s.beginDialog("Title##dialog", &dialogOpen, 0.0f, hero)) {
                    balanced("button in a dialog", [&] { s.button("OK", ButtonVariant::Text, {}, ""); });
                    balanced("text field in a dialog", [&] { s.textField("##field", text, TextFieldOptions{}); });
                    s.endDialog();
                }
            });
        else
            balanced("modal drawer", [&] {
                if (s.beginModalDrawer("##drawer", &drawerOpen, 300.0f)) {
                    balanced("drawer item", [&] { s.navigationItem("##item", icons[1], "Home", true, "", -1.0f); });
                    s.endModalDrawer();
                }
            });
    };
    for (const std::string_view icon : icons) {
        hero = icon;
        which = false;
        render(body, 2);
        dialogOpen = true;
        render(body, 4);
        key(ImGuiKey_Tab, body);
        key(ImGuiKey_Escape, body);
        render(body, 30); // its exit
        dialogOpen = false;
        render(body, 30);
    }
    which = true;
    render(body, 2);
    drawerOpen = true;
    render(body, 30);
    key(ImGuiKey_Escape, body);
    render(body, 30);
    if (drawerOpen) fail() << "Escape didn't close the modal drawer (" << (dark ? "dark" : "light") << ")";
}

// Menus in a menu bar (with a submenu and a split submenu), opened and walked; an anchored menu opened and closed.
void Fixture::menus() {
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
        menusIn(dark);
    }
}

void Fixture::menusIn(bool /*dark*/) {
    ImVec2 header{}, submenu{}, split{};
    bool anchoredOpen = false;
    bool openAnchored = false;
    const auto rows = [](const Skin& s) {
        for (int i = 0; i < 4; ++i) {
            MenuItemOptions o;
            o.label = i == 3 ? "" : "Item";
            o.icon = i == 1 || i == 2 ? icons[static_cast<std::size_t>(i)] : std::string_view{};
            o.shortcut = i == 1 ? "Ctrl+N" : "";
            o.subText = i == 2 ? "Sub text" : "";
            o.checkable = i == 0;
            o.checked = i == 0;
            o.selected = i == 1;
            ImGui::PushID(i);
            if (i == 2) ImGui::BeginDisabled();
            balanced("menu row", [&] { s.menuItem("##row", o); });
            if (i == 2) ImGui::EndDisabled();
            ImGui::PopID();
        }
    };
    const auto body = [&](const Skin& s) {
        ImGui::SetNextWindowPos({800.0f, 40.0f});
        ImGui::SetNextWindowSize({500.0f, 400.0f});
        ImGui::Begin("##menuhost", nullptr, ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoSavedSettings);
        balanced("window shadow", [&] { s.windowShadow(); });
        if (ImGui::BeginMenuBar()) {
            balanced("menu", [&] {
                const bool open = s.beginMenu("File##menu", 112.0f);
                header = itemCenter();
                if (open) {
                    rows(s);
                    balanced("submenu", [&] {
                        const bool sub = s.beginMenu("More##sub", 0.0f);
                        submenu = itemCenter();
                        if (sub) {
                            rows(s);
                            s.endMenu();
                        }
                    });
                    balanced("split menu", [&] {
                        const SplitMenuResult r = s.beginSplitMenu("Split##split", 0.0f);
                        split = {ImGui::GetItemRectMax().x - 4.0f,
                                 (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f};
                        if (r.open) {
                            rows(s);
                            s.endMenu();
                        }
                    });
                    s.endMenu();
                }
            });
            ImGui::EndMenuBar();
        }
        ImGui::End();
        ImGui::PushID("anchor");
        if (openAnchored) ImGui::OpenPopup("##menu");
        openAnchored = false;
        const ImVec2 a = ImGui::GetCursorScreenPos();
        balanced("anchored menu", [&] {
            anchoredOpen = s.beginAnchoredMenu("##menu", a, {a.x + 200.0f, a.y + 40.0f}, 112.0f);
            if (anchoredOpen) {
                rows(s);
                s.endAnchoredMenu();
            }
        });
        ImGui::PopID();
    };
    mouse(away());
    render(body, 2);
    mouse(header);
    render(body, 2);
    mouse(header, true);
    render(body);
    mouse(header, false);
    render(body, 3);
    mouse(submenu);
    render(body, 6); // the submenu opens on hover
    mouse(split);
    render(body, 6);
    key(ImGuiKey_DownArrow, body);
    key(ImGuiKey_Escape, body);
    key(ImGuiKey_Escape, body);
    mouse(away(), true);
    render(body);
    mouse(away(), false);
    render(body, 2);
    openAnchored = true;
    render(body, 3);
    if (!anchoredOpen) fail() << "the anchored menu didn't open";
    key(ImGuiKey_DownArrow, body);
    key(ImGuiKey_Escape, body);
    render(body, 2);
    if (anchoredOpen) fail() << "Escape didn't close the anchored menu";
}

// The overlays and the chrome that draws without items: snackbars (an action hovered and pressed), tooltips (shown:
// their button hovered past ImGui's delay), table cells, a broken image, dock tabs and a floating dock frame, in every
// state they take.
void Fixture::overlays() {
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
        overlaysIn(dark);
    }
}

void Fixture::overlaysIn(bool /*dark*/) {
    ImVec2 tipButton{}, action{};
    // Only one snackbar, so the one hovered is the one whose action is: they all lie in one place.
    bool oneSnackbar = false;
    TooltipAppearance appearance = TooltipAppearance::Normal; // one per tooltip: ImGui merges a frame's tooltips
    const auto body = [&](const Skin& s) {
        int n = 0;
        for (const ToastIntent intent :
             {ToastIntent::Info, ToastIntent::Success, ToastIntent::Warning, ToastIntent::Error})
            for (const float t : {0.0f, 0.5f, 1.0f}) {
                SnackbarContent content;
                content.message = n % 2 ? "Saved" : labels[2];
                content.body = n % 3 ? "" : "Body text";
                content.action = n % 2 ? "Undo" : "";
                content.intent = intent;
                content.closeIcon = n % 2 == 0;
                ImGui::PushID(n++);
                if (!oneSnackbar || (intent == ToastIntent::Error && t == 1.0f && !content.action.empty()))
                    balanced("snackbar", [&] {
                        // Above the root window, which an earlier click brought to the front.
                        if (oneSnackbar) ImGui::SetNextWindowFocus();
                        const SnackbarResult r = s.snackbar(content, t);
                        if (!r.action.empty())
                            action = {r.action.x + r.action.width * 0.5f, r.action.y + r.action.height * 0.5f};
                    });
                ImGui::PopID();
            }
        balanced("button", [&] { s.button("Tip", ButtonVariant::Text, {}, ""); });
        tipButton = itemCenter();
        for (const std::string_view tip : {std::string_view{"Tip"}, std::string_view{labels[2]}})
            balanced("tooltip", [&] { s.tooltip(tip, appearance); });
        const Skin::TableChrome table = s.tableChrome();
        if (ImGui::BeginTable("##table", 2)) {
            ImGui::TableNextRow(0, table.headerHeight);
            for (const std::string_view h : {std::string_view{"Header"}, std::string_view{labels[2]}}) {
                ImGui::TableNextColumn();
                balanced("table header cell", [&] { s.tableHeaderCell(h, table.headerHeight, {}); });
                balanced("sorted table header cell",
                         [&] { s.tableHeaderCell(h, table.headerHeight, {.align = 1.0f, .descending = true}); });
            }
            ImGui::TableNextRow(0, 52.0f);
            ImGui::TableNextColumn();
            balanced("table cell", [&] { s.tableCell("Cell", 52.0f, std::nullopt, 0.5f); });
            ImGui::TableNextColumn();
            balanced("table cell", [&] { s.tableCell("", 52.0f, table.selectedText, 1.0f); });
            ImGui::EndTable();
        }
        const ImVec2 p = ImGui::GetCursorScreenPos();
        balanced("broken image", [&] { s.brokenImage(p, {p.x + 120.0f, p.y + 80.0f}, 8.0f); });
        balanced("broken image, tiny", [&] { s.brokenImage(p, {p.x + 2.0f, p.y + 2.0f}, 0.0f); });
        ImGui::Dummy({120.0f, 80.0f});
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (int state = 0; state < 32; ++state) {
            const ImVec2 at{p.x + 200.0f, p.y + static_cast<float>(state) * 36.0f};
            Skin::DockTab tab;
            tab.id = ImGui::GetID(state);
            tab.min = at;
            tab.max = {at.x + 140.0f, at.y + 32.0f};
            tab.label = state % 5 == 4 ? std::string_view{labels[2]} : std::string_view{"Tab"};
            tab.labelMin = at.x + 8.0f;
            tab.labelMax = at.x + 112.0f;
            tab.selected = (state & 1) != 0;
            tab.hovered = (state & 2) != 0;
            tab.pressed = (state & 4) != 0;
            tab.focused = (state & 8) != 0;
            tab.closeButton = (state & 16) != 0;
            tab.closeHovered = tab.closeButton && tab.hovered;
            tab.closePressed = tab.closeButton && tab.pressed;
            tab.closeMin = {at.x + 116.0f, at.y + 8.0f};
            tab.closeMax = {at.x + 132.0f, at.y + 24.0f};
            balanced("dock tab", [&] { s.dockTab(dl, tab); });
        }
        balanced("dock floating frame",
                 [&] { s.dockFloatingFrame(dl, {p.x, p.y + 100.0f}, {p.x + 160.0f, p.y + 220.0f}, 8.0f); });
    };
    render(body, 3);
    mouse(tipButton);
    render(body, 60); // the tooltips show after ImGui's delay
    appearance = TooltipAppearance::Inverted;
    render(body, 3);
    appearance = TooltipAppearance::Normal;
    oneSnackbar = true;
    mouse(away());
    render(body, 2);
    mouse(action);
    render(body, 2);
    mouse(action, true);
    render(body, 2);
    mouse(action, false);
    render(body);
    oneSnackbar = false;
    mouse(away());
    render(body, 2);
}

// Every chrome query and the tokens: finite, non-negative sizes and valid colors, in light and dark, at each preset.
/// requireOwnLooks()'s features.
std::vector<std::string> kitRequireOwn;

void Fixture::featureLooks() {
    const std::string_view registered = activeSkinName();
    const std::string who =
        registered == m_skin ? m_skin : std::format("{} (skin {})", m_skin, registered);
    for (const LinkedFeature& f : linkedFeatures()) {
        if (!f.controls) continue;
        const LookResolution r = resolveLook(f.name, registered);
        std::string what{lookSourceName(r.source)};
        if (r.source == LookSource::Inherited) what += std::format(" (from {})", r.from);
        note(std::format("{} {}: {}", who, f.name, what));
        if (r.source != LookSource::Own && std::ranges::contains(kitRequireOwn, f.name))
            fail() << who << " has no look of its own for the feature " << f.name << " (" << what
                   << "), which the test program requires (imlui_add_skin_tests' REQUIRE_OWN)";
        // It draws, whichever it is.
        render([&](const Skin&) {
            for (const FeatureControl& c : f.controls()) {
                ImGui::PushID(c.name.data(), c.name.data() + c.name.size());
                balanced(std::format("{} {}", f.name, c.name),
                         [&] { c.draw({.label = "Look", .icon = "", .on = false, .width = 0.0f}); });
                ImGui::PopID();
            }
        });
    }
    for (const std::string& name : kitRequireOwn)
        if (!std::ranges::any_of(linkedFeatures(), [&](const LinkedFeature& f) { return f.name == name; }))
            fail() << "REQUIRE_OWN names " << name << ", which the program doesn't link";
}

void Fixture::chromeQueries() {
    const auto color = [](std::string_view what, Color c) {
        for (const float v : {c.r, c.g, c.b, c.a})
            if (!(std::isfinite(v) && v >= 0.0f && v <= 1.0f))
                fail() << what << ": " << c.r << ", " << c.g << ", " << c.b << ", " << c.a;
    };
    const auto size = [](std::string_view what, float v) {
        if (!(std::isfinite(v) && v >= 0.0f)) fail() << what << ": " << v;
    };
    const auto positive = [](std::string_view what, float v) {
        if (!(std::isfinite(v) && v > 0.0f)) fail() << what << " isn't positive: " << v;
    };
    for (const bool dark : {false, true})
        for (const Preset& p : presets) {
            apply({.dark = dark, .preset = &p});
            render([&](const Skin& s) {
                const SkinTokens& t = s.tokens();
                positive("controlHeight", t.controlHeight);
                positive("compactHeight", t.compactHeight);
                positive("iconSize", t.iconSize);
                positive("density", t.density);
                for (const float v : {t.controlRadius, t.overlayRadius, t.strokeWidth, t.focusStrokeWidth,
                                      t.focusOffset, t.inputUnderlineWidth, t.paddingX, t.gap})
                    size("a token", v);
                const ImVec2 ib = s.iconButtonSize();
                positive("iconButtonSize width", ib.x);
                positive("iconButtonSize height", ib.y);
                if (const auto bg = s.applicationBackground()) color("applicationBackground", *bg);
                const Skin::WindowChrome w = s.windowChrome();
                color("window background", w.background);
                color("window titleBar", w.titleBar);
                color("window titleBarActive", w.titleBarActive);
                color("window border", w.border);
                size("window borderSize", w.borderSize);
                size("scrollViewRounding", s.scrollViewRounding());
                (void)s.overscroll();
                color("navigationBarColor", s.navigationBarColor());
                color("navigationRailColor", s.navigationRailColor());
                for (const TopAppBarVariant v : {TopAppBarVariant::Small, TopAppBarVariant::Center,
                                                 TopAppBarVariant::Medium, TopAppBarVariant::Large}) {
                    const Skin::TopAppBarChrome bar = s.topAppBarChrome(v);
                    positive("top app bar rowHeight", bar.rowHeight);
                    if (bar.height < bar.rowHeight)
                        fail() << "top app bar height " << bar.height << " under its rowHeight " << bar.rowHeight;
                    color("top app bar background", bar.background);
                    color("top app bar scrolledBackground", bar.scrolledBackground);
                    color("top app bar title", bar.title);
                }
                const Skin::TableChrome table = s.tableChrome();
                color("table border", table.border);
                color("table header", table.header);
                color("table selectedText", table.selectedText);
                size("table cellPaddingX", table.cellPaddingX);
                positive("table headerHeight", table.headerHeight);
                size("table rowHeight", table.rowHeight);
                color("separatorTextColor", s.separatorTextColor());
                if (const auto link = s.linkColor()) color("linkColor", *link);
                const Skin::SnackbarTiming timing = s.snackbarTiming();
                if (!(std::isfinite(timing.enterSeconds) && timing.enterSeconds >= 0.0))
                    fail() << "snackbar enterSeconds: " << timing.enterSeconds;
                if (!(std::isfinite(timing.exitSeconds) && timing.exitSeconds >= 0.0))
                    fail() << "snackbar exitSeconds: " << timing.exitSeconds;
                const Skin::DialogActionsChrome actions = s.dialogActionsChrome();
                size("dialog actions gap", actions.gap);
                size("dialog actions spacing", actions.spacing);
                const Skin::TitleBarChrome title = s.titleBarChrome();
                positive("title bar height", title.height);
                size("title bar padding", title.padding);
                positive("title bar button width", title.button.x);
                size("title bar button height", title.button.y);
                size("title bar buttonGap", title.buttonGap);
                size("title bar buttonInset", title.buttonInset);
                const Skin::DockChrome dock = s.dockChrome();
                color("dock pane", dock.pane);
                color("dock background", dock.background);
                if (dock.dockSpace) color("dock dockSpace", *dock.dockSpace);
                color("dock divider", dock.divider);
                color("dock indicator", dock.indicator);
                color("dock handle", dock.handle);
                color("dock handleActive", dock.handleActive);
                for (const float v :
                     {dock.paneRounding, dock.dividerSize, dock.indicatorSize, dock.indicatorInset,
                      dock.indicatorRounding, dock.handleSize, dock.handleLength, dock.handleActiveLength})
                    size("a dock size", v);
                for (int k = 0; k <= static_cast<int>(ControlKind::Card); ++k) {
                    const Outset o = s.drawOutset(static_cast<ControlKind>(k));
                    for (const float v : {o.left, o.top, o.right, o.bottom})
                        size(std::format("drawOutset({})", k), v);
                }
                if (s.name().empty()) fail() << "the skin has no name";
            });
        }
}

// Every name the skin lists (Skin::iconNames()) is in its own pack (Design::iconPack), by that pack's own name, at a
// design size at least, in its font: a program that links only the packs of the skins it uses draws its controls
// whole. A skin that names no pack draws with the program's packs in their order. (What the controls draw is checked
// against the list at every check's end.) A name the pack has at some of its design sizes only is noted: it draws the
// nearest one scaled.
void Fixture::iconsResolve() {
    if (skin().iconNames().empty()) fail() << m_skin << " lists no icon names";
    // The design's icon aliases (a Lua design's `icons`) each draw a glyph.
    for (const IconAlias& alias : designFor(theme().design).icons) {
        const IconGlyph g = iconGlyph(alias.name);
        if (g.text.empty() || !g.font)
            fail() << "the design's icon alias '" << alias.name << "' -> '" << alias.target << "' draws no glyph";
    }
    const std::string_view own = activeIconPack();
    const IconPack* pack = own.empty() ? nullptr : findIconPack(own);
    if (!own.empty()) require(pack != nullptr, std::format("the design's icon pack '{}' isn't linked", own));
    for (const std::string_view name : skin().iconNames()) {
        const IconGlyph g = iconGlyph(own.empty() ? std::string{name} : std::format("{}:{}", own, name));
        if (g.text.empty() || !g.font) {
            fail() << "icon '" << name << "' doesn't resolve to a glyph";
            continue;
        }
        if (!g.font->IsGlyphInFont(static_cast<ImWchar>(g.code))) fail() << "icon '" << name << "' isn't in its font";
    }
    if (!pack) return;
    ImFont* font = iconPackFont(own);
    require(font != nullptr, std::format("the pack '{}' has no font ({})", own, pack->font));
    // Each name at each of the pack's design sizes, read from its codes table itself ("<name>_<px>"): iconPackCode()
    // would take the next nearest size for a missing one.
    std::map<std::string, unsigned, std::less<>> codes;
    {
        const std::optional<std::string> table = m_h.resources().readText(pack->codepoints);
        require(table.has_value(),
                std::format("the pack's codes table {} isn't in the program's files", pack->codepoints));
        std::istringstream in{*table};
        std::string key, hex;
        while (in >> key >> hex)
            codes.emplace(key, static_cast<unsigned>(std::stoul(hex, nullptr, 16)));
    }
    for (const std::string_view name : skin().iconNames()) {
        if (pack->sizes.empty()) {
            const auto it = codes.find(name);
            if (it == codes.end())
                fail() << name << " isn't in the codes table of " << own;
            else if (!font->IsGlyphInFont(static_cast<ImWchar>(it->second)))
                fail() << name << " isn't in the font of " << own;
            continue;
        }
        std::vector<int> missing;
        for (const int px : pack->sizes) {
            const auto it = codes.find(std::format("{}_{}", name, px));
            if (it == codes.end())
                missing.push_back(px);
            else if (!font->IsGlyphInFont(static_cast<ImWchar>(it->second)))
                fail() << name << "_" << px << " isn't in the font of " << own;
        }
        if (missing.size() == pack->sizes.size())
            fail() << name << " isn't in the codes table of " << own << " at any of its design sizes";
        else if (!missing.empty())
            note(std::format("icon '{}' has no {}px design in '{}': drawn from the nearest size", name, missing, own));
    }
}

// The design's text faces are the files it names, loaded (not ImGui's default font in their place), and every text
// style of its type ramp draws at its size, with a sample's every glyph in its face.
void Fixture::textStyles() {
    constexpr std::string_view sample = "Hamburgefonstiv 0123456789 AaGgQqWw";
    for (const Look& look : {Look{}, Look{.scale = 1.5f}}) {
        apply(look);
        const FontSet faces = designFonts(theme());
        const auto checkFace = [&](std::string_view weight, const std::string& file, const ImFont* face) {
            if (!face) {
                fail() << "no " << weight << " face";
                return;
            }
            if (file.empty()) return; // the design names none: the library's built-in faces
            const std::optional<ResourceData> bytes = m_h.resources().read(file);
            if (!bytes) {
                fail() << "the design's " << weight << " face " << file << " isn't in the program's files";
                return;
            }
            if (face->Sources.Size == 0 || face->Sources[0]->FontDataSize != static_cast<int>(bytes->size()))
                fail() << "the " << weight << " face is " << face->GetDebugName() << ", not the design's " << file
                       << " (" << bytes->size() << " bytes)";
        };
        checkFace("Regular", faces.regular, regularFace());
        checkFace("Medium", faces.medium, mediumFace());
        for (int i = 0; i < static_cast<int>(TextStyle::Count); ++i) {
            const TextStyleInfo& info = textStyleInfo(static_cast<TextStyle>(i));
            if (!(std::isfinite(info.size) && info.size > 0.0f)) fail() << info.name << " has size " << info.size;
            if (!(std::isfinite(info.lineHeight) && info.lineHeight >= 0.0f))
                fail() << info.name << " has line height " << info.lineHeight;
        }
        render([&](const Skin&) {
            for (int i = 0; i < static_cast<int>(TextStyle::Count); ++i) {
                const auto style = static_cast<TextStyle>(i);
                const TextStyleInfo& info = textStyleInfo(style);
                ImFont* f = font(style);
                const ImFont* expected = info.weight == Weight::Medium ? mediumFace() : regularFace();
                if (f != expected) fail() << info.name << " doesn't draw with the design's face for its weight";
                if (!f) continue;
                pushFont(style);
                const float pixels = ImGui::GetFontSize();
                ImGui::TextUnformatted(sample.data(), sample.data() + sample.size());
                const ImVec2 size = ImGui::GetItemRectSize();
                ImGui::PopFont();
                const std::string what = std::format("{} at {}", info.name, look.name());
                expectNear(pixels, linePixels(style), 0.5f, what + ": font size");
                if (!(size.x >= 1.0f && size.y >= 1.0f)) fail() << what << " drew " << size.x << " x " << size.y;
                for (const char c : sample)
                    if (c != ' ' && !f->IsGlyphInFont(static_cast<ImWchar>(c)))
                        fail() << what << ": '" << c << "' isn't in its face " << f->GetDebugName();
            }
        });
    }
}

// Text the skin draws meets WCAG 2's contrast: imlui.testing.contrast finds every glyph of a frame with the color
// under it. Owners are the controls (labels on their fills, field text, placeholders, supporting text) and body text
// on the skin's surfaces (the window, the three cards, a dialog), each in its rect; each fails at most once, with its
// worst glyph. Icons (an icon pack's font) aren't text. The calendar is left out: its days outside the limits are
// disabled text inside an enabled control, which the check can't tell apart.
void Fixture::textContrast() {
    struct Owner {
        std::string what;
        ImVec2 min{}, max{};
        bool disabled = false;
        bool text = false; ///< it draws text: at least one glyph must be measured in it
        Outset outset{};   ///< what its skin declares it draws past its rect (a field's floating label)
    };
    std::set<const ImFont*> iconFonts;
    for (const std::string& name : iconPackNames())
        if (const ImFont* f = iconPackFont(name)) iconFonts.insert(f);
    std::vector<Control> all = controls();
    std::erase_if(all, [](const Control& c) { return c.kind == ControlKind::Calendar; });
    std::array<Values, 256> values{};
    const std::size_t entries = all.size() * 4; // each control off and on, enabled and disabled
    // The lowest contrast of enabled and of disabled text, light and dark: notes, the numbers a skin is at.
    std::array<float, 2> lowest{21.0f, 21.0f}, lowestDisabled{21.0f, 21.0f};
    std::size_t glyphs = 0, texts = 0; // glyphs measured, items held to text
    for (const bool dark : {false, true})
        for (std::size_t first = 0, next = 0, page = 0; first <= entries; first = next, ++page) {
            // Pages of controls in a column, as many as fit, the text on the window and in cards on the first; then a
            // dialog alone (its scrim dims what is under it, and its own text would land on the controls' rects).
            const bool dialogPage = first == entries;
            apply({.dark = dark});
            const std::string mode = dark ? "dark" : "light";
            std::vector<Owner> owners;
            std::vector<TextSample> samples;
            bool capture = false;
            bool dialogOpen = true;
            m_afterRender = [&] {
                if (capture) samples = sampleText(*ImGui::GetDrawData(), m_h.textures());
            };
            const auto body = [&](const Skin& s) {
                owners.clear();
                if (dialogPage) {
                    next = entries + 1;
                    balanced("dialog", [&] {
                        if (s.beginDialog("Title##contrast", &dialogOpen, 360.0f, "")) {
                            // The dialog's own text (its title), then its body text, which wins over it.
                            const ImVec2 at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
                            owners.push_back({"text in a dialog", at, {at.x + size.x, at.y + size.y}, false, true});
                            ImGui::TextUnformatted("Body text in a dialog");
                            owners.push_back({"body text in a dialog", ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                              false, true});
                            s.endDialog();
                        }
                    });
                    return;
                }
                const ImVec2 origin = ImGui::GetCursorScreenPos();
                float y = origin.y;
                const auto own = [&](std::string what, bool disabled, bool text) {
                    owners.push_back(
                        {std::move(what), ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), disabled, text});
                    y = std::round(std::max(y, ImGui::GetItemRectMax().y) + 12.0f);
                };
                // Body text on the window and in the cards.
                if (page == 0) {
                    ImGui::SetCursorScreenPos({origin.x, y});
                    ImGui::TextUnformatted("Body text on the window");
                    own("body text on the window", false, true);
                    ImGui::SetCursorScreenPos({origin.x, y});
                    ImGui::BeginDisabled();
                    ImGui::TextUnformatted("Disabled text on the window");
                    ImGui::EndDisabled();
                    own("disabled text on the window", true, true);
                    for (const CardVariant variant :
                         {CardVariant::Elevated, CardVariant::Filled, CardVariant::Outlined}) {
                        ImGui::SetCursorScreenPos({origin.x, y});
                        ImGui::PushID(static_cast<int>(variant));
                        balanced("card", [&] {
                            if (s.beginCard("##card", variant, 400.0f, 16.0f, 0.0f, std::nullopt, -1.0f))
                                ImGui::TextUnformatted("Body text in a card");
                            s.endCard();
                        });
                        ImGui::PopID();
                        own(std::format("body text in card {}", static_cast<int>(variant)), false, true);
                    }
                }
                // The controls from `first`, off and on, enabled and disabled, while there is room.
                std::size_t n = first;
                for (; n < entries && (n == first || y < displayH - 300.0f); ++n) {
                    const Control& c = all[n / 4];
                    const bool disabled = (n / 2) % 2 == 1, on = n % 2 == 1;
                    Args a{.label = labels[0], .icon = "", .on = on, .width = 0.0f, .v = values[n % values.size()]};
                    ImGui::PushID(static_cast<int>(n));
                    ImGui::SetCursorScreenPos({origin.x, y});
                    if (disabled) ImGui::BeginDisabled();
                    balanced(c.name, [&] { c.draw(s, a); });
                    if (disabled) ImGui::EndDisabled();
                    ImGui::PopID();
                    // Whether it draws its label as text: its size function measures the label (a control that
                    // draws no text, or one whose size doesn't follow its label, isn't held to a measured glyph).
                    const Args empty{.label = labels[1], .icon = "", .on = on, .width = 0.0f, .v = a.v};
                    const ImVec2 withLabel = c.size ? c.size(s, a) : ImVec2{},
                                 without = c.size ? c.size(s, empty) : ImVec2{};
                    const bool text = withLabel.x != without.x || withLabel.y != without.y;
                    own(std::format("{} ({}{})", c.name, on ? "on" : "off", disabled ? ", disabled" : ""), disabled,
                        text);
                    owners.back().outset = outsetOf(s, c);
                }
                next = n;
            };
            mouse(away());
            render(body, 30); // the dialog's entrance, the controls' first frames
            capture = true;
            render(body);
            capture = false;
            m_afterRender = nullptr;
            if (samples.empty()) fail() << "no text found in the frame (" << mode << ")";

            struct Worst {
                const TextSample* sample = nullptr;
                float needed = 0.0f;
            };
            std::map<std::size_t, Worst> worst; // by owner
            std::vector<int> measured(owners.size(), 0);
            int unowned = 0;
            for (const TextSample& t : samples) {
                if (iconFonts.contains(t.font)) continue;
                const ImVec2 c{(t.min.x + t.max.x) * 0.5f, (t.min.y + t.max.y) * 0.5f};
                // The owner whose item rect holds the glyph.
                std::optional<std::size_t> owner;
                for (std::size_t i = 0; i < owners.size(); ++i)
                    if (const Outset& o = owners[i].outset;
                        c.x >= owners[i].min.x - o.left - 1.0f && c.x <= owners[i].max.x + o.right + 1.0f &&
                        c.y >= owners[i].min.y - o.top - 1.0f && c.y <= owners[i].max.y + o.bottom + 1.0f)
                        owner = i;
                if (!owner) {
                    ++unowned;
                    continue;
                }
                ++measured[*owner];
                // WCAG 2's large text: 18pt (24 CSS px) and more; 14pt bold, but no design weight here is bold.
                const bool large = t.pixels / dpiScale() >= 24.0f;
                const float needed = owners[*owner].disabled ? disabledTextContrast : large ? 3.0f : 4.5f;
                const float ratio = t.contrast();
                float& low = (owners[*owner].disabled ? lowestDisabled : lowest)[dark ? 1 : 0];
                low = std::min(low, ratio);
                if (ratio >= needed) continue;
                Worst& w = worst[*owner];
                if (!w.sample || ratio < w.sample->contrast()) w = {&t, needed};
            }
            for (std::size_t i = 0; i < owners.size(); ++i) {
                glyphs += static_cast<std::size_t>(measured[i]);
                texts += owners[i].text ? 1 : 0;
            }
            for (std::size_t i = 0; i < owners.size(); ++i)
                if (owners[i].text && measured[i] == 0)
                    fail() << m_skin << " " << mode << ": " << owners[i].what
                           << " draws text, but no glyph of it was found in its item rect to measure";
            if (unowned > 0)
                note(std::format("{} {} page {}: {} glyphs outside every item rect, not measured", m_skin, mode, page,
                                 unowned));
            for (const auto& [i, w] : worst)
                fail() << m_skin << " " << mode << ": " << owners[i].what << ": text " << toHex(w.sample->seen())
                       << " on " << toHex(w.sample->background) << " is " << std::format("{:.2f}", w.sample->contrast())
                       << ":1, needs " << std::format("{:.1f}", w.needed) << ":1";
        }
    for (const bool dark : {false, true})
        note(std::format("{} {}: the lowest contrast of enabled text {:.2f}:1, of disabled text {:.2f}:1", m_skin,
                         dark ? "dark" : "light", lowest[dark ? 1 : 0], lowestDisabled[dark ? 1 : 0]));
    note(std::format("{}: {} glyphs measured; {} items held to text, each with one at least", m_skin, glyphs, texts));
    if (glyphs == 0) fail() << "no glyph was measured: nothing was checked";
}

// Keyboard focus shows: every control Tab focuses draws differently focused than not.
void Fixture::visibleFocus() {
    apply({});
    std::uint64_t signature = 0;
    bool capture = false;
    m_afterRender = [&] {
        if (capture) signature = drawSignature(*ImGui::GetDrawData());
    };
    const auto settled = [&](const std::function<void(const Skin&)>& body) {
        render(body, 30);
        capture = true;
        render(body);
        const std::uint64_t first = signature;
        render(body);
        capture = false;
        return first == signature ? std::optional{first} : std::nullopt;
    };
    int focusables = 0;
    for (const Control& c : controls()) {
        Values values;
        const auto body = [&](const Skin& s) {
            Args a{.label = labels[0], .icon = icons[1], .on = false, .width = 0.0f, .v = values};
            ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x + 40.0f, ImGui::GetCursorScreenPos().y + 40.0f});
            balanced(c.name, [&] { c.draw(s, a); });
        };
        // No focus: a click on the window away from the control.
        mouse(away(), true);
        render(body);
        mouse(away(), false);
        const std::optional<std::uint64_t> unfocused = settled(body);
        key(ImGuiKey_Tab, body);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        const bool focusable = g.NavId != 0 && g.NavCursorVisible;
        const std::optional<std::uint64_t> focused = settled(body);
        key(ImGuiKey_Escape, body);
        if (!focusable) continue;
        ++focusables;
        if (!unfocused || !focused) {
            note(std::format("{}: still animating after half a second, focus not compared", c.name));
            continue;
        }
        if (*unfocused == *focused) fail() << c.name << ": Tab focuses it, but nothing drawn changes";
    }
    m_afterRender = nullptr;
    // A skin whose controls Tab never reaches would pass the above without a comparison.
    if (focusables == 0) fail() << "Tab gave the keyboard focus to none of the " << controls().size() << " controls";
    note(std::format("{}: Tab focused {} of the {} controls", m_skin, focusables, controls().size()));
}

// Nothing a control draws into its window lies outside its item rect, past what the skin declares it may
// (Skin::drawOutset()), in its normal, hovered and keyboard-focused states, off and on, at a natural and a fixed width.
void Fixture::bounds() {
    constexpr float tolerance = 1.0f; // an anti-aliased edge's fringe
    long triangles = 0;               // checked in all: none would make the check pass without looking
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
        for (const Control& c : controls())
            for (const bool on : {false, true})
                for (const float width : {0.0f, 240.0f}) {
                    Values values;
                    ImVec2 center{};
                    bool measure = false;
                    std::string state;
                    int failures = 0;
                    const auto body = [&](const Skin& s) {
                        Args a{.label = labels[0], .icon = icons[1], .on = on, .width = width, .v = values};
                        // Room around it, so what it draws outside isn't clipped by the window.
                        ImGui::SetCursorScreenPos(
                            {ImGui::GetCursorScreenPos().x + 100.0f, ImGui::GetCursorScreenPos().y + 100.0f});
                        ImDrawList* dl = ImGui::GetWindowDrawList();
                        const auto from = static_cast<unsigned>(dl->IdxBuffer.Size);
                        balanced(c.name, [&] { c.draw(s, a); });
                        const auto to = static_cast<unsigned>(dl->IdxBuffer.Size);
                        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                        center = {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
                        if (!measure || failures > 0) return;
                        const KitExtent e = drawnExtent(*dl, from, to);
                        triangles += e.triangles;
                        if (e.empty()) return;
                        const Outset o = outsetOf(s, c);
                        const float left = min.x - e.min.x, top = min.y - e.min.y, right = e.max.x - max.x,
                                    bottom = e.max.y - max.y;
                        if (left > o.left + tolerance || top > o.top + tolerance || right > o.right + tolerance ||
                            bottom > o.bottom + tolerance) {
                            ++failures;
                            fail() << std::format("{} ({}, width {}, {}, {}) draws past its item rect by {:.1f} "
                                                  "left, {:.1f} top, {:.1f} right, {:.1f} bottom; its drawOutset() "
                                                  "allows {} left, {} top, {} right, {} bottom",
                                                  c.name, on ? "on" : "off", width, state, dark ? "dark" : "light",
                                                  std::max(left, 0.0f), std::max(top, 0.0f), std::max(right, 0.0f),
                                                  std::max(bottom, 0.0f), o.left, o.top, o.right, o.bottom);
                        }
                    };
                    const auto measured = [&](std::string name) {
                        state = std::move(name);
                        render(body, 20);
                        measure = true;
                        render(body);
                        measure = false;
                    };
                    mouse(away(), true);
                    render(body);
                    mouse(away(), false);
                    measured("normal");
                    mouse(center);
                    measured("hovered");
                    mouse(away());
                    key(ImGuiKey_Tab, body);
                    measured("focused");
                    key(ImGuiKey_Escape, body);
                }
    }
    if (triangles == 0) fail() << "no control drew a triangle into its window: nothing was checked";
    note(std::format("{}: {} triangles checked", m_skin, triangles));
}

// ------------------------------------------------------------------ tokens

/// A token the design takes and its default in one mode (designTokenDefaults()).
struct DefaultToken {
    const TokenSpec* spec = nullptr;
    TokenValue value;
};

/// The tokens design `design` takes, the shared ones then its skin's (Design::skinTokens), with the defaults a theme
/// of the design in mode `dark` has (what tokensOf() lists as `default`).
std::vector<DefaultToken> designTokenDefaults(std::string_view design, bool dark) {
    std::vector<DefaultToken> out;
    const Theme t = themeFor(design, dark);
    const SkinTokens shared = designTokens(t);
    for (const TokenField<SkinTokens>& f : sharedTokenFields())
        out.push_back({&f.spec, tokenValueOf(f.spec, f.get(shared))});
    if (const TokenSchema* schema = designFor(design).skinTokens) {
        const std::vector<TokenResolved> values = resolveSkinTokens(t);
        require(values.size() == schema->specs.size(), std::format("{}: its skin's token defaults are {}, its specs {}",
                                                                   design, values.size(), schema->specs.size()));
        for (std::size_t k = 0; k < values.size(); ++k)
            out.push_back({&schema->specs[k], tokenValueOf(schema->specs[k], values[k])});
    }
    return out;
}

KitFrames Fixture::recordScenario(bool dark, const std::string& tokens,
                                  const std::function<bool(const KitFrames&)>& enough) {
    m_tokens = tokens;
    apply({.dark = dark});
    m_tokens.clear();
    // From one state whatever ran before (a run that stopped early included): a click on the root window's empty
    // corner closes what's open and focuses it, and nothing is hovered.
    const auto nothing = [](const Skin&) {};
    mouse(away(), true);
    render(nothing);
    mouse(away(), false);
    render(nothing, 2);
    KitFrames out;
    out.style = styleSignature(ImGui::GetStyle());
    m_afterRender = [&] {
        std::vector<std::uint64_t>& lists = out.frames.emplace_back();
        for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
            lists.push_back(drawListSignature(*list));
    };
    // The cheap parts that draw the most first, so a token that changes something is usually seen early.
    static constexpr std::array parts{&Fixture::overlaysIn, &Fixture::menusIn, &Fixture::dialogsIn, &Fixture::statesIn};
    if (!enough || !enough(out))
        for (const auto part : parts) {
            (this->*part)(dark);
            if (enough && enough(out)) break;
        }
    m_afterRender = nullptr;
    return out;
}

// Every token the design takes (designTokenDefaults()) changes what it draws: set to
// another value (perturbedTokens()) alone, in light, else in dark, the scenario (overlays, menus, dialogs, every
// control's states) draws something differently, or ImGui's style differs. A token whose spec says why it's unchecked
// is listed as skipped; it's still tried, and one that does change the drawing is noted (its reason may be stale).
void Fixture::declaredTokens() {
    static_cast<void>(recordScenario(false, "")); // the first run after the fixture's start draws some things apart
    std::array<KitFrames, 2> base, again;
    std::array<std::vector<DefaultToken>, 2> defaults;
    for (const bool dark : {false, true}) {
        const auto i = static_cast<std::size_t>(dark);
        base[i] = recordScenario(dark, "");
        again[i] = recordScenario(dark, "");
        defaults[i] = designTokenDefaults(m_skin, dark);
        note(std::format("{} ({}): {} of {} draw lists drawn the same twice, compared", m_skin, dark ? "dark" : "light",
                         stableLists(base[i], again[i]),
                         std::ranges::fold_left(base[i].frames, std::size_t{0},
                                                [](std::size_t n, const auto& f) { return n + f.size(); })));
    }
    require(defaults[0].size() == defaults[1].size(), "light and dark list different tokens");
    int checked = 0, skipped = 0;
    for (std::size_t k = 0; k < defaults[0].size(); ++k) {
        const TokenSpec& spec = *defaults[0][k].spec;
        bool changed = false;
        std::string tried;
        for (const bool dark : {false, true}) {
            const auto i = static_cast<std::size_t>(dark);
            for (const std::string& value : perturbedTokens(spec, defaults[i][k].value)) {
                if (!dark) tried += (tried.empty() ? "" : " or ") + value;
                recordScenario(dark, std::format("{{ {} = {} }}", spec.name, value), [&](const KitFrames& run) {
                    changed = firstDifference(base[i], again[i], run).has_value();
                    return changed;
                });
                if (changed) break;
            }
            if (changed) break;
        }
        if (!spec.unchecked.empty()) {
            ++skipped;
            note(std::format("skipped '{}': {}{}", spec.name, spec.unchecked,
                             changed ? " (but changing it does change the drawing now)" : ""));
        } else {
            ++checked;
            if (!changed)
                fail() << m_skin << ": setting token '" << spec.name << "' to " << tried
                       << " changes nothing drawn, in light or dark";
        }
    }
    note(std::format("{}: {} tokens checked, {} skipped", m_skin, checked, skipped));
}

// Every token set explicitly to its default, as tokensOf() gives it (`default.light`, `default.dark`), changes nothing
// drawn: the defaults it lists are the ones the design draws with. On a difference, the tokens that make it alone are
// named.
void Fixture::tokenDefaults() {
    static_cast<void>(recordScenario(false, "")); // the first run after the fixture's start draws some things apart
    for (const bool dark : {false, true}) {
        const std::string_view mode = dark ? "dark" : "light";
        const KitFrames base = recordScenario(dark, "");
        const KitFrames again = recordScenario(dark, "");
        const std::string tokens = std::format(
            R"((function() local t = {{}} for _, k in ipairs(tokensOf("{}")) do t[k.name] = k.default.{} end return t end)())",
            m_skin, mode);
        const auto at = firstDifference(base, again, recordScenario(dark, tokens));
        if (!at) continue;
        std::string culprits;
        for (const DefaultToken& t : designTokenDefaults(m_skin, dark)) {
            const std::string one = std::format("{{ {} = {} }}", t.spec->name, luaLiteral(t.value));
            bool changed = false;
            recordScenario(dark, one, [&](const KitFrames& run) {
                changed = firstDifference(base, again, run).has_value();
                return changed;
            });
            if (changed)
                culprits += std::format("{}{} = {}", culprits.empty() ? "" : ", ", t.spec->name, luaLiteral(t.value));
        }
        fail() << m_skin << " (" << mode << "): every token set to its default changes "
               << (*at < 0 ? std::string{"ImGui's style"}
                           : std::format("what frame {} of {} draws", *at, base.frames.size()))
               << "; alone, " << (culprits.empty() ? std::string{"none does"} : culprits);
    }
}

// ------------------------------------------------------------------ switching skins from Lua

/// A page with an element of every registered type but ImGuiDemo (ImGui's own demo window: nothing of a skin), each
/// with an id (`k_<type>`) whose rect the check compares. Its Dialog is open; the drawer and the bottom sheet are
/// closed (two modals at once is no page an app shows).
constexpr std::string_view switchPage = R"(
    s = state { on = true, tab = 1, value = 0.5, text = "abc", dialog = true, drawer = false, sheet = false, page = 1 }
    root = ApplicationWindow { id = "k_ApplicationWindow",
        MenuBar { id = "k_MenuBar", Menu { id = "k_Menu", text = "File", MenuItem { id = "k_MenuItem", text = "Open" } } },
        TitleBar { id = "k_TitleBar", Text { "Title" } },
        TopAppBar { id = "k_TopAppBar", title = "Bar" },
        Column { id = "k_Column", spacing = 8,
            Row { id = "k_Row", Text { id = "k_Text", "Text" }, Label { id = "k_Label", text = "Label" },
                  Icon { id = "k_Icon", name = "home" }, Link { id = "k_Link", text = "Link" }, Spacer { id = "k_Spacer" },
                  Rectangle { id = "k_Rectangle", width = 20, height = 20 }, Separator { id = "k_Separator" } },
            Divider { id = "k_Divider" }, Row { Text { "a" }, Divider { vertical = true }, Text { "b" } },
            Row { Button { id = "k_Button", text = "Button" }, IconButton { id = "k_IconButton", icon = "add" },
                  Checkbox { id = "k_Checkbox", text = "Check" }, Switch { id = "k_Switch", text = "Switch" },
                  RadioGroup { id = "k_RadioGroup", model = { "a", "b" } }, RadioButton { id = "k_RadioButton", text = "r" },
                  Chip { id = "k_Chip", text = "Chip" }, SegmentedButton { id = "k_SegmentedButton", model = { "x", "y" } } },
            Row { Slider { id = "k_Slider", value = bind(s, "value") }, SpinBox { id = "k_SpinBox", value = 3 },
                  ComboBox { id = "k_ComboBox", model = { "one", "two" } }, ColorPicker { id = "k_ColorPicker", color = "#336699" } },
            Row { DatePicker { id = "k_DatePicker", label = "Date", date = "2026-12-18" },
                  TimePicker { id = "k_TimePicker", time = "09:30" }, Calendar { id = "k_Calendar", date = "2026-12-18" } },
            Row { TextField { id = "k_TextField", text = bind(s, "text"), label = "Field" },
                  TextArea { id = "k_TextArea", label = "Area", height = 60 } },
            Row { ProgressBar { id = "k_ProgressBar", value = 0.3 }, CircularProgress { id = "k_CircularProgress", value = 0.6 },
                  BusyIndicator { id = "k_BusyIndicator" }, Timer { id = "k_Timer", interval = 1000, running = true } },
            Grid { id = "k_Grid", columns = 3, Card { id = "k_Card", width = 60, height = 30 },
                   Box { id = "k_Box", width = 60, height = 30 }, Item { id = "k_Item", Text { "item" } } },
            ScrollView { id = "k_ScrollView", height = 60, Column { height = 200, Text { "scrolled" } } },
            ListView { id = "k_ListView", height = 80, model = { 1, 2, 3 }, key = function(n) return n end,
                       delegate = function(n) return ListItem { text = tostring(n), supportingText = "row" } end },
            ListItem { id = "k_ListItem", text = "List item", supportingText = "Supporting" },
            TabBar { id = "k_TabBar", currentIndex = bind(s, "tab"),
                     Tab { id = "k_Tab", title = "One", Text { "first" } }, Tab { title = "Two", Text { "second" } } },
            Section { id = "k_Section", title = "Section", expanded = true, Text { "inside" } },
            Expander { id = "k_Expander", title = "Expander", Text { "folded" } },
            TreeNode { id = "k_TreeNode", text = "Tree", Text { "leaf" } },
            Repeater { id = "k_Repeater", model = { 1, 2 }, delegate = function(n) return Text { "repeated " .. n } end },
            If { id = "k_If", condition = function() return s.on end, Text { "shown" } },
            Loader { id = "k_Loader", item = function() return Text { "loaded" } end },
            Responsive { id = "k_Responsive", compact = Text { "compact" }, medium = Text { "medium" },
                         expanded = Text { "expanded" } },
            NavigationBar { id = "k_NavigationBar", NavigationItem { id = "k_NavigationItem", text = "a", icon = "home" },
                            NavigationItem { text = "b", icon = "add" } },
            Row { NavigationRail { id = "k_NavigationRail", NavigationItem { text = "a", icon = "home" } },
                  Box { width = 500, height = 200,
                        NavigationSuite { id = "k_NavigationSuite", content = Text { "content" },
                                          NavigationItem { text = "a", icon = "home" },
                                          NavigationItem { text = "b", icon = "add" } } } },
            @features@
            Table { id = "k_Table", columns = { "A", "B" }, rows = { { "a", 1 }, { "b", 2 } }, height = 100 },
            Canvas { id = "k_Canvas", width = 100, height = 40,
                     onPaint = function(_, p) p:line(0, 0, 100, 40, "primary", 1) end },
            Image { id = "k_Image", source = "imlui:/icon/icon.png", width = 32, height = 32 },
            DockSpace { id = "k_DockSpace", name = "kitDock", height = 120 },
        },
        Window { id = "k_Window", title = "Window", Text { "in a window" } },
        Dialog { id = "k_Dialog", title = "Dialog", open = bind(s, "dialog"), Text { "in a dialog" } },
        ModalNavigationDrawer { id = "k_ModalNavigationDrawer", open = bind(s, "drawer"), NavigationItem { text = "a" } },
        BottomSheet { id = "k_BottomSheet", open = bind(s, "sheet"), Text { "in a sheet" } },
        Snackbar { id = "k_Snackbar", text = "Saved", actionText = "Undo", closable = true, shownAt = 0,
                   duration = 100000000 },
    }
    -- The size of every element with an id, as "k_<type> <width>x<height>" lines, sorted.
    function kitSizes()
        local lines = {}
        for _, id in ipairs(kitIds) do
            local r = rectOf(id)
            if r then lines[#lines + 1] = string.format("%s %.2fx%.2f", id, r.width, r.height) end
        end
        table.sort(lines)
        return table.concat(lines, "\n")
    end)";

/// The types the page leaves out, with why.
constexpr std::array<std::string_view, 1> switchPageSkips{"ImGuiDemo"};

/// Collects garbage and renders frames until Lua's heap stops shrinking, then a long idle stretch (the leak suite's
/// settle() and age()): what the switches dropped is gone, and the caches that drop by age dropped it.
void settleForSample(HeadlessFrame& h) {
    const auto heap = [&] {
        (void)h.run("kitHeap = collectgarbage('count')");
        double kb = -1.0;
        if (h.pushName("kitHeap") == lua::Type::Number) kb = lua::tonumber(h.state(), -1);
        lua::pop(h.state());
        return kb;
    };
    double last = -2.0;
    for (int round = 0; round < 32; ++round) {
        (void)h.run("collectgarbage(); collectgarbage()");
        h.renderFrames("root", 2);
        const double now = heap();
        if (now == last) break;
        last = now;
    }
    ImGuiContext& g = *ImGui::GetCurrentContext();
    g.FrameCount += 1000;
    g.FrameCountEnded += 1000;
    g.FrameCountRendered += 1000;
    h.advanceTime(61.0);
    h.renderFrames("root", 3);
    imgui::compactFontAtlas();
    (void)h.run("collectgarbage(); collectgarbage()");
    h.renderFrames("root", 2);
}

/// From Lua: the page switched from `skinName` to every other linked skin and back, in light and dark. No script
/// error, every element laid out at the same size once back, and no counter of the leak suite's growing over a second
/// round of the switches.
void skinSwitch(std::string_view skinName) {
    const std::string skinUnderTest{skinName};
    std::vector<std::string> others;
    for (const std::string& name : skinsUnderTest())
        if (name != skinUnderTest) others.push_back(name);
    for (const std::string& name : kitDesigns)
        if (name != skinUnderTest) others.push_back(name);
    HeadlessFrame h{HeadlessFrame::Options{.width = displayW,
                                           .height = displayH,
                                           .builtins = true,
                                           .fullDebug = true,
                                           .textureBackend = true,
                                           .rootWindow = false,
                                           .overlays = true}};
    catchImGuiErrors();
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    h.start();
    {
        const std::string error = runDesignScripts(h);
        require(error.empty(), std::format("the design scripts didn't run: {}", error));
    }
    require(skinOf(skinUnderTest).has_value(), std::format("no skin or design '{}' is registered", skinUnderTest));

    // The page holds every registered type: the core's, and a sample of each linked feature's
    // (LinkedFeature::sampleElements).
    std::string features;
    for (const LinkedFeature& f : linkedFeatures())
        features += f.sampleElements;
    std::string page{switchPage};
    page.replace(page.find("@features@"), std::string_view{"@features@"}.size(), features);
    std::string ids = "kitIds = {";
    for (const std::string& type : h.types().typeNames()) {
        if (std::ranges::contains(switchPageSkips, type)) continue;
        if (!page.contains(std::format("{} {{ id = \"k_{}\"", type, type)))
            fail() << "the page has no " << type << " (a type registered since: add it to switchPage, or to its feature's sampleElements)";
        ids += std::format("\"k_{}\", ", type);
    }
    ids += "}";
    require(h.run(ids).empty(), "kitIds");
    const auto switchTo = [&](std::string_view design, bool dark) {
        const std::string error = h.run(std::format(R"(theme {{ design = "{}", dark = {} }})", design, dark));
        if (!error.empty()) fail() << "theme " << design << ": " << error;
        h.renderFrames("root", 4); // applied at the next frame's start; the layout settles on the frames after
    };
    const auto sizes = [&] {
        (void)h.run("kitSizesText = kitSizes()");
        std::string out;
        if (h.pushName("kitSizesText") == lua::Type::String) out = std::string{lua::tostring(h.state(), -1)};
        lua::pop(h.state());
        return out;
    };
    switchTo(skinUnderTest, false);
    {
        const std::string error = h.run(page);
        require(error.empty(), std::format("the page didn't load: {}", error));
    }
    h.renderFrames("root", 10);

    // One round: in each mode, to every other skin and back, the sizes compared with the skin's own before.
    const auto round = [&](bool compare) {
        for (const bool dark : {false, true}) {
            switchTo(skinUnderTest, dark);
            const std::string before = sizes();
            if (compare && before.empty()) fail() << "no element has a rect";
            for (const std::string& other : others.empty() ? std::vector<std::string>{skinUnderTest} : others) {
                switchTo(other, others.empty() ? !dark : dark); // with no other skin: the other mode
                switchTo(skinUnderTest, dark);
                if (!compare) continue;
                const std::string after = sizes();
                if (after == before) continue;
                // The lines that differ.
                std::istringstream a{before}, b{after};
                std::string la, lb, diff;
                int shown = 0;
                while (std::getline(a, la) && std::getline(b, lb))
                    if (la != lb && shown++ < 8) diff += std::format("\n  {}  ->  {}", la, lb);
                fail() << std::format("{} {} -> {} -> {}", dark ? "dark" : "light", skinUnderTest, other, skinUnderTest)
                       << ": sizes changed" << diff;
            }
        }
    };
    round(true); // the first: what the switches build once (fonts baked, windows made)
    settleForSample(h);
    LeakSample first;
    std::vector<std::string> problems;
    sampleLeakCounters(first, h.state(), h.images(), problems);
    constexpr int rounds = 2;
    for (int i = 0; i < rounds; ++i)
        round(false);
    settleForSample(h);
    LeakSample last;
    sampleLeakCounters(last, h.state(), h.images(), problems);
    for (const std::string& p : problems)
        fail() << p;
    for (const LeakGrowth& g : leakGrowth(first, last, rounds))
        fail() << g.name << " grew from " << g.before << " to " << g.after << " over " << rounds
               << " rounds of switches (allowed " << g.allowed << ")";
    if (!luaui::errors().empty())
        fail() << luaui::errors().size() << " script errors, the first: " << luaui::errors().front();
    if (!kitImGuiErrors.empty())
        fail() << kitImGuiErrors.size() << " ImGui errors, the first: " << kitImGuiErrors.front();
}

// ------------------------------------------------------------------ the checks

template <void (Fixture::*Check)()>
void fixtureCheck(std::string_view skinName, SkinTestReport&) {
    Fixture f{skinName};
    try {
        (f.*Check)();
    } catch (const KitAbort&) {}
    f.finish();
}

void skinSwitchCheck(std::string_view skinName, SkinTestReport&) { skinSwitch(skinName); }

constexpr std::array<SkinTest, 17> kitTests{{
    {"Footprints", "every control's item rect is its size function's, at every look",
     &fixtureCheck<&Fixture::footprints>},
    {"DisabledFootprints", "the same, disabled", &fixtureCheck<&Fixture::disabledFootprints>},
    {"States", "every control hovered, pressed, clicked, focused and disabled, balanced",
     &fixtureCheck<&Fixture::states>},
    {"Cards", "a card is cardSize() around its content, balanced", &fixtureCheck<&Fixture::cards>},
    {"Dialogs", "dialogs and modal drawers open, close, balance", &fixtureCheck<&Fixture::dialogs>},
    {"Menus", "menus, submenus, split and anchored menus open, close, balance", &fixtureCheck<&Fixture::menus>},
    {"Overlays", "snackbars, tooltips, table cells, dock chrome draw balanced", &fixtureCheck<&Fixture::overlays>},
    {"ChromeQueries", "every chrome query and token is finite and in range", &fixtureCheck<&Fixture::chromeQueries>},
    {"Icons", "the icons the skin lists are in its pack, and it draws no other", &fixtureCheck<&Fixture::iconsResolve>},
    {"TextStyles", "the design's faces load and every text style draws", &fixtureCheck<&Fixture::textStyles>},
    {"TextContrast", "text meets WCAG 2's contrast on what it is drawn over", &fixtureCheck<&Fixture::textContrast>},
    {"VisibleFocus", "keyboard focus changes what a control draws", &fixtureCheck<&Fixture::visibleFocus>},
    {"Bounds", "a control draws inside its item rect and its declared outset", &fixtureCheck<&Fixture::bounds>},
    {"SkinSwitch", "switching to every other skin and back from Lua: no error, leak or size change", &skinSwitchCheck},
    {"DeclaredTokens", "changing any token the design takes changes what it draws",
     &fixtureCheck<&Fixture::declaredTokens>},
    {"TokenDefaults", "every token set to tokensOf()'s default changes nothing",
     &fixtureCheck<&Fixture::tokenDefaults>},
    {"FeatureLooks", "where each linked feature's look comes from: the skin's own, a base's or the neutral one",
     &fixtureCheck<&Fixture::featureLooks>},
}};

} // namespace

} // namespace imlui::testing::skin_kit

namespace imlui::testing {

void SkinTestReport::fail(std::string message) { m_failures.push_back(std::move(message)); }
void SkinTestReport::note(std::string message) { m_notes.push_back(std::move(message)); }

std::span<const SkinTest> skinTests() { return skin_kit::kitTests; }

void requireOwnLooks(std::vector<std::string> features) { skin_kit::kitRequireOwn = std::move(features); }

std::expected<std::vector<std::string>, std::string> loadDesignScripts(std::vector<std::filesystem::path> files) {
    skin_kit::kitDesignScripts = std::move(files);
    skin_kit::kitDesigns.clear();
    const std::vector<std::string> before = luaui::luaDesignNames();
    {
        HeadlessFrame h{HeadlessFrame::Options{.builtins = true, .applyThemes = false}};
        if (const std::string error = skin_kit::runDesignScripts(h); !error.empty()) return std::unexpected{error};
        if (!luaui::errors().empty()) return std::unexpected{luaui::errors().front()};
    }
    for (const std::string& name : luaui::luaDesignNames())
        if (!std::ranges::contains(before, name)) skin_kit::kitDesigns.push_back(name);
    return skin_kit::kitDesigns;
}

std::vector<std::string> designsUnderTest() { return skin_kit::kitDesigns; }

std::vector<std::string> skinsUnderTest() {
    std::vector<std::string> out;
    for (const LinkedSkin& s : linkedSkins())
        out.emplace_back(s.name);
    return out;
}

void runSkinTest(const SkinTest& test, std::string_view skin, SkinTestReport& report) {
    skin_kit::kitReport = &report;
    try {
        test.run(skin, report);
    } catch (const skin_kit::KitAbort&) {
    } catch (const std::exception& e) {
        report.fail(std::format("an exception: {}", e.what()));
    }
    skin_kit::kitReport = nullptr;
}

} // namespace imlui::testing
