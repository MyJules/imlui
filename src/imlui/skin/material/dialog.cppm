// Material basic dialog, on the core's modal (imlui.widgets.dialog).
export module imlui.skin.material.dialog;

import std;

import imgui;
import imlui.color;
import imlui.runtime.back_press;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.skin.material.common;
import imlui.widgets.dialog;
import imlui.widgets.surface;
import imlui.text.text;

export namespace imlui::md {

/// Opens/closes a Material dialog driven by `*open`. Returns true while the
/// contents should be rendered; then call endDialog().
///
/// The dialog takes its content's width, 280-560dp (or `width`). The content is in a shrink-to-fit layout box
/// (layout::shrinkToFitBox): a fill is as wide as the minimum width or the title, whichever is wider, never the
/// dialog's current width, so the dialog shrinks back when its content does; text wraps at the maximum width.
bool beginDialog(const char* title, bool* open, float width = 0.0f, std::string_view heroIcon = {});

} // namespace imlui::md

module :private;

namespace imlui::md {

bool beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) {
    const Scheme& s = widgets::scheme();
    ImGui::PushStyleColor(ImGuiCol_PopupBg, s.surfaceContainerHigh.vec4());
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, s.scrim.withAlpha(0.32f).vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, overlayRadius());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {dp(24), dp(24)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, surfaceOutline());
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, surfaceOutline());
    const float minW = width > 0 ? width : dp(280), maxW = width > 0 ? width : dp(560);
    const bool shown = widgets::beginModal(title, open, minW, maxW);
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
    if (!shown || widgets::closeModalOnRequest(open)) return false;
    widgets::beginDialogContent(title, heroIcon,
                                {.surface = s.surfaceContainerHigh,
                                 .minW = minW,
                                 .maxW = maxW,
                                 .padding = dp(24),
                                 .titleStyle = TextStyle::HeadlineSmall,
                                 .titleColor = s.onSurface,
                                 .heroColor = s.secondary,
                                 .titleGap = dp(8)});
    return true;
}

} // namespace imlui::md
