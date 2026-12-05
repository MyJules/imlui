// The safe area: the part of the app window that no system bar (a phone's status bar, its navigation or gesture bar)
// or display cutout covers. The platform reports it (platform::Window::safeArea(): SDL_GetWindowSafeArea); the Engine
// hands it over before each frame (setPlatformSafeArea), and applySafeArea() insets ImGui's main viewport's work rect
// by it right after ImGui::NewFrame(). Everything that places itself in the work rect (ApplicationWindow's content,
// dialogs, menus, flyouts, tooltips, snackbars, drawers) so keeps out of the bars, while the viewport's main rect (Pos,
// Size) stays the whole window for backgrounds that go edge to edge. On a desktop the safe area is the whole window:
// the insets are 0 and the work rect is what it always was.
//
// Tests and previews set insets without a device (injectSafeArea, in dp; Lua: native.injectSafeArea).
//
// The on-screen keyboard (imlui.input.keyboard) takes the bottom of the work rect too while it is up: the bottom inset
// is the larger of the safe area's and the keyboard's height (which reaches from the window's bottom edge, over the
// navigation bar), so the content lays out above the keyboard, as Android's adjustResize would have it.
// safeAreaInsets() leaves the keyboard's part out: it is the system bars' and the cutout's; keyboardOverlap() is that
// part, how far the keyboard reaches above the safe area's bottom. A bottom bar (NavigationBar, a NavigationSuite's
// bar) shows only what the keyboard leaves of it by that, so the keyboard slides over it, as over a Compose Scaffold's
// bottom bar, rather than pushing it up. Main thread only, like ImGui.
export module imlui.runtime.safe_area;

import std;

import imgui;
import imlui.input.keyboard;
import imlui.theme.dpi;

export namespace imlui {

/// Insets from the window's edges: screen coordinates (ImGui's units) or dp, as each function says.
struct SafeInsets {
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    float left = 0.0f;

    [[nodiscard]] constexpr bool empty() const {
        return top <= 0.0f && right <= 0.0f && bottom <= 0.0f && left <= 0.0f;
    }
    friend constexpr bool operator==(const SafeInsets&, const SafeInsets&) = default;
};

/// The platform's insets for the next frames, in screen coordinates (the Engine, from platform::Window::safeArea()).
void setPlatformSafeArea(SafeInsets insets);
/// Replaces the platform's insets with `dp` (times dpiScale() at each frame) until called with nullopt: UI tests and
/// previews of a phone's layout on a desktop.
void injectSafeArea(std::optional<SafeInsets> dp);
/// What injectSafeArea() set, in dp; nullopt while the platform's insets apply.
[[nodiscard]] std::optional<SafeInsets> injectedSafeArea();
/// Call right after ImGui::NewFrame() and keyboard::beginFrame(): insets the main viewport's work rect by the safe area
/// (the injected insets, else the platform's), each pair of opposite insets shrunk to fit when the window is smaller
/// than they are, and at the bottom by the on-screen keyboard where it reaches higher. Nothing while they are 0.
void applySafeArea();
/// The current frame's safe-area insets of the main viewport, in screen coordinates: how far its work rect is inside
/// its main rect on each side, without the on-screen keyboard's part. 0 without an ImGui context.
[[nodiscard]] SafeInsets safeAreaInsets();
/// How far the on-screen keyboard reaches above the safe area's bottom edge this frame, in screen coordinates: the
/// part of the work rect's bottom inset that is the keyboard's (0 while it is down, floats, or stays below the system
/// bars' inset; 0 without an ImGui context). A bottom bar is covered by that much.
[[nodiscard]] float keyboardOverlap();

} // namespace imlui

module :private;

namespace imlui {

namespace {

SafeInsets platformInsets;
std::optional<SafeInsets> injected;
/// How much of this frame's bottom work inset is the on-screen keyboard's (beyond the safe area's), and the frame.
float keyboardPart = 0.0f;
int keyboardPartFrame = -1;
const ImGuiContext* keyboardPartIn = nullptr;

/// `a` and `b`, opposite insets, scaled down together to fit in `extent` (a window smaller than its bars).
void fit(float& a, float& b, float extent) {
    a = std::max(a, 0.0f);
    b = std::max(b, 0.0f);
    if (a + b > extent && a + b > 0.0f) {
        const float k = std::max(extent, 0.0f) / (a + b);
        a *= k;
        b *= k;
    }
}

} // namespace

void setPlatformSafeArea(SafeInsets insets) { platformInsets = insets; }

void injectSafeArea(std::optional<SafeInsets> dp) { injected = dp; }

std::optional<SafeInsets> injectedSafeArea() { return injected; }

void applySafeArea() {
    if (!ImGui::GetCurrentContext()) return;
    SafeInsets in = platformInsets;
    if (injected) {
        const float s = dpiScale();
        in = {injected->top * s, injected->right * s, injected->bottom * s, injected->left * s};
    }
    keyboardPart = 0.0f;
    keyboardPartFrame = ImGui::GetFrameCount();
    keyboardPartIn = ImGui::GetCurrentContext();
    const float keyboardInset = keyboard::inset();
    if (in.empty() && keyboardInset <= 0.0f) return;
    auto* vp = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport());
    // On top of what ImGui locked for this frame (a main menu bar's space, from the last frame).
    const float w = vp->Size.x - vp->WorkInsetMin.x - vp->WorkInsetMax.x;
    const float h = vp->Size.y - vp->WorkInsetMin.y - vp->WorkInsetMax.y;
    fit(in.left, in.right, w);
    fit(in.top, in.bottom, h);
    // The keyboard covers the bottom from the window's edge up, the navigation bar's inset included: the larger one
    // counts, and never more than the height the top inset leaves.
    if (keyboardInset > in.bottom) {
        const float bottom = std::min(keyboardInset, std::max(h - in.top, in.bottom));
        keyboardPart = std::round(bottom) - std::round(in.bottom);
        in.bottom = bottom;
    }
    vp->WorkInsetMin.x += std::round(in.left);
    vp->WorkInsetMin.y += std::round(in.top);
    vp->WorkInsetMax.x += std::round(in.right);
    vp->WorkInsetMax.y += std::round(in.bottom);
    vp->UpdateWorkRect();
}

float keyboardOverlap() {
    if (!ImGui::GetCurrentContext()) return 0.0f;
    return keyboardPartIn == ImGui::GetCurrentContext() && keyboardPartFrame == ImGui::GetFrameCount() ? keyboardPart
                                                                                                         : 0.0f;
}

SafeInsets safeAreaInsets() {
    if (!ImGui::GetCurrentContext()) return {};
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float keyboard = keyboardOverlap();
    return {vp->WorkPos.y - vp->Pos.y, (vp->Pos.x + vp->Size.x) - (vp->WorkPos.x + vp->WorkSize.x),
            (vp->Pos.y + vp->Size.y) - (vp->WorkPos.y + vp->WorkSize.y) - keyboard, vp->WorkPos.x - vp->Pos.x};
}

} // namespace imlui
