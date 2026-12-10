// NavigationSuite: navigation that adapts to its width (Material 3's navigation suite), as a typed element: a bottom
// NavigationBar when compact, a NavigationRail from medium up, optionally a permanent drawer from a size class up, with
// the content beside or above it, from one declaration.
export module imlui.ui.elements.navigation_suite;

import std;

import imgui;
import imlui.color;
import imlui.skin;
import imlui.widgets;
import imlui.ui.enum_names;
import imlui.ui.navigation_scope;
import imlui.ui.size_class;
import imlui.ui.elements.navigation_bar;
import imlui.ui.elements.navigation_rail;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.ui.scroll_indicator;

export namespace imlui {

/// Navigation that follows the size class of its own width: its children (NavigationItems) render as a bottom bar
/// below the `content` element when compact, as a rail to its left from medium up, and as a permanent drawer from
/// `drawerFrom` up (never by default). `layout` forces one. The content keeps its ImGui IDs whichever is shown, so
/// its state (scroll positions, a field being typed in) survives a rotation.
///
/// Props:   layout = "auto" ("bar", "rail", "drawer"), drawerFrom = unset (a size class), drawerWidth = 360,
///          color = unset (the bar's or the rail's)
/// Read:    current ("bar", "rail" or "drawer": the layout shown, written back when it changes)
/// Raw:     content (an element), header (an element, rail and drawer only), width, height
class NavigationSuite final : public Element {
public:
    /// Which navigation it shows: Auto picks by the size class of its width.
    enum class Layout { Auto, Bar, Rail, Drawer };

    static void declare(TypeBuilder<NavigationSuite>& type);

    void render(Frame& frame) override;

    /// The layout `requested` resolves to at width class `widthClass`: itself unless Auto; then a bar when compact,
    /// a drawer from `drawerFrom` up, else a rail.
    [[nodiscard]] static Layout resolve(Layout requested, SizeClass widthClass, std::optional<SizeClass> drawerFrom);

    [[nodiscard]] Layout layout() const;
    void setLayout(Layout layout);
    /// The smallest size class Auto shows a permanent drawer at; unset: never.
    [[nodiscard]] const std::optional<SizeClass>& drawerFrom() const;
    void setDrawerFrom(std::optional<SizeClass> drawerFrom);
    [[nodiscard]] float drawerWidth() const; ///< dp
    void setDrawerWidth(float width);
    /// The navigation's container color; unset: the skin's bar color for the bar, its rail color otherwise.
    [[nodiscard]] const std::optional<Color>& color() const;
    void setColor(std::optional<Color> color);
    /// The layout shown on the last frame (Bar before the first).
    [[nodiscard]] Layout current() const;

private:
    Layout m_layout = Layout::Auto;
    std::optional<SizeClass> m_drawerFrom;
    float m_drawerWidth = 360.0f;
    std::optional<Color> m_color;
    std::optional<Layout> m_current;
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::NavigationSuite::Layout> {
    static constexpr std::string_view name = "NavigationSuiteLayout";
    static constexpr std::string_view doc = "The navigation a NavigationSuite shows: `auto` picks by its width.";
    static constexpr std::pair<imlui::NavigationSuite::Layout, std::string_view> values[] = {
        {imlui::NavigationSuite::Layout::Auto, "auto"},
        {imlui::NavigationSuite::Layout::Bar, "bar"},
        {imlui::NavigationSuite::Layout::Rail, "rail"},
        {imlui::NavigationSuite::Layout::Drawer, "drawer"},
    };
};

module :private;

namespace imlui {

namespace {

/// The permanent drawer: a sheet `width` x `height` at the cursor on `color`, the `header` prop at its top, then the
/// destinations in drawer style (NavigationItem's default), 12dp in from its edges; they scroll when they don't fit.
/// Along the safe area's left edge its background reaches under the inset there, as the rail's does.
void renderDrawer(Frame& frame, float width, float height, Color color) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const auto [bgMin, bgMax] =
        layout::bleedIntoSafeArea(p, {p.x + width, p.y + height}, {.top = true, .bottom = true, .left = true});
    ImDrawList* dl = frame.drawList();
    dl->PushClipRect(bgMin, bgMax, false);
    draw::fillRoundRect(dl, bgMin, bgMax, 0.0f, color);
    dl->PopClipRect();
    widgets::pushSurface(color);
    const float pad = frame.dp(12);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, pad});
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, std::min(ImGui::GetStyle().ScrollbarSize, frame.dp(8)));
    const bool visible = ImGui::BeginChild("##drawer", {width, height}, ImGuiChildFlags_AlwaysUseWindowPadding,
                                           ImGuiWindowFlags_NoBackground | scrollbarFlags(std::nullopt));
    windows::note();
    ImGui::PopStyleVar(2);
    if (visible) {
        // The drawer style: the default scope, also inside a NavigationBar or NavigationRail around the suite.
        const NavigationScope scope{{}};
        if (frame.withElementProp("header", [](Frame::Child& header) { header.render(); })) ImGui::Dummy({0.0f, pad});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0.0f});
        frame.forEachChild([](Frame::Child& child) { child.render(); });
        ImGui::PopStyleVar();
    }
    drawScrollIndicator(std::nullopt);
    ImGui::EndChild();
    widgets::popSurface();
}

} // namespace

void NavigationSuite::declare(TypeBuilder<NavigationSuite>& type) {
    type.doc("Navigation that adapts to its width (Material 3's navigation suite): its children are the "
             "destinations (`NavigationItem`s, directly or from a `Repeater`), and `content` is the page. Compact "
             "(< 600dp): a bottom `NavigationBar` below the content. Medium and wider: a `NavigationRail` left of it. "
             "From `drawerFrom` up: a permanent navigation drawer left of it. `layout` forces one.\n"
             "Natural size: the available width and height (unless `width` / `height` are set). The content keeps its "
             "state when the layout changes (a rotation).")
        .fillsWidth(); // an unset width fills
    type.property("layout", &NavigationSuite::layout, &NavigationSuite::setLayout)
        .doc("`\"auto\"` (default) picks by the size class of the suite's width: `\"bar\"` when compact, `\"rail\"` "
             "from medium up, `\"drawer\"` from `drawerFrom` up. Any other value forces that layout.")
        .property("drawerFrom", &NavigationSuite::drawerFrom, &NavigationSuite::setDrawerFrom)
        .doc("The smallest size class (`\"medium\"`, `\"expanded\"`, `\"large\"`, `\"extraLarge\"`) at which "
             "`layout = \"auto\"` shows a permanent drawer instead of the rail. Unset: never.")
        .property("drawerWidth", &NavigationSuite::drawerWidth, &NavigationSuite::setDrawerWidth)
        .doc("The permanent drawer's width (dp), at most half the suite's.")
        .property("color", &NavigationSuite::color, &NavigationSuite::setColor)
        .doc("The navigation's container color; unset: the bar's (`surfaceContainer`) in the bar layout, the rail's "
             "(`surface`) in the rail and drawer layouts.")
        .property("current", &NavigationSuite::current)
        .doc("Read only: the layout shown (`\"bar\"`, `\"rail\"` or `\"drawer\"`), written back to the element when "
             "it changes (and on the first frame), with `onCurrentChanged(self, layout)`.");
    type.rawProperty("content", "Element|false")
        .doc("The page: laid out above the bar, or right of the rail or drawer, in the rest of the suite (a fill "
             "height fills it), and clipped to it.");
    type.rawProperty("header", "Element|false")
        .doc("An element at the top of the rail (centered) or the drawer (a menu `IconButton`, a FAB). The bar "
             "layout doesn't show it.");
}

NavigationSuite::Layout NavigationSuite::resolve(Layout requested, SizeClass widthClass,
                                                 std::optional<SizeClass> drawerFrom) {
    if (requested != Layout::Auto) return requested;
    if (widthClass == SizeClass::Compact) return Layout::Bar;
    if (drawerFrom && widthClass >= *drawerFrom) return Layout::Drawer;
    return Layout::Rail;
}

void NavigationSuite::render(Frame& frame) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = frame.resolvedWidth();
    const float h = frame.resolvedHeight(frame.available().y);
    const Layout shown = resolve(m_layout, sizeClassForWidth(w / frame.dp(1)), m_drawerFrom);
    if (m_current != shown) {
        m_current = shown;
        notify("current");
    }

    // The navigation and the content's rect. The bar goes below the content (rendered after it), the rail and the
    // drawer left of it.
    ImVec2 contentMin = p;
    ImVec2 contentMax{p.x + w, p.y + h};
    float barH = 0.0f; // the height the bar shows
    switch (shown) {
    case Layout::Auto: // resolved above
    case Layout::Bar:
        // Along the safe area's bottom, the on-screen keyboard slides over the bar: the content gets the room only
        // once the bar is covered.
        barH = NavigationBar::shownHeight(skin().navigationBarSize(w).y, contentMax.y);
        contentMax.y = std::max(p.y, contentMax.y - barH);
        break;
    case Layout::Rail:
        NavigationRail::renderRail(frame, h, m_color.value_or(skin().navigationRailColor()), frame.dp(12),
                                   NavigationRail::Align::Top);
        contentMin.x = std::min(contentMax.x, p.x + frame.dp(80));
        break;
    case Layout::Drawer: {
        const float drawerW = std::floor(std::min(frame.dp(m_drawerWidth), w * 0.5f));
        renderDrawer(frame, drawerW, h, m_color.value_or(skin().navigationRailColor()));
        contentMin.x = p.x + drawerW;
        break;
    }
    }

    // The content: in its rect (a fill height ends at its bottom) and clipped to it, so what overflows neither shows
    // over the navigation nor takes its clicks. Rendered in the same ID scope in every layout, so its state stays.
    ImGui::SetCursorScreenPos(contentMin);
    {
        layout::Box box;
        box.right = contentMax.x;
        box.bottom = contentMax.y;
        const layout::BoxScope scope{box};
        ImGui::PushClipRect(contentMin, contentMax, true);
        frame.withElementProp("content", [](Frame::Child& content) { content.render(); });
        ImGui::PopClipRect();
    }

    if (shown == Layout::Bar) {
        ImGui::SetCursorScreenPos({p.x, contentMax.y});
        NavigationBar::renderBar(frame, w, barH, m_color.value_or(skin().navigationBarColor()));
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({w, h});
}

NavigationSuite::Layout NavigationSuite::layout() const { return m_layout; }
void NavigationSuite::setLayout(Layout layout) { m_layout = layout; }
const std::optional<SizeClass>& NavigationSuite::drawerFrom() const { return m_drawerFrom; }
void NavigationSuite::setDrawerFrom(std::optional<SizeClass> drawerFrom) { m_drawerFrom = drawerFrom; }
float NavigationSuite::drawerWidth() const { return m_drawerWidth; }
void NavigationSuite::setDrawerWidth(float width) { m_drawerWidth = width; }
const std::optional<Color>& NavigationSuite::color() const { return m_color; }
void NavigationSuite::setColor(std::optional<Color> color) { m_color = color; }
NavigationSuite::Layout NavigationSuite::current() const { return m_current.value_or(Layout::Bar); }

} // namespace imlui
