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
import imlui.runtime.safe_area;

export namespace imlui {

/// The Material 3 bottom navigation bar: the skin's height (Skin::navigationBarSize: 80dp); the visible destinations
/// share the width equally. Along the safe area's bottom edge it owns the bottom inset: its background reaches under a
/// phone's gesture or navigation bar (layout::bleedIntoSafeArea) and snackbars sit above it
/// (layout::reserveBottomEdge). There the on-screen keyboard slides over it rather than pushing it up: it shows (and
/// lays out as) only its top part, the height the keyboard leaves of it (shownHeight), none once the keyboard is up, so
/// the content above it gets the room only after the bar is covered (Compose's Scaffold, iOS).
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
    /// render, and a NavigationSuite's in its bar layout (its children are the destinations too). `shown`: the height
    /// of it shown (shownHeight), from its top; below the skin's height the rest is under the keyboard: the
    /// destinations are clipped to it and the background stops there.
    static void renderBar(Frame& frame, float width, float shown, Color color);
    /// The height a bottom bar `height` high shows, its bottom edge at `bottom` (screen y; where it ends shown in full
    /// or in part): `height` less keyboardOverlap() (at least 0) when that edge lies along the bottom of the safe area
    /// in the app window (from the work rect's bottom, the keyboard's top while it is up, down to the safe area's
    /// bottom, within a pixel), else `height`. `height` itself while the keyboard is down, and on a desktop.
    [[nodiscard]] static float shownHeight(float height, float bottom);

private:
    std::optional<Color> m_color;
    /// The last render's bar lay along the safe area's bottom (shownHeight): intrinsicSize() leaves out what the
    /// keyboard covers.
    bool m_alongBottom = true;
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
             "above the bar instead of over it. There the on-screen keyboard slides over the bar instead of pushing "
             "it up: the bar shows and takes only the height the keyboard leaves of it (none once it is up), and the "
             "content above it shrinks only after that.")
        .fillsWidth(); // an unset width fills
    type.property("color", &NavigationBar::color, &NavigationBar::setColor)
        .doc("The container color; unset: `surfaceContainer`.");
}

namespace {

/// `bottom` (screen y) lies along the safe area's bottom in the app window: from the work rect's bottom (the on-screen
/// keyboard's top while it is up) down to the safe area's bottom, within a pixel.
bool alongSafeBottom(float bottom) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    if (ImGui::GetWindowViewport() != vp) return false;
    const float workBottom = vp->WorkPos.y + vp->WorkSize.y;
    return bottom >= workBottom - 1.0f && bottom <= workBottom + keyboardOverlap() + 1.0f;
}

} // namespace

void NavigationBar::render(Frame& frame) {
    const float w = frame.resolvedWidth();
    const float full = skin().navigationBarSize(w).y;
    m_alongBottom = alongSafeBottom(ImGui::GetCursorScreenPos().y + full);
    const float shown = m_alongBottom ? std::max(0.0f, full - keyboardOverlap()) : full;
    renderBar(frame, w, shown, m_color.value_or(skin().navigationBarColor()));
}

float NavigationBar::shownHeight(float height, float bottom) {
    return alongSafeBottom(bottom) ? std::max(0.0f, height - keyboardOverlap()) : height;
}

void NavigationBar::renderBar(Frame& frame, float width, float shown, Color color) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = width;
    const float full = skin().navigationBarSize(w).y;
    const float h = std::clamp(shown, 0.0f, full);
    const bool covered = h < full; // its bottom part is under the on-screen keyboard
    const Color bg = color;
    // Along the safe area's bottom edge (a phone's gesture or navigation bar below), the bar owns that inset: its
    // background goes on under the system bar (and the side insets it touches), its destinations stay above it, and
    // snackbars sit above it (layout::overlayBottom). Not down into a keyboard covering it.
    const auto [bgMin, bgMax] =
        layout::bleedIntoSafeArea(p, {p.x + w, p.y + h}, {.right = true, .bottom = !covered, .left = true});
    ImDrawList* dl = frame.drawList();
    const bool bleeds = bgMin.x != p.x || bgMax.x != p.x + w || bgMax.y != p.y + h;
    if (bleeds) dl->PushClipRect(bgMin, bgMax, false);
    if (h > 0.0f) draw::fillRoundRect(dl, bgMin, bgMax, 0.0f, bg);
    if (bleeds) dl->PopClipRect();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    if (ImGui::GetWindowViewport() == vp && p.y + h >= vp->WorkPos.y + vp->WorkSize.y - 1.0f)
        layout::reserveBottomEdge(p.y);
    // The destinations keep their place at the bar's top; what the keyboard covers is clipped (nor takes a click).
    // The bar's size (its group's, what a layout records) is the part shown: the destinations below it don't count.
    if (covered) ImGui::PushClipRect(p, {p.x + w, p.y + h}, true);
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImVec2 maxBefore = window->DC.CursorMaxPos;
    widgets::pushSurface(bg);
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
    widgets::popSurface();
    if (covered) {
        ImGui::PopClipRect();
        window->DC.CursorMaxPos = maxBefore;
    }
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
    // Along the safe area's bottom (where it rendered last), what the on-screen keyboard covers: the bar is placed
    // at the height render() shows of it.
    if (m_alongBottom) h = std::max(0.0f, h - keyboardOverlap());
    return ImVec2{w, h};
}

const std::optional<Color>& NavigationBar::color() const { return m_color; }
void NavigationBar::setColor(std::optional<Color> color) { m_color = color; }

} // namespace imlui
