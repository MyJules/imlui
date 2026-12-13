// Material modal navigation drawer, on the core's drawer behaviour (imlui.widgets.navigation_drawer).
export module imlui.skin.material.navigation_drawer;

import std;

import imgui;
import imlui.color;
import imlui.runtime.animation;
import imlui.runtime.back_press;
import imlui.runtime.owned_windows;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.skin.material.common;
import imlui.widgets.navigation_drawer;
import imlui.widgets.surface;

export namespace imlui::md {

/// Modal navigation drawer driven by `*open`. It covers the main viewport with a 32% scrim and slides a
/// surfaceContainerLow sheet, `width` dp wide (at most 80% of the viewport), in from the left. Clicking the scrim
/// or pressing Escape or Back sets `*open` to false; the sheet then slides out. Returns true while the sheet's
/// contents should be rendered (a scrolling region with 12dp padding); then call endModalDrawer().
bool beginModalDrawer(const char* id, bool* open, float width = 360.0f);

} // namespace imlui::md

module :private;

namespace imlui::md {

bool beginModalDrawer(const char* id, bool* open, float width) {
    const Scheme& s = widgets::scheme();
    const std::optional<widgets::ModalDrawerFrame> f = widgets::beginModalDrawerWindow(id, open, width);
    if (!f) return false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw::fillRoundRect(dl, f->viewportMin, f->viewportMax, 0.0f, s.scrim.withAlpha(0.32f * f->t));
    const float radius = dp(widgets::shape().large);
    draw::drawShadow(dl, f->sheetMin, f->sheetMax, radius, f->t);
    draw::fillRoundRect(dl, f->sheetMin, f->sheetMax, radius, s.surfaceContainerLow, ImDrawFlags_RoundRight);
    if (const float outline = surfaceOutline(); outline > 0.0f)
        draw::strokeRoundRect(dl, f->sheetMin, f->sheetMax, radius, s.outline, outline, ImDrawFlags_RoundRight);
    widgets::beginModalDrawerSheet(*f, dp(12), s.surfaceContainerLow);
    return true;
}

} // namespace imlui::md
