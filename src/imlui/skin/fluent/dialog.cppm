// Fluent dialog: Fluent 2's Dialog (DialogSurface, DialogTitle, DialogBody). A modal over the backgroundOverlay
// backdrop, neutralBackground1 with no visible border (Fluent's is transparent) and a `shadow64`, the overlay radius
// (borderRadiusXLarge), 24dp padding (SURFACE_PADDING), 320-600dp wide (v9's maxWidth; or `width`), the title in
// titleLarge (Fluent's subtitle1, 20dp Semibold, a 28dp line) 8dp (DIALOG_GAP) above the content; a hero icon (which
// v9's dialog doesn't have) is centered above the title in the accent color. A dialog's buttons are its children
// (Button elements), so they draw through fluent::button; v9's actions row (end-aligned, 8dp apart) is the script's
// Row.
//
// It enters as v9's DialogSurfaceMotion: faded in and scaled up from 0.85 over durationGentle (250ms) along
// curveDecelerateMid; it closes at once (v9 scales it out over durationGentle along curveAccelerateMin).
//
// Everything else is md::beginDialog's: `*open` drives the popup, Escape closes the top-most popup only, the content
// renders in a shrink-to-fit layout box at least as wide as the title, and the dialog pushes its fill as the surface.
export module imlui.skin.fluent.dialog;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.fluent_colors;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.runtime.layout_box;
import imlui.widgets.common;
import imlui.widgets.dialog;
import imlui.widgets.surface;
import imlui.widgets.text;

export namespace imlui::fluent {

/// Opens/closes a dialog driven by `*open` (md::beginDialog's parameters). Returns true while its content should be
/// rendered; then call endDialog().
bool beginDialog(const Look& look, const char* title, bool* open, float width, std::string_view heroIcon);
void endDialog(const Look& look);

/// The dialog's width limits, dp: v9's maxWidth, and a minimum so a short message doesn't make a narrow dialog.
inline constexpr float dialogMinWidth = 320.0f, dialogMaxWidth = 600.0f;
/// The dialog's padding, dp (v9's SURFACE_PADDING).
inline constexpr float dialogPadding = 24.0f;
/// Between the title and the content, dp (v9's DIALOG_GAP), and the title's line height (subtitle1's).
inline constexpr float dialogGap = 8.0f;
inline constexpr float dialogTitleLine = 28.0f;
/// The title's style: titleLarge is Fluent's subtitle1 (20dp Semibold), DialogTitle's.
inline constexpr TextStyle dialogTitleStyle = TextStyle::TitleLarge;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

bool beginDialog(const Look& look, const char* title, bool* open, float width, std::string_view heroIcon) {
    const Colors& c = look.colors;
    ImGui::PushStyleColor(ImGuiCol_PopupBg, c.neutralBackground1.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, c.transparentStroke.vec4());
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, c.backgroundOverlay.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, overlayRadius(look));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {dp(dialogPadding), dp(dialogPadding)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    const float minW = width > 0 ? width : dp(dialogMinWidth), maxW = width > 0 ? width : dp(dialogMaxWidth);
    // md's modal: opening, placing, and closing on `*open` or Escape (the top-most popup only).
    const bool shown = md::beginModal(title, open, minW, maxW);
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(3);
    if (!shown || md::closeModalOnRequest(open)) return false;
    // v9's DialogSurfaceMotion: in from 0.85 of its size, faded, over durationGentle along curveDecelerateMid.
    beginSurfaceMotion({.seconds = motion::durationGentle,
                        .curve = motion::curveDecelerateMid,
                        .offset = {},
                        .scale = motion::dialogOutScale});
    drawWindowShadow(c.shadow64, overlayRadius(look));
    // The header without ImGui's item spacing: the title's 28dp line (subtitle1's: its 20dp text and half the 8dp of
    // leading above and below it), then exactly DIALOG_GAP.
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0.0f});
    const bool titled = !md::visibleLabel(title).empty();
    const float leading = std::max(0.0f, dp(dialogTitleLine) - md::measure(dialogTitleStyle, "Ag").y) * 0.5f;
    if (titled && !hasIcon(heroIcon)) ImGui::Dummy({0.0f, std::round(leading)});
    md::beginDialogContent(title, heroIcon,
                           {.surface = c.neutralBackground1,
                            .minW = minW,
                            .maxW = maxW,
                            .padding = dp(dialogPadding),
                            .titleStyle = dialogTitleStyle,
                            .titleColor = c.neutralForeground1,
                            .heroColor = c.brandBackground,
                            .titleGap = titled ? std::round(leading) + dp(dialogGap) : 0.0f});
    ImGui::PopStyleVar();
    return true;
}

void endDialog(const Look&) {
    endSurfaceMotion();
    md::endDialog();
}

} // namespace imlui::fluent
