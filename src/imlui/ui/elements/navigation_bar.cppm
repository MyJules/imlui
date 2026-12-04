// NavigationBar: the Material 3 bottom navigation bar, as a typed element.
export module imlui.ui.elements.navigation_bar;

import std;

import imgui;
import imlui.color;
import imlui.skin;
import imlui.widgets;
import imlui.ui.navigation_scope;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

export namespace imlui {

/// The Material 3 bottom navigation bar: the skin's height (Skin::navigationBarSize: 80dp); the visible destinations
/// share the width equally. Along the safe area's bottom edge it owns the bottom inset: its background reaches under a
/// phone's gesture or navigation bar (md::bleedIntoSafeArea) and snackbars sit above it (md::reserveBottomEdge).
///
/// Props:   color = unset (surfaceContainer)
/// Raw:     width
class NavigationBar final : public Element {
public:
    static void declare(TypeBuilder<NavigationBar>& type);

    void render(Frame& frame) override;
    /// Its width (a fill of `maxWidth` unless set) and the skin's height (taller only for a taller destination). None
    /// while a destination has no intrinsic size.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    /// The container color; unset: surfaceContainer.
    [[nodiscard]] const std::optional<Color>& color() const;
    void setColor(std::optional<Color> color);

    /// Renders `frame`'s children as the destinations of a bar `width` wide at the cursor, on `color`: the bar's own
    /// render, and a NavigationSuite's in its bar layout (its children are the destinations too).
    static void renderBar(Frame& frame, float width, Color color);

private:
    std::optional<Color> m_color;
};

} // namespace imlui

module :private;

namespace imlui {

void NavigationBar::declare(TypeBuilder<NavigationBar>& type) {
    type.doc("The Material 3 bottom navigation bar, for compact windows. Its visible children are "
             "`NavigationItem`s (directly or from a `Repeater`), which share the width equally.\n"
             "Natural size: the available width (unless `width` is set), 80dp high (the skin's).\n"
             "Along the bottom edge of the safe area (a phone's gesture or navigation bar below it), its background "
             "goes on under the system bar, edge to edge, while its destinations stay above it, and snackbars sit "
             "above the bar instead of over it.")
        .fillsWidth(); // an unset width fills
    type.property("color", &NavigationBar::color, &NavigationBar::setColor)
        .doc("The container color; unset: `surfaceContainer`.");
}

void NavigationBar::render(Frame& frame) {
    renderBar(frame, frame.resolvedWidth(), m_color.value_or(skin().navigationBarColor()));
}

void NavigationBar::renderBar(Frame& frame, float width, Color color) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = width;
    const float h = skin().navigationBarSize(w).y;
    const Color bg = color;
    // Along the safe area's bottom edge (a phone's gesture or navigation bar below), the bar owns that inset: its
    // background goes on under the system bar (and the side insets it touches), its destinations stay above it, and
    // snackbars sit above it (md::overlayBottom).
    const auto [bgMin, bgMax] =
        md::bleedIntoSafeArea(p, {p.x + w, p.y + h}, {.right = true, .bottom = true, .left = true});
    ImDrawList* dl = frame.drawList();
    const bool bleeds = bgMin.x != p.x || bgMax.x != p.x + w || bgMax.y != p.y + h;
    if (bleeds) dl->PushClipRect(bgMin, bgMax, false);
    md::fillRoundRect(dl, bgMin, bgMax, 0.0f, bg);
    if (bleeds) dl->PopClipRect();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    if (ImGui::GetWindowViewport() == vp && p.y + h >= vp->WorkPos.y + vp->WorkSize.y - 1.0f)
        md::reserveBottomEdge(p.y);
    md::pushSurface(bg);
    int count = 0;
    frame.forEachChild([&](Frame::Child& child) { count += child.isVisual() ? 1 : 0; });
    const float cell = count > 0 ? w / static_cast<float>(count) : w;
    {
        const NavigationScope scope{{NavigationScope::Style::Bar, cell}};
        int i = 0;
        frame.forEachChild([&](Frame::Child& child) {
            if (child.isVisual()) ImGui::SetCursorScreenPos({p.x + std::floor(cell * static_cast<float>(i++)), p.y});
            child.render();
        });
    }
    md::popSurface();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({w, h});
}

std::optional<ImVec2> NavigationBar::intrinsicSize(const Frame& frame, float maxWidth) {
    const float w = frame.widthIn(maxWidth);
    int count = 0;
    frame.forEachChild([&](Frame::Child& child) { count += child.isVisual() ? 1 : 0; });
    const float cell = count > 0 ? w / static_cast<float>(count) : w;
    // The destinations, asked in the scope renderBar() renders them in, each where its cell starts.
    const NavigationScope scope{{NavigationScope::Style::Bar, cell}};
    float h = skin().navigationBarSize(w).y;
    bool known = true;
    int i = 0;
    frame.forEachChild([&](Frame::Child& child) {
        if (!child.isVisual() || !known) return;
        const std::optional<ImVec2> size = child.intrinsicSize(w - std::floor(cell * static_cast<float>(i++)));
        known = size.has_value();
        if (known) h = std::max(h, size->y);
    });
    if (!known) return std::nullopt;
    return ImVec2{w, h};
}

const std::optional<Color>& NavigationBar::color() const { return m_color; }
void NavigationBar::setColor(std::optional<Color> color) { m_color = color; }

} // namespace imlui
