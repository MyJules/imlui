// A layer over a scrolling view's content, for what shows that it scrolls (the overlay thumb, the pull-to-refresh
// indicator).
//
// It must be above the content's own child windows (a Card, a Box that clips, a nested view), which ImGui draws after
// the view's draw list, and below every other window (a Dialog, a Menu, a tooltip, a popup over the view). The view's
// draw list is under the first, the viewport's foreground list over the second. So it is a child window of the view,
// begun after the content (ImGui draws a window's child windows in the order they began), as large as the part of the
// view in sight, without input, background or layout: the view's cursor, content size and last item are as they were.
export module imlui.ui.view_overlay;

import std;

import imgui;
import imlui.runtime.owned_windows;

export namespace imlui {

/// For its lifetime, a draw list over the current window's content and under the windows above it (see above),
/// clipped to the part of the window in sight. Make it inside the window, after its content. Several in one frame
/// draw into the same child window.
class ViewOverlay {
public:
    ViewOverlay();
    ~ViewOverlay();
    ViewOverlay(const ViewOverlay&) = delete;
    ViewOverlay& operator=(const ViewOverlay&) = delete;
    ViewOverlay(ViewOverlay&&) = delete;
    ViewOverlay& operator=(ViewOverlay&&) = delete;

    /// The draw list; null when nothing of the window is in sight.
    [[nodiscard]] ImDrawList* drawList() const { return m_drawList; }

private:
    ImGuiWindow* m_parent = nullptr; ///< the window it is over; null when it didn't begin
    ImDrawList* m_drawList = nullptr;
    // The parent's layout, put back after the child window's item.
    ImVec2 m_cursorPos, m_cursorPosPrevLine, m_cursorMaxPos, m_idealMaxPos, m_currLineSize, m_prevLineSize;
    float m_currLineTextBaseOffset = 0.0f, m_prevLineTextBaseOffset = 0.0f;
    bool m_isSameLine = false, m_isSetPos = false;
    std::remove_cvref_t<decltype(ImGuiContext::LastItemData)> m_lastItem{}; // ImGuiLastItemData
};

} // namespace imlui

module :private;

namespace imlui {

ViewOverlay::ViewOverlay() {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return;
    ImRect clip = window->InnerClipRect;
    clip.ClipWithFull(window->ClipRect);
    if (clip.GetWidth() <= 0.0f || clip.GetHeight() <= 0.0f) return;
    m_parent = window;
    const auto& dc = window->DC;
    m_cursorPos = dc.CursorPos;
    m_cursorPosPrevLine = dc.CursorPosPrevLine;
    m_cursorMaxPos = dc.CursorMaxPos;
    m_idealMaxPos = dc.IdealMaxPos;
    m_currLineSize = dc.CurrLineSize;
    m_prevLineSize = dc.PrevLineSize;
    m_currLineTextBaseOffset = dc.CurrLineTextBaseOffset;
    m_prevLineTextBaseOffset = dc.PrevLineTextBaseOffset;
    m_isSameLine = dc.IsSameLine;
    m_isSetPos = dc.IsSetPos;
    m_lastItem = ImGui::GetCurrentContext()->LastItemData;

    ImGui::SetCursorScreenPos(clip.Min);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoDecoration |
                                       ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing;
    const bool shown = ImGui::BeginChild("##viewOverlay", clip.GetSize(), ImGuiChildFlags_None, flags);
    ImGui::PopStyleVar(2);
    windows::note(); // its window: deleted with the element's (and with the view's window, its parent)
    if (!shown) return;
    m_drawList = ImGui::GetWindowDrawList();
    m_drawList->PushClipRect(clip.Min, clip.Max, false);
}

ViewOverlay::~ViewOverlay() {
    if (!m_parent) return;
    if (m_drawList) m_drawList->PopClipRect();
    ImGui::EndChild();
    auto& dc = m_parent->DC;
    dc.CursorPos = m_cursorPos;
    dc.CursorPosPrevLine = m_cursorPosPrevLine;
    dc.CursorMaxPos = m_cursorMaxPos;
    dc.IdealMaxPos = m_idealMaxPos;
    dc.CurrLineSize = m_currLineSize;
    dc.PrevLineSize = m_prevLineSize;
    dc.CurrLineTextBaseOffset = m_currLineTextBaseOffset;
    dc.PrevLineTextBaseOffset = m_prevLineTextBaseOffset;
    dc.IsSameLine = m_isSameLine;
    dc.IsSetPos = m_isSetPos;
    ImGui::GetCurrentContext()->LastItemData = m_lastItem;
}

} // namespace imlui
