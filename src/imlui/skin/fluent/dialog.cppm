// Fluent dialog. A modal over backgroundOverlay, neutralBackground1 with a neutralStroke2 border of the stroke width
// (Fluent 2's shadow64 comes with the containers step), the overlay radius, 24dp padding, 320-548dp wide (or `width`),
// the title in titleLarge (WinUI's subtitle style) 12dp above the content; a hero icon (which ContentDialog doesn't
// have) is centered above the title in the accent color. A dialog's buttons are its children (Button elements), so they
// draw through fluent::button.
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
import imlui.ui.layout_box;
import imlui.widgets.common;
import imlui.widgets.dialog;
import imlui.widgets.surface;
import imlui.widgets.text;

export namespace imlui::fluent {

/// Opens/closes a dialog driven by `*open` (md::beginDialog's parameters). Returns true while its content should be
/// rendered; then call endDialog().
bool beginDialog(const Look& look, const char* title, bool* open, float width, std::string_view heroIcon);
void endDialog(const Look& look);

/// ContentDialog's width limits, dp.
inline constexpr float dialogMinWidth = 320.0f, dialogMaxWidth = 548.0f;
/// ContentDialog's padding, dp.
inline constexpr float dialogPadding = 24.0f;
/// The title's style (WinUI's SubtitleTextBlockStyle, 20px semibold, is closest to titleLarge).
inline constexpr TextStyle dialogTitleStyle = TextStyle::TitleLarge;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

bool beginDialog(const Look& look, const char* title, bool* open, float width, std::string_view heroIcon) {
    const Colors& c = look.colors;
    const float stroke = strokeWidth(look);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, c.neutralBackground1.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, c.neutralStroke2.vec4());
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, c.backgroundOverlay.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, overlayRadius(look));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {dp(dialogPadding), dp(dialogPadding)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, stroke);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, stroke);
    const float minW = width > 0 ? width : dp(dialogMinWidth), maxW = width > 0 ? width : dp(dialogMaxWidth);
    // md's modal: opening, placing, and closing on `*open` or Escape (the top-most popup only).
    const bool shown = md::beginModal(title, open, minW, maxW);
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(3);
    if (!shown || md::closeModalOnRequest(open)) return false;
    md::beginDialogContent(title, heroIcon,
                           {.surface = c.neutralBackground1,
                            .minW = minW,
                            .maxW = maxW,
                            .padding = dp(dialogPadding),
                            .titleStyle = dialogTitleStyle,
                            .titleColor = c.neutralForeground1,
                            .heroColor = c.brandBackground,
                            .titleGap = dp(12)});
    return true;
}

void endDialog(const Look&) { md::endDialog(); }

} // namespace imlui::fluent
