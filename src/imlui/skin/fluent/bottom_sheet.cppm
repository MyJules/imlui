// Fluent bottom sheet, for Skin::beginBottomSheet/endBottomSheet. Fluent 2 web has no bottom sheet: this is v9's
// OverlayDrawer at position "bottom", with the grabber of Fluent 2's mobile BottomSheet.
//
// Over the main viewport, the backdrop (backgroundOverlay) dims the app; the pane, neutralBackground1 with `shadow64`
// and the overlay radius (borderRadiusXLarge) on its top corners, slides up from the bottom edge as v9's
// OverlayDrawerMotion: in over durationGentle (250ms) along curveDecelerateMid, out along curveAccelerateMin, the
// backdrop fading with it. The handle is a 32 x 4dp neutralStroke1 pill centered in the top strip. The behavior (the
// height fitting the content, the width limit, the drag, the scrim click, Escape, Back, the safe area and the keyboard)
// is md's.
export module imlui.skin.fluent.bottom_sheet;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.widgets.bottom_sheet;
import imlui.widgets.common;
import imlui.widgets.navigation_drawer;

export namespace imlui::fluent {

/// Begins the bottom pane (Skin::beginBottomSheet's parameters); returns true while its contents should be rendered,
/// then call endBottomSheet().
bool beginBottomSheet(const Look& look, const char* id, bool* open, const BottomSheetOptions& o);
void endBottomSheet();

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

bool beginBottomSheet(const Look& look, const char* id, bool* open, const BottomSheetOptions& o) {
    const Colors& c = look.colors;
    const widgets::DrawerMotion slide{.enterSeconds = motion::durationGentle,
                                      .enterCurve = motion::curveDecelerateMid,
                                      .exitSeconds = motion::durationGentle,
                                      .exitCurve = motion::curveAccelerateMin};
    const std::optional<widgets::BottomSheetFrame> f = widgets::beginBottomSheetWindow(id, open, o, &slide);
    if (!f) return false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw::fillRoundRect(dl, f->viewportMin, f->viewportMax, 0.0f,
                        c.backgroundOverlay.withAlpha(c.backgroundOverlay.a * f->t));
    const float radius = overlayRadius(look);
    drawShadow(dl, f->sheetMin, f->sheetMax, radius, c.shadow64);
    draw::fillRoundRect(dl, f->sheetMin, f->sheetMax, radius, c.neutralBackground1, ImDrawFlags_RoundTop);
    draw::strokeRoundRect(dl, f->sheetMin, f->sheetMax, radius, c.transparentStroke, surfaceOutline(look),
                          ImDrawFlags_RoundTop);
    if (o.dragHandle)
        draw::fillRoundRect(dl, {f->handleCenter.x - dp(16), f->handleCenter.y - dp(2)},
                            {f->handleCenter.x + dp(16), f->handleCenter.y + dp(2)}, dp(2), c.neutralStroke1);
    widgets::beginBottomSheetContent(*f, o, c.neutralBackground1);
    return true;
}

void endBottomSheet() { widgets::endBottomSheet(); }

} // namespace imlui::fluent
