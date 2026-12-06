// What every scrolling region does with touch, shared by ScrollView (and ListView through it) and the scrolling
// content of a Dialog: before its child window begins, the touch drag's or fling's move of this frame
// (touch::scrollDelta), added to the scroll the window would take anyway (pendingScroll: a SetScrollY the content made
// last frame) and set as its next scroll; inside the window, the report to imlui.runtime.touch_scroll (scrolled, offer,
// holdActive), the mouse wheel's routing (wheelOver) and the overscroll to draw; and the overscroll's draw transform
// (overscrollTransform: a stretch anchored at the pulled end, or a shift, imlui.runtime.draw_transform).
export module imlui.ui.scroll_region;

import std;

import imgui;
import imlui.controls;
import imlui.runtime.draw_transform;
import imlui.runtime.touch_scroll;

export namespace imlui::scroll_region {

/// The scroll the window `window` (its ImGuiWindow::ID; 0: none yet) takes as it begins on this frame, without a touch
/// delta: where a SetScrollX/Y the content made last frame asked for (a ListView's anchor correction, keyboard
/// navigation scrolling to an item), else where it is; `last` when there is no such window.
[[nodiscard]] ImVec2 pendingScroll(ImGuiID window, ImVec2 last);

/// Before the region's child window begins, on its first render of a frame: the touch drag's or fling's move of the
/// region `view` (its touch ID) this frame, pixels ({0, 0}: none). When it moves, the move is added to the scroll its
/// window (`window`, last frame's ImGuiWindow::ID; `last`: its scroll then) takes anyway, and set as the window's next
/// scroll (ImGui clamps it to the range).
ImVec2 applyTouch(ImGuiID view, ImGuiID window, ImVec2 last);

/// Inside the region's child window, after it began, on its first render of a frame: reports where it is scrolled and
/// how far it scrolls (touch::scrolled), offers it to a touch press over it (`hovered`) along the axes it scrolls
/// (`scrollX`, `scrollY`; `zoomable`, `pullable`: touch::offer's), keeps the active item on it while it owns the touch,
/// and, when `wheel`, makes it the wheel's candidate (touch::wheelOver). Returns how far a touch pulls it past its ends
/// (touch::overscroll).
ImVec2 track(ImGuiID view, bool hovered, bool scrollX, bool scrollY, bool zoomable = false, bool pullable = false,
             bool wheel = true);

/// What a region whose inner rect is `inner` draws its content with while pulled `pulled` past its ends (pixels, per
/// axis: negative past the start): stretched from the end it is pulled at by the pull (the content's edge there stays,
/// the rest grows away from it), or shifted by it.
[[nodiscard]] draw::DrawTransform overscrollTransform(Overscroll effect, ImVec2 pulled, ImRect inner);

} // namespace imlui::scroll_region

module :private;

namespace imlui::scroll_region {

namespace {

/// One axis of the scroll a window takes as it begins on this frame: as ImGui's Begin computes it from the pending
/// target (CalcNextScrollFromScrollTargetAndClamp).
float pendingAxis(float scroll, float target, float ratio, float snapDist, float scrollMax, float size, float deco) {
    if (target >= std::numeric_limits<float>::max()) return scroll; // no target (FLT_MAX)
    if (snapDist > 0.0f) {
        // CalcScrollEdgeSnap: a target near an end goes to the end.
        const float snapMax = scrollMax + size - deco;
        if (target <= snapDist)
            target = target * ratio;
        else if (target >= snapMax - snapDist)
            target = target + (snapMax - target) * ratio;
    }
    return std::clamp(std::round(target - ratio * (size - deco)), 0.0f, std::max(0.0f, scrollMax));
}

} // namespace

ImVec2 pendingScroll(ImGuiID window, ImVec2 last) {
    const auto* w = window != 0
                        ? static_cast<const ImGuiWindow*>(ImGui::GetCurrentContext()->WindowsById.GetVoidPtr(window))
                        : nullptr;
    if (!w) return last;
    return {pendingAxis(w->Scroll.x, w->ScrollTarget.x, w->ScrollTargetCenterRatio.x, w->ScrollTargetEdgeSnapDist.x,
                        w->ScrollMax.x, w->SizeFull.x, w->DecoOuterSizeX1 + w->DecoInnerSizeX1 + w->DecoOuterSizeX2),
            pendingAxis(w->Scroll.y, w->ScrollTarget.y, w->ScrollTargetCenterRatio.y, w->ScrollTargetEdgeSnapDist.y,
                        w->ScrollMax.y, w->SizeFull.y, w->DecoOuterSizeY1 + w->DecoInnerSizeY1 + w->DecoOuterSizeY2)};
}

ImVec2 applyTouch(ImGuiID view, ImGuiID window, ImVec2 last) {
    const ImVec2 wanted = touch::scrollDelta(view);
    if (wanted.x == 0.0f && wanted.y == 0.0f) return wanted;
    // The finger's delta adds to the scroll the window would take anyway, not to last frame's: the content may have
    // moved it since (a ListView keeping its anchor row in place as rows above it are measured), and
    // SetNextWindowScroll replaces that target. It leaves an axis given as negative alone.
    const ImVec2 base = pendingScroll(window, last);
    ImGui::SetNextWindowScroll({wanted.x != 0.0f ? std::max(0.0f, base.x + wanted.x) : -1.0f,
                                wanted.y != 0.0f ? std::max(0.0f, base.y + wanted.y) : -1.0f});
    return wanted;
}

ImVec2 track(ImGuiID view, bool hovered, bool scrollX, bool scrollY, bool zoomable, bool pullable, bool wheel) {
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImVec2 scroll{ImGui::GetScrollX(), ImGui::GetScrollY()};
    const ImVec2 max{ImGui::GetScrollMaxX(), ImGui::GetScrollMaxY()};
    touch::scrolled(view, scroll, max, window->InnerRect.GetSize());
    touch::offer(view, hovered, scrollX, scrollY, zoomable, pullable);
    touch::holdActive(view);
    // The wheel over a row that scrolls only sideways scrolls it sideways (touch::routeWheel).
    if (wheel) touch::wheelOver(window->ID, hovered, scroll, max);
    return touch::overscroll(view);
}

draw::DrawTransform overscrollTransform(Overscroll effect, ImVec2 pulled, ImRect inner) {
    draw::DrawTransform t;
    if (effect == Overscroll::Bounce) {
        t.offset = {-pulled.x, -pulled.y};
        return t;
    }
    const ImVec2 size = inner.GetSize();
    if (pulled.x != 0.0f && size.x > 0.0f) {
        t.scale.x = 1.0f + std::abs(pulled.x) / size.x;
        t.center.x = pulled.x < 0.0f ? inner.Min.x : inner.Max.x;
    }
    if (pulled.y != 0.0f && size.y > 0.0f) {
        t.scale.y = 1.0f + std::abs(pulled.y) / size.y;
        t.center.y = pulled.y < 0.0f ? inner.Min.y : inner.Max.y;
    }
    return t;
}

} // namespace imlui::scroll_region
