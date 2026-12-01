// The hit test of a window without the system title bar (ApplicationWindow { titleBar = false }): which part of the
// window a point is, as the OS asks on every pointer move over it (Windows' WM_NCHITTEST, through SDL's
// SDL_SetWindowHitTest): a resize edge, a drag area (the window moves, snaps and maximizes from there, as from a title
// bar) or the app's own. A pure function of what the last rendered frame left (HitAreas), so it is tested without a
// window; no SDL and no ImGui here.
//
// The OS asks from inside the event pump (also from inside its modal move and size loops), where no frame runs: the
// answer can only come from the last frame. That frame knows its drag areas (the rects of the elements with
// `windowDrag = true`), but not where the controls inside them are; it knows whether something took the pointer where
// the pointer was then (an item hovered or held, another window over the area). So a point is a drag point only at that
// probe and only when nothing took it there: anywhere else the answer is Normal, the move reaches the app as a pointer
// move, the next frame probes that point, and the OS's next question there (the press that follows) gets the drag.
export module imlui.platform.window_hit;

import std;

export namespace imlui::platform {

/// What a point of the window is (SDL_HitTestResult's values, without SDL).
enum class WindowHit {
    Normal,    ///< the app's: its pointer events
    Draggable, ///< a drag area: the OS moves the window (a title bar's caption)
    ResizeTopLeft,
    ResizeTop,
    ResizeTopRight,
    ResizeRight,
    ResizeBottomRight,
    ResizeBottom,
    ResizeBottomLeft,
    ResizeLeft,
};

/// A rect in window coordinates: [minX, maxX) x [minY, maxY).
struct HitRect {
    float minX = 0, minY = 0, maxX = 0, maxY = 0;
    [[nodiscard]] constexpr bool contains(float x, float y) const {
        return x >= minX && x < maxX && y >= minY && y < maxY;
    }
};

/// What the last rendered frame left for the hit test, in window coordinates (pixels on Windows, from the top-left of
/// the window's client area).
struct HitAreas {
    std::vector<HitRect> drag; ///< the drag areas: the rects of the elements with `windowDrag = true`
    bool probed = false;       ///< the frame knew where the pointer was
    float probeX = 0, probeY = 0;
    /// Something took the pointer at the probe: an item hovered or held (a control inside the drag area), or a
    /// window over it (a popup, a menu).
    bool probeBlocked = true;
};

/// How far a point may be from the probe and still be the probe's (window coordinates): the OS asks in whole pixels,
/// the frame knew the pointer in fractions.
inline constexpr float probeTolerance = 1.0f;

/// What the point (`x`, `y`) of a window `width` x `height` is (all in window coordinates). Not `maximized`: a band
/// `border` wide along each edge resizes the window (its corners 2 x `border` along each side resize both ways).
/// Then a drag area at the probe that nothing blocked is Draggable; everything else is Normal.
[[nodiscard]] WindowHit windowHitTest(float x, float y, float width, float height, bool maximized, float border,
                                      const HitAreas& areas);

/// Its name, for the logs and the tests ("draggable", "resizeTopLeft", ...).
[[nodiscard]] std::string_view windowHitName(WindowHit hit);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

WindowHit windowHitTest(float x, float y, float width, float height, bool maximized, float border,
                        const HitAreas& areas) {
    if (!maximized && border > 0.0f && width > 0.0f && height > 0.0f) {
        // A corner takes twice the band along each side: a 5px square is hard to hit.
        const float corner = std::min({2.0f * border, width * 0.5f, height * 0.5f});
        const bool left = x < border, right = x >= width - border, top = y < border, bottom = y >= height - border;
        const bool nearLeft = x < corner, nearRight = x >= width - corner;
        const bool nearTop = y < corner, nearBottom = y >= height - corner;
        if ((top && nearLeft) || (left && nearTop)) return WindowHit::ResizeTopLeft;
        if ((top && nearRight) || (right && nearTop)) return WindowHit::ResizeTopRight;
        if ((bottom && nearLeft) || (left && nearBottom)) return WindowHit::ResizeBottomLeft;
        if ((bottom && nearRight) || (right && nearBottom)) return WindowHit::ResizeBottomRight;
        if (top) return WindowHit::ResizeTop;
        if (bottom) return WindowHit::ResizeBottom;
        if (left) return WindowHit::ResizeLeft;
        if (right) return WindowHit::ResizeRight;
    }
    if (!areas.probed || areas.probeBlocked) return WindowHit::Normal;
    if (std::abs(x - areas.probeX) > probeTolerance || std::abs(y - areas.probeY) > probeTolerance)
        return WindowHit::Normal;
    for (const HitRect& r : areas.drag)
        if (r.contains(x, y)) return WindowHit::Draggable;
    return WindowHit::Normal;
}

std::string_view windowHitName(WindowHit hit) {
    switch (hit) {
    case WindowHit::Normal: return "normal";
    case WindowHit::Draggable: return "draggable";
    case WindowHit::ResizeTopLeft: return "resizeTopLeft";
    case WindowHit::ResizeTop: return "resizeTop";
    case WindowHit::ResizeTopRight: return "resizeTopRight";
    case WindowHit::ResizeRight: return "resizeRight";
    case WindowHit::ResizeBottomRight: return "resizeBottomRight";
    case WindowHit::ResizeBottom: return "resizeBottom";
    case WindowHit::ResizeBottomLeft: return "resizeBottomLeft";
    case WindowHit::ResizeLeft: return "resizeLeft";
    }
    return "normal";
}

} // namespace imlui::platform
