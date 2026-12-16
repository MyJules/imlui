// Culling: the stacks (imlui::renderStack: Column, ScrollView, Card, ...) and Grid (whole rows) skip a child whose
// rect is out of view, and only lay out its size from the layout cache (a Dummy), so positions, the content
// size and the scrollbar stay what they would be. A culled child isn't synced or rendered: its bindings don't run.
//
// What must still render even out of view is "pinned": a child whose render on this frame or the last held the item
// ImGui has active (a TextField being edited, a Slider being dragged), the nav focus, an open popup (a menu, a combo
// box's list), or rendered a non-visual element (a Dialog, a Window, a Snackbar, a Timer: they have no rect in the
// flow). watch() before a child renders and held() after tell; pin() / pinned() remember it per child ID for a
// frame. While a keyboard or gamepad nav move is scoring items, the view is widened by its own height on each side,
// so the item the move lands on (an arrow key, Page Up / Down, Tab) is submitted and ImGui scrolls to it. While an
// element asked to be focused is looked for (focus::searching()), nothing is out of view, except for outOfReach().
//
// Off with ui.setCulling(false) (all of it) or `cull = false` on a container (its own children).
export module imlui.ui.culling;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.runtime.focus_request;
import imlui.theme.dpi;
import imlui.runtime.id_map;
import imlui.diag.cache_registry;

export namespace imlui::cull {

/// Whether containers skip children out of view (ui.setCulling). On by default.
[[nodiscard]] bool enabled();
void setEnabled(bool on);

/// Extra room around the view (dp) before a child counts as out of it.
inline constexpr float margin = 32.0f;

/// Whether the rect `min`..`max` (screen coordinates) is entirely outside the current window's clip rect, widened by
/// `margin` (and by the clip rect's own height while a nav move request scores items).
[[nodiscard]] bool outOfView(ImVec2 min, ImVec2 max);

/// The same for the rows `top`..`bottom` (screen y) at any x: a whole table row.
[[nodiscard]] bool outOfView(float top, float bottom);
/// outOfView(top, bottom) without the focus search: for a view that builds only the items near it (a ListView's
/// delegates), where building them all to look for the one asked for would build a whole model. Such an item has to
/// be brought into view to be focused.
[[nodiscard]] bool outOfReach(float top, float bottom);
/// Whether something that starts at screen y `top` is entirely below the view of the current window, past its clip
/// rect widened like outOfView(): nothing in view is placed after it, and its size only adds to the scroll range (or
/// to nothing, in a window that can't scroll). Only in a window whose height doesn't follow its content: false in an
/// auto-sized window (a Dialog, a popup, a Window with autoResize), a child window that grows to fit (a Card), and a
/// window fitting itself on its first frames, where what is past the clip rect is what it grows to fit.
[[nodiscard]] bool belowView(float top);

/// Starts the next row of the current table (ImGui::TableNextRow) and returns its top (screen y).
float nextTableRow();
/// Makes the current table row `height` tall (from its top) when it would be shorter: a culled row, whose cells
/// aren't entered, ends where it ended when they rendered.
void reserveTableRow(float height);

/// ImGui state taken before a child renders, for held().
struct Watch {
    ImGuiID activeAlive = 0;
    bool navAlive = false;
    int popups = 0;
    std::uint64_t nonVisual = 0;
};
/// The state before a child renders.
[[nodiscard]] Watch watch();
/// Whether the child rendered since `before` held the active item or the nav focus, began an open popup, or rendered
/// a non-visual element: it must not be culled on the next frame.
[[nodiscard]] bool held(const Watch& before);
/// A non-visual element rendered (the Renderer calls it): its ancestors are pinned.
void noteNonVisual();
/// The non-visual element rendering now goes with what holds it (a Shortcut, active only while it renders): takes back
/// its noteNonVisual(), so its ancestors aren't pinned for it and a row out of view that holds it is culled.
void forgoNonVisual();

/// Remembers that the child `id` must not be culled on this frame and the next.
void pin(ImGuiID id);
/// Whether pin(id) was called on this frame or the last.
[[nodiscard]] bool pinned(ImGuiID id);
/// How many pins are remembered (tests: old ones are dropped).
[[nodiscard]] std::size_t pinCount();

} // namespace imlui::cull

module :private;

namespace imlui::cull {

namespace {

bool on = true;
std::uint64_t nonVisualCount = 0;

/// The pins are swept (the old ones dropped) when they have grown to twice as many as the last sweep left (at least
/// this many): a sweep walks them all, so it is amortized over as many new pins, not run on every pin.
constexpr std::size_t minPinSweep = 256;

struct Pins {
    std::uint64_t context = 0;               ///< the key of the ImGui context the pins are of (contextKey())
    IdMap<int> frames;                       ///< child ID -> last frame it was pinned (looked up for every child)
    std::size_t sweepAt = minPinSweep;       ///< frames.size() that makes pin() sweep
};
Pins pins; // main thread only, like all ImGui code

IdMap<int>& pinFrames() {
    const std::uint64_t context = contextKey();
    if (pins.context != context) {
        pins.frames.clear();
        pins.context = context;
        pins.sweepAt = minPinSweep;
    }
    return pins.frames;
}

/// Open popups whose window has begun on this frame.
int activePopups(const ImGuiContext& g) {
    int n = 0;
    for (const ImGuiPopupData& p : g.OpenPopupStack)
        if (p.Window && p.Window->LastFrameActive == g.FrameCount) ++n;
    return n;
}

bool outsideClip(const ImGuiContext& g, const ImGuiWindow& window, ImVec2 min, ImVec2 max) {
    const ImVec2 clipMin = window.ClipRect.Min, clipMax = window.ClipRect.Max;
    float m = dp(margin);
    // A nav move (arrows, Page Up / Down, Tab) picks among the items submitted this frame, and ImGui then scrolls to
    // the one it picked: the items up to a page away must be there.
    if (g.NavMoveScoringItems) m += std::max(0.0f, clipMax.y - clipMin.y);
    return max.y < clipMin.y - m || min.y > clipMax.y + m || max.x < clipMin.x - m || min.x > clipMax.x + m;
}

} // namespace

bool enabled() { return on; }
void setEnabled(bool enable) { on = enable; }

bool outOfView(ImVec2 min, ImVec2 max) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiWindow* window = g.CurrentWindow;
    return window && !focus::searching() && outsideClip(g, *window, min, max);
}

bool belowView(float top) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiWindow* window = g.CurrentWindow;
    if (!window || focus::searching() || (window->Flags & ImGuiWindowFlags_AlwaysAutoResize) != 0 ||
        (window->ChildFlags & ImGuiChildFlags_AutoResizeY) != 0 || window->AutoFitFramesY > 0)
        return false;
    const float clipMin = window->ClipRect.Min.y, clipMax = window->ClipRect.Max.y;
    float m = dp(margin);
    if (g.NavMoveScoringItems) m += std::max(0.0f, clipMax - clipMin);
    return top > clipMax + m;
}

bool outOfView(float top, float bottom) {
    const ImGuiWindow* window = ImGui::GetCurrentContext()->CurrentWindow;
    if (!window) return false;
    const float x = window->ClipRect.Min.x;
    return outOfView({x, top}, {x, bottom});
}

bool outOfReach(float top, float bottom) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiWindow* window = g.CurrentWindow;
    if (!window) return false;
    const float x = window->ClipRect.Min.x;
    return outsideClip(g, *window, {x, top}, {x, bottom});
}

float nextTableRow() {
    ImGui::TableNextRow();
    const ImGuiTable* table = ImGui::GetCurrentContext()->CurrentTable;
    return table ? table->RowPosY1 : ImGui::GetCursorScreenPos().y;
}

void reserveTableRow(float height) {
    // What TableNextRow's row_min_height does, after the fact.
    if (ImGuiTable* table = ImGui::GetCurrentContext()->CurrentTable)
        table->RowPosY2 = std::max(table->RowPosY2, table->RowPosY1 + height);
}

Watch watch() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    return {g.ActiveIdIsAlive, g.NavIdIsAlive, g.OpenPopupStack.Size > 0 ? activePopups(g) : 0, nonVisualCount};
}

bool held(const Watch& before) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (nonVisualCount != before.nonVisual) return true;
    // ImGui marks the active item alive when it is submitted (ItemAdd / KeepAliveID), the nav item likewise.
    if (g.ActiveId != 0 && g.ActiveIdIsAlive == g.ActiveId && before.activeAlive != g.ActiveId) return true;
    if (g.NavId != 0 && g.NavIdIsAlive && !before.navAlive) return true;
    return g.OpenPopupStack.Size > 0 && activePopups(g) > before.popups;
}

void noteNonVisual() { ++nonVisualCount; }

void forgoNonVisual() { --nonVisualCount; }

void pin(ImGuiID id) {
    auto& frames = pinFrames();
    const int frame = ImGui::GetFrameCount();
    if (frames.size() >= pins.sweepAt) {
        frames.eraseIf([&](std::uint64_t, int pinnedAt) { return frame - pinnedAt > 1; });
        pins.sweepAt = std::max(minPinSweep, frames.size() * 2);
    }
    frames[id] = frame;
}

bool pinned(ImGuiID id) {
    auto& frames = pinFrames();
    if (frames.empty()) return false;
    const int* pinnedAt = frames.find(id);
    return pinnedAt && ImGui::GetFrameCount() - *pinnedAt <= 1;
}

std::size_t pinCount() { return pinFrames().size(); }

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredPins =
    diag::registerCache("cull.pins", diag::Bound::swept(minPinSweep), [](const diag::CacheContext&) {
        if (pins.context == 0 || pins.context != contextKey()) return diag::CacheSize{};
        return diag::CacheSize{.entries = pins.frames.size(), .bytes = pins.frames.bytes()};
    });

} // namespace

} // namespace imlui::cull
