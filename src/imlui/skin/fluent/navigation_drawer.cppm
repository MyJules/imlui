// Fluent modal navigation drawer: Fluent 2's NavDrawer as an OverlayDrawer, for Skin::beginModalDrawer/endModalDrawer.
//
// Over the main viewport, the backdrop (backgroundOverlay) dims the app; the pane, NavDrawer's neutralBackground4 with
// OverlayDrawer's `shadow64` and square corners (a drawer has no radius, and its transparent border no visible edge),
// slides in from the left. Its content is a scrolling region without padding of its own: the navigation items carry
// NavDrawerBody's (their highlights 10dp from the pane's left edge, 4dp from its right). It moves as v9's
// OverlayDrawerMotion (size small): in over durationGentle (250ms) along curveDecelerateMid, out along
// curveAccelerateMin, the pane (its shadow and content) fading with the slide, the backdrop with it. The behavior is
// md's: the same window and IDs, the backdrop click and Escape (unless a popup over the drawer takes it) setting
// `*open` to false, the surface stack.
export module imlui.skin.fluent.navigation_drawer;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.runtime.draw_transform;
import imlui.widgets.common;
import imlui.widgets.navigation_drawer;
import imlui.widgets.surface;

export namespace imlui::fluent {

/// Begins the overlay pane (Skin::beginModalDrawer's parameters); returns true while its contents should be rendered,
/// then call endModalDrawer().
bool beginModalDrawer(const Look& look, const char* id, bool* open, float width);
void endModalDrawer();

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

/// The open drawer's fade, from beginModalDrawer() to endModalDrawer() (one drawer renders at a time).
struct DrawerFade {
    draw::DrawMark mark;
    float opacity = 1.0f;
};
DrawerFade drawerFade; // main thread only

} // namespace

bool beginModalDrawer(const Look& look, const char* id, bool* open, float width) {
    const Colors& c = look.colors;
    // md's window, scrim click and Escape; v9's slide.
    const widgets::DrawerMotion slide{.enterSeconds = motion::durationGentle,
                                      .enterCurve = motion::curveDecelerateMid,
                                      .exitSeconds = motion::durationGentle,
                                      .exitCurve = motion::curveAccelerateMin};
    const std::optional<widgets::ModalDrawerFrame> f = widgets::beginModalDrawerWindow(id, open, width, &slide);
    if (!f) return false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw::fillRoundRect(dl, f->viewportMin, f->viewportMax, 0.0f,
                        c.backgroundOverlay.withAlpha(c.backgroundOverlay.a * f->t));
    // The pane, its shadow and its content fade with the slide (endModalDrawer() applies it).
    drawerFade = {.mark = draw::mark(0, false, nullptr), .opacity = f->t};
    const ImVec2 a = f->sheetMin, b = f->sheetMax;
    drawShadow(dl, a, b, 0.0f, c.shadow64);
    draw::fillRoundRect(dl, a, b, 0.0f, c.neutralBackground4);
    draw::strokeRoundRect(dl, a, b, 0.0f, c.transparentStroke, surfaceOutline(look));
    widgets::beginModalDrawerSheet(*f, 0.0f, c.neutralBackground4);
    return true;
}

void endModalDrawer() {
    const DrawerFade fade = std::exchange(drawerFade, {});
    // In the sheet's child window still: transform() rewrites the drawer window's list and the sheet's.
    if (fade.mark.window && fade.opacity < 1.0f) draw::transform(fade.mark, {.opacity = fade.opacity});
    widgets::endModalDrawer();
}

} // namespace imlui::fluent
