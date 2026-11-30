// Fluent modal navigation drawer: Fluent 2's NavDrawer as an OverlayDrawer, for md::beginModalDrawer/endModalDrawer.
//
// Over the main viewport, the backdrop (backgroundOverlay) dims the app; the pane, NavDrawer's neutralBackground4 with
// OverlayDrawer's `shadow64` and square corners (a drawer has no radius, and its transparent border no visible edge),
// slides in from the left. Its content is a scrolling region without padding of its own: the navigation items carry
// NavDrawerBody's (their highlights 10dp from the pane's left edge, 4dp from its right). The behavior is md's: the same
// window and IDs, the same slide, the backdrop click and Escape (unless a popup over the drawer takes it) setting
// `*open` to false, the surface stack.
export module imlui.skin.fluent.navigation_drawer;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.fluent_colors;
import imlui.widgets.common;
import imlui.widgets.navigation_drawer;
import imlui.widgets.surface;

export namespace imlui::fluent {

/// Begins the overlay pane (md::beginModalDrawer's parameters); returns true while its contents should be rendered,
/// then call endModalDrawer().
bool beginModalDrawer(const Look& look, const char* id, bool* open, float width);
void endModalDrawer();

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

bool beginModalDrawer(const Look& look, const char* id, bool* open, float width) {
    const Colors& c = look.colors;
    // md's window, slide, scrim click and Escape.
    const std::optional<md::ModalDrawerFrame> f = md::beginModalDrawerWindow(id, open, width);
    if (!f) return false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    md::fillRoundRect(dl, f->viewportMin, f->viewportMax, 0.0f,
                      c.backgroundOverlay.withAlpha(c.backgroundOverlay.a * f->t));
    const ImVec2 a = f->sheetMin, b = f->sheetMax;
    // The shadow fades in with the slide, as the backdrop does.
    Shadow shadow = c.shadow64;
    shadow.ambient = shadow.ambient.withAlpha(shadow.ambient.a * f->t);
    shadow.key = shadow.key.withAlpha(shadow.key.a * f->t);
    drawShadow(dl, a, b, 0.0f, shadow);
    md::fillRoundRect(dl, a, b, 0.0f, c.neutralBackground4);
    md::beginModalDrawerSheet(*f, 0.0f, c.neutralBackground4);
    return true;
}

void endModalDrawer() { md::endModalDrawer(); }

} // namespace imlui::fluent
