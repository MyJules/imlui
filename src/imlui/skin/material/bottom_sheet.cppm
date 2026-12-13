// Material modal bottom sheet, on the core's sheet behaviour (imlui.widgets.bottom_sheet).
export module imlui.skin.material.bottom_sheet;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.diag.cache_registry;
import imlui.runtime.animation;
import imlui.runtime.back_press;
import imlui.runtime.frame_request;
import imlui.runtime.owned_windows;
import imlui.runtime.touch_scroll;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.widgets.bottom_sheet;
import imlui.skin.material.common;
import imlui.widgets.navigation_drawer;
import imlui.widgets.surface;

export namespace imlui::md {

/// Modal bottom sheet driven by `*open`: a 32% scrim over the main viewport, a surfaceContainerLow sheet with
/// extraLarge top corners at elevation 1 and Material's drag handle (onSurfaceVariant at 40%), sliding up. Clicking the
/// scrim, Escape, Back or dragging it down sets `*open` to false; the sheet then slides out. Returns true while its
/// contents should be rendered (a scrolling region); then call endBottomSheet().
bool beginBottomSheet(const char* id, bool* open, const BottomSheetOptions& o = {});

} // namespace imlui::md

module :private;

namespace imlui::md {

bool beginBottomSheet(const char* id, bool* open, const BottomSheetOptions& o) {
    const Scheme& s = widgets::scheme();
    const std::optional<widgets::BottomSheetFrame> f = widgets::beginBottomSheetWindow(id, open, o);
    if (!f) return false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw::fillRoundRect(dl, f->viewportMin, f->viewportMax, 0.0f, s.scrim.withAlpha(0.32f * f->t));
    const float radius = dp(widgets::shape().extraLarge);
    draw::drawShadow(dl, f->sheetMin, f->sheetMax, radius, 1.0f);
    draw::fillRoundRect(dl, f->sheetMin, f->sheetMax, radius, s.surfaceContainerLow, ImDrawFlags_RoundTop);
    if (const float outline = surfaceOutline(); outline > 0.0f)
        draw::strokeRoundRect(dl, f->sheetMin, f->sheetMax, radius, s.outline, outline, ImDrawFlags_RoundTop);
    if (o.dragHandle)
        draw::fillRoundRect(dl, {f->handleCenter.x - dp(16), f->handleCenter.y - dp(2)},
                            {f->handleCenter.x + dp(16), f->handleCenter.y + dp(2)}, dp(2),
                            s.onSurfaceVariant.withAlpha(0.4f));
    widgets::beginBottomSheetContent(*f, o, s.surfaceContainerLow);
    return true;
}

} // namespace imlui::md
