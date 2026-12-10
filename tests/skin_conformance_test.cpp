// The skin conformance suite: one parameterized suite every skin runs (SkinConformanceTest, a test per check and skin).
// Its parameter is a skin under test (test::ConformanceSkin, tests/support/skin_conformance.cppm): the built-in designs
// "material" and "fluent", and any skin a test file adds. Each test registers the skin, selects it with
// `theme { design = name }` and draws every control through it, directly (Skin's virtuals, in a headless frame):
//
//   - Footprint: every control with a draw and a size function takes, in ImGui's item rect after the draw, exactly the
//     size the size function gives for the same arguments, where the cursor was (layouts place by the size before the
//     control draws), at each label (a word, none, one longer than the window), icon (none, a real one, a name no
//     font has), checked state and width (natural, fixed, fill); in light and dark, at the small, medium and large
//     token presets, at DPI scales 1 and 1.5 and at a zoom of 0.8; and disabled.
//   - Balanced stacks: ImGui's (windows, IDs, trees, colors, style vars, fonts, focus scopes, groups, item flags,
//     popups, disabled, item widths) and imlui's (widgets::surfaceDepth(), widgets::cardDepth(), the token scope: md::tokens(),
//     the nested controls: md::NestedControls::current()) are the same after every call as before, and after every
//     begin/end pair (cards, dialogs, drawers, menus, submenus, split menus, anchored menus), a begin returning false
//     included.
//   - States: each control drawn hovered, pressed, clicked, focused by the keyboard (Tab) and disabled with the mouse
//     on it, checked and not, through the harness's input (ImGui's io events), without an ImGui assertion (which
//     aborts) or a script error.
//   - Chrome and tokens: every chrome query returns finite, non-negative sizes and valid colors, in light and dark and
//     at each preset.
//   - Icons: every name the skin lists (Skin::iconNames()) is in its own icon pack (Design::iconPack) at each design
//     size, and every icon its controls draw in the tests above, but the app icons the tests pass, is one it lists.
//
// The theme switches of the leak suite (tests/leak_churn_test.cpp) and of its randomized churn go through every
// registered design, the skins added here included (its SetUp() registers them): a skin is churned for leaks there.
//
// Adding a skin to the suite: in any test file, at namespace scope,
//
//   import imlui.test.skin_conformance;
//   const bool flatInSuite = imlui::test::addConformanceSkin(
//       {.name = "flat", .design = flatDesign(), .factory = [] { return std::make_unique<FlatSkin>(); }});
//
// (`.design` is optional: without it the skin draws with Material's design). Every test below then also runs as
// `Skins/SkinConformanceTest.<Test>/flat`. A deviation a skin means to keep goes in footprintExceptions with its
// reason, never a weaker check.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.calendar;
import imlui.controls;
import imlui.lua.errors;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.widgets.card;
import imlui.skin.material.nested_controls;
import imlui.widgets.surface;
import imlui.skin.material.tokens;
import imlui.test.headless_frame;
import imlui.test.skin_conformance;
import imlui.skin.material;

using namespace imlui;

namespace {

/// The display, pixels: room for a control's variants stacked, the longest label included.
constexpr float displayW = 1600.0f, displayH = 2400.0f;

/// How far a footprint may be from the size function's, pixels: none (both come from the same arithmetic).
constexpr float footprintTolerance = 0.01f;

/// Draws what the test sets (`body`) through the active skin, in the root window.
class Composite final : public Element {
public:
    static void declare(TypeBuilder<Composite>&) {}
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return ImVec2{displayW, displayH}; }
    void render(Frame&) override {
        if (body) body(skin());
    }

    static inline std::function<void(const Skin&)> body;
};

// ------------------------------------------------------------------ stacks

/// Everything a call must leave as it found it.
struct Stacks {
    ImGuiErrorRecoveryState imgui{};
    ImGuiWindow* window = nullptr;
    int itemWidths = 0;
    std::size_t surfaces = 0;
    std::size_t cards = 0;
    const SkinTokens* tokens = nullptr;
    const md::NestedControls* nested = nullptr;
};

Stacks stacks() {
    Stacks s;
    ImGui::ErrorRecoveryStoreState(&s.imgui);
    s.window = ImGui::GetCurrentWindow();
    s.itemWidths = s.window->DC.ItemWidthStack.Size;
    s.surfaces = widgets::surfaceDepth();
    s.cards = widgets::cardDepth();
    s.tokens = &md::tokens();
    s.nested = &md::NestedControls::current();
    return s;
}

/// What differs between `a` (before) and `b` (after), "" when nothing.
std::string stackDiff(const Stacks& a, const Stacks& b) {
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
    if (a.window != b.window) out += " the current window changed;";
    if (a.tokens != b.tokens) out += " the token scope changed (pushTokens without popTokens?);";
    if (a.nested != b.nested) out += " the nested controls changed (NestedControls::push without pop?);";
    return out;
}

/// Puts the stacks back to `s` after a call left them changed (as imlui.lua.protected_render does after a Lua error),
/// so one unbalanced call is a failure of its own instead of an ImGui assertion later in the frame.
void recover(const Stacks& s) {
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
    for (int i = 0; i < 64 && &md::tokens() != s.tokens; ++i)
        md::popTokens();
    for (int i = 0; i < 64 && &md::NestedControls::current() != s.nested; ++i)
        md::NestedControls::pop();
}

/// The errors ImGui recovered from in a test (its recoverable user errors: an End() finding a PushID() left open
/// inside a popup a composite drew, ...). The suite turns ImGui's assertion on them off, so a skin's mistake is a
/// failure naming it instead of an abort.
std::vector<std::string> imguiErrors;

/// Records ImGui's recoverable errors instead of asserting on them (in the current context).
void catchImGuiErrors() {
    imguiErrors.clear();
    ImGuiContext& g = *ImGui::GetCurrentContext();
    g.ErrorCallback = [](ImGuiContext*, void*, const char* msg) { imguiErrors.emplace_back(msg); };
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigErrorRecoveryEnableAssert = false;
    io.ConfigErrorRecoveryEnableDebugLog = false;
    io.ConfigErrorRecoveryEnableTooltip = false;
}

/// The unbalanced calls a test found (the fixture resets it), and how many of them it lists.
int unbalancedCalls = 0;
constexpr int maxReported = 20;

/// Runs `call` and fails, naming `what`, when it left a stack changed (and puts the stacks back).
template <class F>
void balanced(std::string_view what, F&& call) {
    const Stacks before = stacks();
    std::forward<F>(call)();
    if (const std::string diff = stackDiff(before, stacks()); !diff.empty()) {
        if (++unbalancedCalls <= maxReported)
            ADD_FAILURE() << what << " left the stacks changed:" << diff;
        else if (unbalancedCalls == maxReported + 1)
            ADD_FAILURE() << "more calls left the stacks changed (only the first " << maxReported << " are listed)";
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
    Size size{}; ///< empty: the control has no size function (a menu row)
};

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

ChartOptions chartOptions(const Args& a) {
    ChartOptions o;
    o.bars = a.on;
    o.width = a.width;
    o.height = a.on ? 80.0f : 0.0f;
    o.title = visible(a.label);
    return o;
}

const std::vector<float> chartValues{3, 1, 4, 1, 5, 9, 2, 6};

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
                       s.navigationBarItem("##nav", a.icon, visible(a.label), a.on, a.on ? "." : "", a.width);
                   },
                   [](const Skin& s, const Args& a) { return s.navigationBarItemSize(a.width); }});
    out.push_back({"navigationRailItem",
                   [](const Skin& s, Args& a) {
                       s.navigationRailItem("##nav", a.icon, visible(a.label), a.on, a.on ? "12" : "", a.width);
                   },
                   [](const Skin& s, const Args& a) { return s.navigationRailItemSize(a.width); }});
    // The Divider element passes a resolved width (its `width`, or the room it has), never 0 or -1.
    out.push_back(
        {"divider",
         [](const Skin& s, Args& a) { s.divider(a.on ? 16.0f : 0.0f, a.on ? 8.0f : 0.0f, resolvedWidth(a.width)); },
         [](const Skin& s, const Args& a) { return s.dividerSize(resolvedWidth(a.width)); }});
    out.push_back({"chart", [](const Skin& s, Args& a) { s.chart("##chart", chartValues, chartOptions(a)); },
                   [](const Skin& s, const Args& a) { return s.chartSize(chartOptions(a)); }});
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
    return out;
}

/// The footprints a skin is allowed to differ in, by "<skin>/<control>", with the reason. Keep it empty unless a
/// deviation is meant; a known bug goes here only with an issue to fix it.
const std::map<std::string, std::string, std::less<>> footprintExceptions{};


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

// ------------------------------------------------------------------ the fixture

class SkinConformanceTest : public ::testing::TestWithParam<test::ConformanceSkin> {
protected:
    SkinConformanceTest() { m_h.registerType<Composite>("Composite"); }
    ~SkinConformanceTest() override {
        Composite::body = nullptr;
        setZoom(1.0f);
        setContentScale(1.0f);
        setTheme(Theme{});
        applyPendingTheme();
    }

    void SetUp() override {
        unbalancedCalls = 0;
        catchImGuiErrors();
        test::registerConformanceSkin(GetParam());
        ASSERT_TRUE(hasSkin(GetParam().name));
        ASSERT_EQ(m_h.run("root = Composite {}"), "");
        apply({});
        ASSERT_EQ(skin().name().empty(), false);
        m_iconPack = std::string{activeIconPack()};
        for (const std::string_view name : skin().iconNames())
            m_declared.emplace(name);
        icons[1] = !m_iconPack.empty() && iconPackCode(m_iconPack, "home") != 0 ? std::format("{}:home", m_iconPack)
                                                                                : std::string{"app_icon:home"};
        // Every icon the controls draw from here on, the app icons the tests pass left out (by their exact names):
        // checked in TearDown.
        setIconDrawRecorder([this](std::string_view name) {
            if (name != icons[1] && name != icons[2]) m_drawn.emplace(name);
        });
    }
    void TearDown() override {
        setIconDrawRecorder({});
        // The skin draws only the names it lists, from its own pack.
        for (const std::string& name : m_drawn) {
            EXPECT_TRUE(m_declared.contains(name))
                << GetParam().name << " draws icon '" << name << "', which its iconNames() doesn't list";
            if (!m_iconPack.empty())
                EXPECT_NE(iconPackCode(m_iconPack, name), 0u)
                    << GetParam().name << " draws icon '" << name << "', which its pack '" << m_iconPack << "' lacks";
        }
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        EXPECT_TRUE(imguiErrors.empty()) << imguiErrors.size() << " ImGui errors, the first: " << imguiErrors.front();
    }

    /// Makes `look` the theme (between frames, as the Engine does), with the skin under test.
    void apply(const Look& look) {
        setContentScale(look.scale);
        setZoom(look.zoom);
        ASSERT_EQ(m_h.run(std::format(R"(theme {{ design = "{}", dark = {}, tokens = {} }})", GetParam().name,
                                      look.dark, look.preset->tokens)),
                  "");
        ASSERT_TRUE(applyPendingTheme());
        ASSERT_EQ(theme().design, GetParam().name);
    }

    /// Renders `frames` frames drawing `body` at the root window's start.
    void render(std::function<void(const Skin&)> body, int frames = 1) {
        Composite::body = std::move(body);
        m_h.renderFrames("root", frames);
        Composite::body = nullptr;
    }

    /// A key pressed and released (two frames of `body`).
    void key(ImGuiKey k, const std::function<void(const Skin&)>& body) {
        ImGui::GetIO().AddKeyEvent(k, true);
        render(body);
        ImGui::GetIO().AddKeyEvent(k, false);
        render(body);
    }
    static void mouse(ImVec2 at, std::optional<bool> down = std::nullopt) {
        ImGui::GetIO().AddMousePosEvent(at.x, at.y);
        if (down) ImGui::GetIO().AddMouseButtonEvent(0, *down);
    }
    static ImVec2 away() { return {displayW - 2.0f, displayH - 2.0f}; }

    /// Draws every variant of `c` stacked down the window and checks each one's footprint and stacks.
    void checkFootprints(const Control& c, const std::string& at, bool disabled);

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.width = displayW, .height = displayH, .builtins = true}};
    std::array<Values, labels.size() * icons.size() * 2> m_values{};
    std::string m_iconPack;                         ///< the skin's design's pack
    std::set<std::string, std::less<>> m_declared;  ///< its iconNames()
    std::set<std::string, std::less<>> m_drawn;     ///< the icons its controls drew
};

void SkinConformanceTest::checkFootprints(const Control& c, const std::string& at, bool disabled) {
    const std::string key = std::format("{}/{}", GetParam().name, c.name);
    const std::string where = std::format("{} under {}", at, GetParam().name);
    const auto exception = footprintExceptions.find(key);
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
                        if (!check || !size || exception != footprintExceptions.end() || failures > 8) continue;
                        const ImVec2 drawn{max.x - min.x, max.y - min.y};
                        const bool ok = std::abs(min.x - pos.x) <= footprintTolerance &&
                                        std::abs(min.y - pos.y) <= footprintTolerance &&
                                        std::abs(drawn.x - size->x) <= footprintTolerance &&
                                        std::abs(drawn.y - size->y) <= footprintTolerance;
                        if (!ok) {
                            ++failures;
                            ADD_FAILURE() << what << ": drew " << drawn.x << " x " << drawn.y << " at +"
                                          << (min.x - pos.x) << ", +" << (min.y - pos.y) << ", its size function says "
                                          << size->x << " x " << size->y;
                        }
                    }
        };
    };
    mouse(away());
    render(body(false)); // a first frame: what settles on it (an auto-fit, an animation's start)
    render(body(true));
}

} // namespace

// The built-in instantiation covers the designs the library registers: a design the library adds can't miss the suite.
TEST(SkinConformanceSuite, CoversEveryDesignTheLibraryRegisters) {
    const std::vector<test::ConformanceSkin> suite = test::conformanceSkins();
    for (const std::string& name : test::librarySkinNames())
        EXPECT_TRUE(std::ranges::any_of(suite, [&](const test::ConformanceSkin& s) { return s.name == name; }))
            << "skin '" << name << "' is registered by the library but not in test::builtInSkins";
    for (const std::string_view name : test::builtInSkins)
        EXPECT_TRUE(hasSkin(name)) << name;
}

// Every control's item rect is its size function's, where the cursor was, at every look.
TEST_P(SkinConformanceTest, FootprintsMatchTheSizeFunctions) {
    const std::vector<Control> all = controls();
    for (const Look& look : footprintLooks()) {
        apply(look);
        for (const Control& c : all)
            checkFootprints(c, look.name(), false);
    }
}

// Disabled, the same footprints.
TEST_P(SkinConformanceTest, DisabledFootprintsMatchTheSizeFunctions) {
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
        for (const Control& c : controls())
            checkFootprints(c, Look{.dark = dark}.name(), true);
    }
}

// Each control hovered, pressed, clicked, focused by Tab and disabled under the mouse, checked and not, in light and
// dark: no assertion, no script error, the stacks balanced on every frame.
TEST_P(SkinConformanceTest, ControlsDrawInEveryState) {
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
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
                EXPECT_TRUE(luaui::errors().empty()) << what;
            }
    }
}

// A card's footprint is cardSize() around its content; the begin/end pair balances whether the card shows or not.
TEST_P(SkinConformanceTest, CardsBalanceAndTakeTheirSize) {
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
                        EXPECT_NEAR(ImGui::GetItemRectMin().x, at.x, footprintTolerance) << what;
                        // Clipped away (begin returns false): balanced as well.
                        ImGui::SetCursorScreenPos({at.x, displayH + 500.0f});
                        balanced(what + " clipped", [&] {
                            if (s.beginCard("##clipped", variant, width, 16.0f, height, std::nullopt, -1.0f))
                                ImGui::Dummy({50.0f, content});
                            s.endCard();
                        });
                    };
                    render(body, 3);
                    EXPECT_NEAR(drawn.x, size.x, footprintTolerance) << what;
                    EXPECT_NEAR(drawn.y, size.y, footprintTolerance) << what;
                }
    }
}

// Dialogs and modal drawers: closed (begin false), opening, open, closed by Escape; balanced on every frame.
TEST_P(SkinConformanceTest, DialogsAndDrawersBalance) {
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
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
        EXPECT_FALSE(drawerOpen);
    }
}

// Menus in a menu bar (with a submenu and a split submenu), opened and walked; an anchored menu opened and closed.
TEST_P(SkinConformanceTest, MenusBalance) {
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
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
        EXPECT_TRUE(anchoredOpen);
        key(ImGuiKey_DownArrow, body);
        key(ImGuiKey_Escape, body);
        render(body, 2);
        EXPECT_FALSE(anchoredOpen);
    }
}

// The overlays and the chrome that draws without items: snackbars, tooltips, table cells, a broken image, dock tabs and
// a floating dock frame, in every state they take.
TEST_P(SkinConformanceTest, OverlaysAndChromeDrawBalanced) {
    for (const bool dark : {false, true}) {
        apply({.dark = dark});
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
                    balanced("snackbar", [&] { s.snackbar(content, t); });
                    ImGui::PopID();
                }
            balanced("button", [&] { s.button("Tip", ButtonVariant::Text, {}, ""); });
            for (const std::string_view tip : {std::string_view{"Tip"}, std::string_view{labels[2]}})
                for (const TooltipAppearance appearance : {TooltipAppearance::Normal, TooltipAppearance::Inverted})
                    balanced("tooltip", [&] { s.tooltip(tip, appearance); });
            const Skin::TableChrome table = s.tableChrome();
            if (ImGui::BeginTable("##table", 2)) {
                ImGui::TableNextRow(0, table.headerHeight);
                for (const std::string_view h : {std::string_view{"Header"}, std::string_view{labels[2]}}) {
                    ImGui::TableNextColumn();
                    balanced("table header cell", [&] { s.tableHeaderCell(h, table.headerHeight, {}); });
                    balanced("sorted table header cell", [&] {
                        s.tableHeaderCell(h, table.headerHeight, {.align = 1.0f, .descending = true});
                    });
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
    }
}

// Every chrome query and the tokens: finite, non-negative sizes and valid colors, in light and dark, at each preset.
TEST_P(SkinConformanceTest, ChromeQueriesAreSane) {
    const auto color = [](std::string_view what, Color c) {
        for (const float v : {c.r, c.g, c.b, c.a})
            EXPECT_TRUE(std::isfinite(v) && v >= 0.0f && v <= 1.0f)
                << what << ": " << c.r << ", " << c.g << ", " << c.b << ", " << c.a;
    };
    const auto size = [](std::string_view what, float v) {
        EXPECT_TRUE(std::isfinite(v) && v >= 0.0f) << what << ": " << v;
    };
    for (const bool dark : {false, true})
        for (const Preset& p : presets) {
            apply({.dark = dark, .preset = &p});
            render([&](const Skin& s) {
                const SkinTokens& t = s.tokens();
                EXPECT_GT(t.controlHeight, 0.0f);
                EXPECT_GT(t.compactHeight, 0.0f);
                EXPECT_GT(t.iconSize, 0.0f);
                EXPECT_GT(t.density, 0.0f);
                for (const float v : {t.controlRadius, t.overlayRadius, t.strokeWidth, t.focusStrokeWidth,
                                      t.focusOffset, t.inputUnderlineWidth, t.paddingX, t.gap})
                    size("a token", v);
                const ImVec2 ib = s.iconButtonSize();
                EXPECT_GT(ib.x, 0.0f);
                EXPECT_GT(ib.y, 0.0f);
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
                    EXPECT_GT(bar.rowHeight, 0.0f);
                    EXPECT_GE(bar.height, bar.rowHeight);
                    color("top app bar background", bar.background);
                    color("top app bar scrolledBackground", bar.scrolledBackground);
                    color("top app bar title", bar.title);
                }
                const Skin::TableChrome table = s.tableChrome();
                color("table border", table.border);
                color("table header", table.header);
                color("table selectedText", table.selectedText);
                size("table cellPaddingX", table.cellPaddingX);
                EXPECT_GT(table.headerHeight, 0.0f);
                size("table rowHeight", table.rowHeight);
                color("separatorTextColor", s.separatorTextColor());
                if (const auto link = s.linkColor()) color("linkColor", *link);
                const Skin::SnackbarTiming timing = s.snackbarTiming();
                EXPECT_TRUE(std::isfinite(timing.enterSeconds) && timing.enterSeconds >= 0.0);
                EXPECT_TRUE(std::isfinite(timing.exitSeconds) && timing.exitSeconds >= 0.0);
                const Skin::DialogActionsChrome actions = s.dialogActionsChrome();
                size("dialog actions gap", actions.gap);
                size("dialog actions spacing", actions.spacing);
                const Skin::TitleBarChrome title = s.titleBarChrome();
                EXPECT_GT(title.height, 0.0f);
                size("title bar padding", title.padding);
                EXPECT_GT(title.button.x, 0.0f);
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
                EXPECT_FALSE(s.name().empty());
            });
        }
}

// Every name the skin lists (Skin::iconNames()) is in its own pack (Design::iconPack), by that pack's own name, at
// each of its design sizes, in its font: a program that links only the packs of the skins it uses draws its controls
// whole. A skin that names no pack draws with the program's packs in their order. (What the controls draw is checked
// against the list in every test's TearDown.)
TEST_P(SkinConformanceTest, IconsResolve) {
    EXPECT_FALSE(skin().iconNames().empty());
    const std::string_view own = activeIconPack();
    const IconPack* pack = own.empty() ? nullptr : findIconPack(own);
    if (!own.empty()) ASSERT_NE(pack, nullptr) << "the design's icon pack '" << own << "' isn't linked";
    for (const std::string_view name : skin().iconNames()) {
        const IconGlyph g = iconGlyph(own.empty() ? std::string{name} : std::format("{}:{}", own, name));
        ASSERT_FALSE(g.text.empty()) << name;
        ASSERT_NE(g.font, nullptr) << name;
        EXPECT_TRUE(g.font->IsGlyphInFont(static_cast<ImWchar>(g.code))) << name;
    }
    if (!pack) return;
    ImFont* font = iconPackFont(own);
    ASSERT_NE(font, nullptr) << pack->font;
    // Each name at each of the pack's design sizes, read from its codes table itself ("<name>_<px>"): iconPackCode()
    // would take the next nearest size for a missing one, so a gap would pass unseen there.
    std::map<std::string, unsigned, std::less<>> codes;
    {
        const std::optional<std::string> table = m_h.resources().readText(pack->codepoints);
        ASSERT_TRUE(table) << pack->codepoints;
        std::istringstream in{*table};
        std::string key, hex;
        while (in >> key >> hex)
            codes.emplace(key, static_cast<unsigned>(std::stoul(hex, nullptr, 16)));
    }
    // Upstream gaps, by "<name>_<px>": Fluent UI System Icons has no 16px image_off (at the pinned commit, only 20,
    // 24, 28, 32 and 48), so a broken image drawn small (Fluent's brokenImage(), in a tiny Image) takes the 20px design
    // scaled down (iconPackCode()'s next nearest size).
    static const std::set<std::string, std::less<>> noDesign{"image_off_16"};
    for (const std::string_view name : skin().iconNames()) {
        if (pack->sizes.empty()) {
            const auto it = codes.find(name);
            ASSERT_NE(it, codes.end()) << name << " isn't in the codes table of " << own;
            EXPECT_TRUE(font->IsGlyphInFont(static_cast<ImWchar>(it->second))) << name;
            continue;
        }
        for (const int px : pack->sizes) {
            const std::string key = std::format("{}_{}", name, px);
            const auto it = codes.find(key);
            if (it == codes.end()) {
                EXPECT_TRUE(noDesign.contains(key)) << key << " isn't in the codes table of " << own;
                continue;
            }
            EXPECT_FALSE(noDesign.contains(key)) << key << " has a design now: drop it from noDesign";
            EXPECT_TRUE(font->IsGlyphInFont(static_cast<ImWchar>(it->second))) << key;
        }
    }
}

INSTANTIATE_TEST_SUITE_P(Skins, SkinConformanceTest, ::testing::ValuesIn(test::conformanceSkins()),
                         [](const ::testing::TestParamInfo<test::ConformanceSkin>& info) {
                             std::string name = info.param.name;
                             for (char& c : name)
                                 if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
                             return name;
                         });
