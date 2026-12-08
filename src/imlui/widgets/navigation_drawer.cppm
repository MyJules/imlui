// Material modal navigation drawer: a sheet that slides in from the left over a scrim, above the app content.
export module imlui.widgets.navigation_drawer;

import std;

import imgui;
import imlui.runtime.back_press;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.runtime.animation;
import imlui.widgets.common;
import imlui.widgets.surface;

export namespace imlui::md {

/// Modal navigation drawer driven by `*open`. It covers the main viewport with a 32% scrim and slides a
/// surfaceContainerLow sheet, `width` dp wide (at most 80% of the viewport), in from the left. Clicking the scrim
/// or pressing Escape or Back sets `*open` to false; the sheet then slides out. Returns true while the sheet's
/// contents should be rendered (a scrolling region with 12dp padding); then call endModalDrawer().
bool beginModalDrawer(const char* id, bool* open, float width = 360.0f);
void endModalDrawer();

/// How a modal drawer slides: in over `enterSeconds` along `enterCurve`, out over `exitSeconds` along `exitCurve` (a
/// skin's motion). Without one, Material's: an exponential approach, eased out.
struct DrawerMotion {
    float enterSeconds = 0.25f;
    CubicBezier enterCurve{};
    float exitSeconds = 0.25f;
    CubicBezier exitCurve{};
};

/// Where a modal drawer is in its slide, from beginModalDrawerWindow().
struct ModalDrawerFrame {
    float t = 0.0f;                   ///< how far it is open, 0..1 (animated)
    ImVec2 viewportMin, viewportMax;  ///< the main viewport, which the window covers
    ImVec2 sheetMin, sheetMax;        ///< the sheet, slid in from the left by `t` (eased)
    /// The sheet's contents: the sheet less the safe area's insets it covers (a phone's status bar above, its
    /// navigation bar below, a cutout on the left), which its background reaches under. The sheet itself on a desktop.
    ImVec2 contentMin, contentMax;
};
/// beginModalDrawer()'s behaviour, shared with the other skins' drawers: slides the sheet (`width` dp, at most 80% of
/// the viewport) by `*open`, and begins the window over the viewport, focused when it appears. A click on the scrim
/// right of the sheet, or Escape or Back (unless a popup over the drawer takes it), sets `*open` to false, unless it is
/// inert (beginInert: an exiting element). nullopt when it is closed (nothing begun). The caller draws the scrim and the sheet, then calls beginModalDrawerSheet().
[[nodiscard]] std::optional<ModalDrawerFrame> beginModalDrawerWindow(const char* id, bool* open, float width,
                                                                     const DrawerMotion* motion = nullptr);
/// Begins the sheet's scrolling region, `padding` inside it, over `surface` (pushSurface()); endModalDrawer() ends it.
void beginModalDrawerSheet(const ModalDrawerFrame& f, float padding, Color surface);

} // namespace imlui::md

module :private;

namespace imlui::md {

std::optional<ModalDrawerFrame> beginModalDrawerWindow(const char* id, bool* open, float width,
                                                       const DrawerMotion* motion) {
    const ImGuiID key = ImGui::GetID(id);
    ImGuiStorage* st = ImGui::GetStateStorage();
    const ImGuiID shownKey = key + 1;
    windows::noteStorage(shownKey);
    // animate() and tween() request frames while the sheet slides, so on-demand rendering keeps up.
    const float t = motion ? tween(key, *open ? 1.0f : 0.0f, *open ? motion->enterSeconds : motion->exitSeconds,
                                   *open ? motion->enterCurve : motion->exitCurve)
                           : animate(key, *open ? 1.0f : 0.0f, 16.0f);
    if (t <= 0.0f) {
        st->SetBool(shownKey, false);
        return std::nullopt;
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    // The sheet covers the window's height and its left inset (a cutout in landscape), edge to edge; its contents
    // keep to the safe area (contentMin, contentMax).
    const float insetLeft = vp->WorkPos.x - vp->Pos.x;
    const float sheetW = std::min(dp(width), vp->Size.x * 0.8f) + insetLeft;
    // Ease out: fast at first, settling into place (a skin's motion is eased by its curves).
    const float e = motion ? t : 1.0f - (1.0f - t) * (1.0f - t);
    const float x0 = vp->Pos.x - sheetW * (1.0f - e);

    // A top-level window over the whole viewport. The ApplicationWindow never comes to the front, so this one
    // stays above the app content; it takes focus when it appears or opens again (on its way out it
    // may have lost the focus Escape and Back need), which also moves it above other windows.
    if (*open && !st->GetBool(shownKey, false)) ImGui::SetNextWindowFocus();
    st->SetBool(shownKey, *open); // shown and open
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const auto name = scopedWindowId("modalDrawer");
    ImGui::Begin(name.data(), nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoDocking);
    windows::note(); // the drawer's window, the element's
    ImGui::PopStyleVar(3);

    ModalDrawerFrame f;
    f.t = t;
    f.viewportMin = vp->Pos;
    f.viewportMax = {vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y};
    f.sheetMin = {x0, vp->Pos.y};
    f.sheetMax = {x0 + sheetW, f.viewportMax.y};
    f.contentMin = {f.sheetMin.x + insetLeft, vp->WorkPos.y};
    f.contentMax = {f.sheetMax.x, vp->WorkPos.y + vp->WorkSize.y};

    // The scrim right of the sheet closes the drawer when clicked.
    ImGui::SetCursorScreenPos({f.sheetMax.x, vp->Pos.y});
    const ImVec2 scrim{std::max(1.0f, f.viewportMax.x - f.sheetMax.x), std::max(1.0f, vp->Size.y)};
    if (ImGui::InvisibleButton("##scrim", scrim)) *open = false;
    // Escape or Back closes it too, unless a menu or popup opened from the drawer takes the key first (or took it:
    // ImGui's nav closes a menu in NewFrame), or it is inert (an exiting element: the scrim's button is disabled by
    // then). Back is taken last: only when it closes the drawer (back::dismissPressed).
    if (*open && inertDepth() == 0 && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
        !popupOver(ImGuiPopupFlags_AnyPopup) && back::dismissPressed(false))
        *open = false;
    return f;
}

void beginModalDrawerSheet(const ModalDrawerFrame& f, float padding, Color surface) {
    ImGui::SetCursorScreenPos(f.contentMin);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {padding, padding});
    ImGui::BeginChild("##sheet", {f.contentMax.x - f.contentMin.x, f.contentMax.y - f.contentMin.y},
                      ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    pushSurface(surface);
}

bool beginModalDrawer(const char* id, bool* open, float width) {
    const Scheme& s = scheme();
    const std::optional<ModalDrawerFrame> f = beginModalDrawerWindow(id, open, width);
    if (!f) return false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    fillRoundRect(dl, f->viewportMin, f->viewportMax, 0.0f, s.scrim.withAlpha(0.32f * f->t));
    const float radius = dp(shape().large);
    drawShadow(dl, f->sheetMin, f->sheetMax, radius, f->t);
    fillRoundRect(dl, f->sheetMin, f->sheetMax, radius, s.surfaceContainerLow, ImDrawFlags_RoundRight);
    beginModalDrawerSheet(*f, dp(12), s.surfaceContainerLow);
    return true;
}

void endModalDrawer() {
    popSurface();
    ImGui::EndChild();
    notePopupOver(ImGuiPopupFlags_AnyPopup);
    ImGui::End();
}

} // namespace imlui::md
