// Draw transforms: an element's common visual props (`opacity`, `offsetX`/`offsetY`, `scale`), applied to what it
// drew, after it drew it. The renderer marks the current window's draw list before an element renders (mark()) and
// rewrites what was added since (transform()): the vertices' alpha for the opacity, their positions for the offset and
// the scale. Its layout is not involved: the element keeps its slot, its item rect and its size in the layout cache;
// only the pixels move.
//
// Why the vertices and not ImGui's style Alpha: the widgets draw with explicit colors (md::col, the skins, a Canvas's
// painter, Image's tint), converted without the style's Alpha (their disabled colors are explicit too), so a pushed
// Alpha would fade only what ImGui's own widgets draw. Every pixel reaches the GPU as a vertex color, so scaling the
// alpha of the vertices is right for all of them, text and images included, and nested opacities multiply (an inner
// element's vertices are scaled again by its parent's). Overlapping shapes inside a faded element show through each
// other (it isn't drawn to a layer first, like CSS's group opacity).
//
// Child windows (a Card, a ScrollView, a Box's later layers) keep their own draw lists: the windows begun as children
// of the current one while the element rendered (and theirs) are transformed whole. Popups, menus, tooltips and other
// top-level windows (a Dialog, a Window) are not.
//
// Clip rects: a moved element's draw commands start a command of their own (mark()), so its clip rects (its own, a
// TextField's or a Table's) move and scale with it; each is then cut to the clip rect in force where it began (its
// parent's), so a moved element is still clipped by its parent, at its new place.
export module imlui.ui.draw_transform;

import std;

import imgui;

export namespace imlui::draw {

/// Where an element's drawing begins in the current window: what was added to its draw list and its child windows
/// after it is the element's.
struct DrawMark {
    ImGuiWindow* window = nullptr; ///< null: nothing marked, transform() does nothing
    int vertices = 0;              ///< the draw list's VtxBuffer.Size
    int commands = 0;              ///< the first of its draw commands that is the element's
    int children = 0;              ///< the window's DC.ChildWindows.Size
    ImVec4 clip{};                 ///< the clip rect in force
};

/// What transform() does to the drawing, in screen pixels.
struct DrawTransform {
    float opacity = 1.0f; ///< multiplies every vertex's alpha (0..1)
    ImVec2 offset{};      ///< added to every position, after the scale
    ImVec2 scale{1.0f, 1.0f};
    ImVec2 center{}; ///< the point the scale keeps in place
};

/// Marks the current window's draw list before an element draws. `moves`: its drawing will be moved or scaled, so its
/// first draw command starts here, apart from what was drawn before it (its clip rects are then moved with it).
[[nodiscard]] DrawMark mark(bool moves);

/// Applies `t` to everything drawn since `m` in the same window: the vertices added to its draw list, and the whole
/// draw lists of the child windows begun in it since (with their own child windows). Called once per mark, before
/// anything else is drawn in that window.
void transform(const DrawMark& m, const DrawTransform& t);

} // namespace imlui::draw

module :private;

namespace imlui::draw {

namespace {

bool moves(const DrawTransform& t) {
    return t.offset.x != 0.0f || t.offset.y != 0.0f || t.scale.x != 1.0f || t.scale.y != 1.0f;
}

ImVec2 place(ImVec2 p, const DrawTransform& t) {
    return {t.center.x + (p.x - t.center.x) * t.scale.x + t.offset.x,
            t.center.y + (p.y - t.center.y) * t.scale.y + t.offset.y};
}

/// A clip rect moved and scaled like the drawing (a negative scale flips it), then cut to `bound`.
ImVec4 placeClip(ImVec4 r, const DrawTransform& t, ImVec4 bound) {
    const ImVec2 a = place({r.x, r.y}, t);
    const ImVec2 b = place({r.z, r.w}, t);
    ImVec4 c{std::max(std::min(a.x, b.x), bound.x), std::max(std::min(a.y, b.y), bound.y),
             std::min(std::max(a.x, b.x), bound.z), std::min(std::max(a.y, b.y), bound.w)};
    c.z = std::max(c.z, c.x); // cut away entirely: empty, not inverted
    c.w = std::max(c.w, c.y);
    return c;
}

/// The vertices from `vertex` on and the commands from `command` on, of `list`.
void transformList(ImDrawList& list, int vertex, int command, const DrawTransform& t, bool move, ImVec4 bound) {
    constexpr ImU32 alphaMask = ImU32{0xFF} << imgui::colAlphaShift;
    const bool fade = t.opacity != 1.0f;
    for (int i = vertex; i < list.VtxBuffer.Size; ++i) {
        ImDrawVert& v = list.VtxBuffer.Data[i];
        if (move) v.pos = place(v.pos, t);
        if (fade) {
            const auto alpha = static_cast<float>((v.col & alphaMask) >> imgui::colAlphaShift);
            const auto faded = static_cast<ImU32>(alpha * t.opacity + 0.5f);
            v.col = (v.col & ~alphaMask) | (faded << imgui::colAlphaShift);
        }
    }
    if (!move) return;
    for (int i = command; i < list.CmdBuffer.Size; ++i)
        list.CmdBuffer.Data[i].ClipRect = placeClip(list.CmdBuffer.Data[i].ClipRect, t, bound);
}

/// The child windows of `window` from `from` on, whole, with theirs. Popups and tooltips that are children of a window
/// (a combo box's list, a menu) are left: they are placed as windows of their own.
void transformChildren(const ImGuiWindow& window, int from, const DrawTransform& t, bool move, ImVec4 bound) {
    for (int i = from; i < window.DC.ChildWindows.Size; ++i) {
        const ImGuiWindow* child = window.DC.ChildWindows.Data[i];
        if (!(child->Flags & ImGuiWindowFlags_ChildWindow) ||
            (child->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip)))
            continue;
        transformList(*child->DrawList, 0, 0, t, move, bound);
        transformChildren(*child, 0, t, move, bound);
    }
}

} // namespace

DrawMark mark(bool moves) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    ImDrawList* list = window->DrawList;
    // The command the element's first vertices go into must be its own, so its clip rect can move without moving that
    // of what was drawn before (ImGui appends to the last command while the clip rect and texture stay the same).
    if (moves && list->CmdBuffer.Size > 0 && list->CmdBuffer.back().ElemCount != 0) list->AddDrawCmd();
    // Moved, the last command (empty) is the element's first; else only the vertices are rewritten.
    const int commands = moves ? std::max(list->CmdBuffer.Size - 1, 0) : list->CmdBuffer.Size;
    return {window, list->VtxBuffer.Size, commands, window->DC.ChildWindows.Size, list->_CmdHeader.ClipRect};
}

void transform(const DrawMark& m, const DrawTransform& t) {
    if (!m.window) return;
    // A transform that would put a vertex at infinity (a huge scale times a huge scaleX) moves nothing.
    const bool move = moves(t) && std::isfinite(t.offset.x) && std::isfinite(t.offset.y) && std::isfinite(t.scale.x) &&
                      std::isfinite(t.scale.y);
    if (!move && t.opacity == 1.0f) return;
    ImDrawList& list = *m.window->DrawList;
    transformList(list, m.vertices, m.commands, t, move, m.clip);
    transformChildren(*m.window, m.children, t, move, m.clip);
    if (!move || list.CmdBuffer.Size == 0) return;
    // ImGui appends what is drawn next to the last command, taking its clip rect to be the current one: a moved one
    // must not take it.
    ImDrawCmd& last = list.CmdBuffer.back();
    if (last.ElemCount != 0)
        list.AddDrawCmd();
    else
        last.ClipRect = list._CmdHeader.ClipRect;
}

} // namespace imlui::draw
