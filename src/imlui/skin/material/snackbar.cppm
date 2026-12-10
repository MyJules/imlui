// Material snackbar, on the core's snackbar layout (imlui.widgets.snackbar).
export module imlui.skin.material.snackbar;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.runtime.owned_windows;
import imlui.skin.material.nested_controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.skin.material.common;
import imlui.widgets.snackbar;
import imlui.widgets.surface;

export namespace imlui::md {

/// Draws a snackbar at the bottom of the viewport. `t` in [0, 1] is its show animation. Returns whether the action or
/// the close icon was clicked. A message wider than the bar leaves for it (the bar's width less the padding and the
/// actions) wraps there: the bar grows from 48dp by 20dp a line (68dp for two lines), and the actions stay on the
/// right, centered vertically. The body's lines follow the message's, in the same style (Material 3's snackbar has no
/// title and body); the intent is ignored (it has no intents either).
SnackbarResult snackbar(const SnackbarContent& content, float t);

} // namespace imlui::md

module :private;

namespace imlui::md {

SnackbarResult snackbar(const SnackbarContent& content, float t) {
    SnackbarResult result;
    if (t <= 0.001f) return result;
    const std::string_view message = content.message, body = content.body, action = content.action;
    const bool closeIcon = content.closeIcon;
    const Scheme& s = widgets::scheme();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float ease = 1.0f - (1.0f - t) * (1.0f - t);
    ImGui::SetNextWindowPos(
        {vp->WorkPos.x + vp->WorkSize.x * 0.5f, layout::overlayBottom() - dp(16) + dp(24) * (1 - ease)},
        ImGuiCond_Always, {0.5f, 1.0f});
    // The width comes from the content, not from the window: the message, then the gaps and the actions (`right`;
    // the gaps are explicit, not the theme's ItemSpacing), plus the padding, within 344-672dp (less on a narrow
    // viewport, which wins). A spacer pushes the actions to the right edge.
    const float padX = dp(16);
    const float actionGap = dp(8), closeGap = 0.0f; // the close button's 48 dp target already has its inset
    // The body wraps in the same room: the bar's width comes from the wider of the two.
    const float msgW = std::max(draw::measure(TextStyle::BodyMedium, message).x,
                                body.empty() ? 0.0f : draw::measure(TextStyle::BodyMedium, body).x);
    float right = 0;
    if (!action.empty()) right += actionGap + draw::measure(TextStyle::LabelLarge, action).x + dp(24);
    if (closeIcon) right += closeGap + dp(48);
    const float width = widgets::snackbarWidth(msgW + right + 2.0f * padX, vp->WorkSize.x);
    ImGui::SetNextWindowSize({width, 0.0f}); // 0: the height fits the content
    ImGui::PushStyleColor(ImGuiCol_WindowBg, s.inverseSurface.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ease);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, dp(widgets::shape().extraSmall));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {padX, dp(4)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {dp(8), 0});
    const auto name = widgets::scopedWindowId("snackbar");
    ImGui::Begin(name.data(), nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking);
    windows::note(); // the snackbar's window, the element's
    ImGui::PopStyleVar(5);
    ImGui::PopStyleColor();
    widgets::pushSurface(s.inverseSurface);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    {
        const ImVec2 at = ImGui::GetWindowPos();
        const ImVec2 size = ImGui::GetWindowSize();
        result.bar = {at.x, at.y, size.x, size.y};
    }
    // The window's background fades with the style alpha; its content (explicit colors, which ignore it) with the
    // vertices, below.
    const int from = dl->VtxBuffer.Size;
    // The message wraps in what the bar leaves for it (only when the bar is at its widest): 48dp for one line, 20dp
    // more for each further one (M3: 68dp for two), with 14dp above and below the lines.
    const float msgRoom = std::max(dp(48), width - 2.0f * padX - right);
    std::vector<std::string_view> lines = widgets::snackbarLines(message, msgW > msgRoom ? msgRoom : draw::hugeExtent);
    if (!body.empty())
        std::ranges::copy(widgets::snackbarLines(body, msgW > msgRoom ? msgRoom : draw::hugeExtent),
                          std::back_inserter(lines));
    const float msgBoxW = std::min(msgW, msgRoom);
    const float lineH = dp(20);
    const float h = std::max(dp(48), static_cast<float>(lines.size()) * lineH + 2.0f * dp(14));
    const float lineY = ImGui::GetCursorPosY();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy({msgBoxW, h});
    const float firstCenter = lines.size() == 1 ? h * 0.5f : dp(14) + lineH * 0.5f;
    for (std::size_t i = 0; i < lines.size(); ++i)
        draw::drawTextV(dl, TextStyle::BodyMedium, p.x, p.y + firstCenter + lineH * static_cast<float>(i),
                        s.inverseOnSurface, lines[i]);
    const float spacer = width - 2.0f * padX - msgBoxW - right;
    if (spacer > 0) {
        ImGui::SameLine(0, 0);
        ImGui::Dummy({spacer, 1});
    }
    if (!action.empty()) {
        ImGui::SameLine(0, actionGap);
        ImGui::SetCursorPosY(lineY + (h - dp(40)) * 0.5f);
        // Text button in inversePrimary. An invisible button draws no label, so its ID needn't carry the action.
        ImVec2 bp = ImGui::GetCursorScreenPos();
        float bw = draw::measure(TextStyle::LabelLarge, action).x + dp(24);
        result.acted = widgets::navButton("###snack_action", {bw, dp(40)});
        result.action = {bp.x, bp.y, bw, dp(40)};
        const Interaction in = lastItemInteraction();
        if (in.focused) focusRing(dl, bp, {bp.x + bw, bp.y + dp(40)}, dp(20));
        drawStateLayer(dl, {bp, {bp.x + bw, bp.y + dp(40)}, dp(20)}, s.inversePrimary, in);
        draw::drawTextV(dl, TextStyle::LabelLarge, bp.x + dp(12), bp.y + dp(20), s.inversePrimary, action);
    }
    if (closeIcon) {
        ImGui::SameLine(0, closeGap);
        ImGui::SetCursorPosY(lineY + (h - dp(48)) * 0.5f);
        // The skin's icon button (NestedControls): a skin overriding iconButton() restyles it.
        result.closed = NestedControls::current().iconButton("##snack_close", "close", IconButtonVariant::Standard,
                                                             false, false, s.inverseOnSurface);
        const ImVec2 min = ImGui::GetItemRectMin(), size = ImGui::GetItemRectSize();
        result.close = {min.x, min.y, size.x, size.y};
    }
    draw::fadeVertices(dl, from, ease);
    widgets::popSurface();
    ImGui::End();
    return result;
}

} // namespace imlui::md
