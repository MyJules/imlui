// Draw transforms: an element's common visual props (`opacity`, `offsetX`/`offsetY`, `scale`), applied to what it
// drew, after it drew it. The renderer marks the current window's draw list before an element renders (mark()) and
// rewrites what was added since (transform()): the vertices' alpha for the opacity, their positions for the offset and
// the scale. Its layout is not involved: the element keeps its slot, its item rect and its size in the layout cache;
// only the pixels move.
//
// Why the vertices and not ImGui's style Alpha: the widgets draw with explicit colors (widgets::col, the skins, a
// Canvas's painter, Image's tint), converted without the style's Alpha (their disabled colors are explicit too), so a
// pushed Alpha would fade only what ImGui's own widgets draw. Every pixel reaches the GPU as a vertex color, so scaling
// the alpha of the vertices is right for all of them, text and images included, and nested opacities multiply (an inner
// element's vertices are scaled again by its parent's). Overlapping shapes inside a faded element show through each
// other (it isn't drawn to a layer first, like CSS's group opacity).
//
// Child windows (a Card, a ScrollView, a Box's later layers) keep their own draw lists: the windows begun as children
// of the current one while the element rendered (and theirs) are transformed whole. Popups, menus, tooltips and other
// top-level windows (a Dialog, a Window) are not. What is drawn on the viewport's foreground draw list while it renders
// (a Slider's value bubble) is faded and moved with it too.
//
// Clip rects: a moved element's draw commands start a command of their own (mark()), so its clip rects (its own, a
// TextField's or a Table's) move and scale with it; each is then cut to the clip rect in force where it began (its
// parent's; a Box's later layer: the box's), so a moved element is still clipped by its parent, at its new place. That
// first command holds a zero-area triangle, so ImGui can't drop it or merge it into the one before (it does with an
// empty command: a clip rect pushed that matches the previous command's, a table merging its draw channels back), and
// the element's first vertices can't end up under a clip rect that isn't moved. Nor is it ever the only command of a
// table's column channel, so a moved element in a cell keeps its column's clip rect: ImGui merges the channels of a
// single command into one, under one clip rect for them all.
//
// Commands cost a draw call each, so once moved, the commands of an element nothing of which a clip rect cuts join the
// one before them (joinCommands()): many small elements moving are drawn in one call, like ones that stay.
//
// A disabled element's color glyphs (emoji: ImFontGlyph::Colored, imlui.theme.color_font) are faded too
// (fadeColorGlyphs()): ImGui draws one untinted, with the text color's alpha alone, so in a design whose disabled text
// is an opaque gray (Fluent) an emoji would keep its full colors beside it. They are told from the rest by what they
// are: a quad drawn in white from the font atlas, over texels that aren't white (an ordinary glyph's are white, only
// their alpha is the coverage; a color glyph's never are).
//
// ImGui's own clipping (an item outside the clip rect isn't drawn, a font skips the lines outside it) and imlui's
// culling look at the layout, not at where the drawing goes: mark() widens the clip rect while a moved element renders
// to what lands inside its bound once moved (by its size on the last frame), so a shrunk column shows its lower
// children and a text its lower lines. Its commands are cut back to the bound afterwards.
export module imlui.runtime.draw_transform;

import std;

import imgui;

export namespace imlui::draw {

/// Where an element's drawing begins in the current window: what was added to its draw list and its child windows
/// after it is the element's.
struct DrawMark {
    ImGuiWindow* window = nullptr;    ///< null: nothing marked, transform() does nothing
    int vertices = 0;                 ///< the draw list's VtxBuffer.Size
    int commands = 0;                 ///< the first of its draw commands that is the element's
    int indices = 0;                  ///< its IdxBuffer.Size: where the element's indices begin
    int children = 0;                 ///< the window's DC.ChildWindows.Size
    ImVec4 bound{};                   ///< the clip rect its moved clip rects are cut to
    ImDrawList* foreground = nullptr; ///< the viewport's foreground draw list
    int foregroundVertices = 0;       ///< its VtxBuffer.Size
    /// indexTag() of its IdxBuffer.Data, after mark() drew: which draw channel `indices` counts in. The two share a
    /// word: the renderer keeps a mark per nesting level on the native stack, which a deep tree runs out of.
    std::uint32_t indexChannel : 31 = 0;
    std::uint32_t widened : 1 = 0; ///< mark() pushed a wider clip rect (ImGui::PushClipRect); transform() pops it
};

/// What transform() does to the drawing, in screen pixels.
struct DrawTransform {
    float opacity = 1.0f; ///< multiplies every vertex's alpha (0..1)
    ImVec2 offset{};      ///< added to every position, after the scale
    ImVec2 scale{1.0f, 1.0f};
    ImVec2 center{}; ///< the point the scale keeps in place
};

/// Marks the current window's draw list before element `element` (its ImGui ID) draws. `moves`: its drawing will be
/// moved or scaled, so its first draw command starts here, apart from what was drawn before it (its clip rects are
/// then moved with it). `expected`: the transform it will get, centered by its size on the last frame, or null when
/// that isn't known; moved, ImGui's clip rect is widened to what lands in the bound by it, until transform().
[[nodiscard]] DrawMark mark(ImGuiID element, bool moves, const DrawTransform* expected);

/// Applies `t` to everything drawn since `m` in the same window: the vertices added to its draw list, and the whole
/// draw lists of the child windows begun in it since (with their own child windows), and the vertices added to the
/// foreground draw list (its clip rects, the viewport, stay). Called once per mark, in that window, before anything
/// else is drawn there. `unwinding`: an error is unwinding the element's render (see the renderer): only the vertices
/// change, as a table inside may still have another of its draw channels in the draw list, whose commands aren't the
/// ones marked; a widened clip rect stays pushed (ImGui's error recovery ends the windows).
void transform(const DrawMark& m, const DrawTransform& t, bool unwinding = false);

/// Makes the color glyphs (emoji) drawn since `m`, where draw::transform() reaches, at most `alpha` (0..1) opaque:
/// a disabled element's, as its text looks disabled. Before transform(), whose opacity then applies to them as well.
void fadeColorGlyphs(const DrawMark& m, float alpha);

/// The bound of element `element` (a Box's later layer, in a child window cut to its rect) when it is moved: `bound`
/// (the box window's clip rect), not the clip rect in force, so it shows past its rect, as the box's first layer
/// would. Taken by its mark() on this frame; `element` 0 clears it.
void setLayerBound(ImGuiID element, ImVec4 bound);

} // namespace imlui::draw

module :private;

namespace imlui::draw {

namespace {

/// The smallest scale the clip rect is widened for (mark()): smaller, the element is a speck, and widening further
/// would only have ImGui lay out more of it for a few pixels.
constexpr float minWidenedScale = 1.0f / 16.0f;

struct LayerBound {
    ImGuiID element = 0;
    int frame = -1;
    ImVec4 bound{};
};
LayerBound layer; // main thread only, like all rendering

bool moves(const DrawTransform& t) {
    return t.offset.x != 0.0f || t.offset.y != 0.0f || t.scale.x != 1.0f || t.scale.y != 1.0f;
}

bool empty(ImVec4 r) { return r.z <= r.x || r.w <= r.y; }

ImVec2 place(ImVec2 p, const DrawTransform& t) {
    return {t.center.x + (p.x - t.center.x) * t.scale.x + t.offset.x,
            t.center.y + (p.y - t.center.y) * t.scale.y + t.offset.y};
}

/// The point place() takes to `p`, with each scale at least minWidenedScale in size.
ImVec2 unplace(ImVec2 p, const DrawTransform& t) {
    const auto atLeast = [](float s) { return std::copysign(std::max(std::abs(s), minWidenedScale), s); };
    return {t.center.x + (p.x - t.offset.x - t.center.x) / atLeast(t.scale.x),
            t.center.y + (p.y - t.offset.y - t.center.y) / atLeast(t.scale.y)};
}

/// A clip rect moved and scaled like the drawing (a negative scale flips it), then cut to `bound`. Cut away entirely,
/// it is an empty rect inside `bound`: not inverted, and not outside it, where a table's merge of its column channels
/// would grow the merged clip rect out to it.
/// Rounded out to whole pixels: a renderer's scissor rect is whole pixels, cut from the fraction (the backends
/// truncate), so a scaled child window's content lost up to a pixel at its right and bottom edges, where its own
/// background (an anti-aliased shape, not cut) still reached: a line of the card's color past a scaled capsule's art.
ImVec4 placeClip(ImVec4 r, const DrawTransform& t, ImVec4 bound) {
    const ImVec2 a = place({r.x, r.y}, t);
    const ImVec2 b = place({r.z, r.w}, t);
    const float x = std::clamp(std::floor(std::min(a.x, b.x)), bound.x, bound.z);
    const float y = std::clamp(std::floor(std::min(a.y, b.y)), bound.y, bound.w);
    return {x, y, std::clamp(std::ceil(std::max(a.x, b.x)), x, bound.z),
            std::clamp(std::ceil(std::max(a.y, b.y)), y, bound.w)};
}

/// The vertices from `vertex` on and (`clips`) the clip rects of the commands from `command` on, of `list`.
void transformList(ImDrawList& list, int vertex, int command, const DrawTransform& t, bool move, bool clips,
                   ImVec4 bound) {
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
    if (!clips) return;
    for (int i = command; i < list.CmdBuffer.Size; ++i)
        list.CmdBuffer.Data[i].ClipRect = placeClip(list.CmdBuffer.Data[i].ClipRect, t, bound);
}

bool sameTexture(const ImTextureRef& a, const ImTextureRef& b) {
    return a._TexData == b._TexData && a._TexID == b._TexID;
}

bool sameRect(ImVec4 a, ImVec4 b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }

/// Appends the commands from `command` on, a moved element's, to the one before them, when that changes no pixel: it
/// has the clip rect, the texture and the vertex offset that the next drawing has, they have its texture and vertex
/// offset, and every vertex from `vertex` on is inside all their clip rects. Whether it did: the last command is then
/// the one ImGui may append to.
bool joinCommands(ImDrawList& list, int vertex, int command) {
    constexpr int most = 8; // an element with more of them clips something
    const int size = list.CmdBuffer.Size;
    if (command < 1 || command >= size || size - command > most) return false;
    ImDrawCmd& before = list.CmdBuffer.Data[command - 1];
    const auto& next = list._CmdHeader;
    if (before.UserCallback || !sameRect(before.ClipRect, next.ClipRect) || !sameTexture(before.TexRef, next.TexRef) ||
        before.VtxOffset != next.VtxOffset)
        return false;
    ImVec4 inside = before.ClipRect;
    unsigned int elements = before.ElemCount;
    for (int i = command; i < size; ++i) {
        const ImDrawCmd& c = list.CmdBuffer.Data[i];
        if (c.UserCallback) return false;
        if (c.ElemCount == 0) continue;
        if (!sameTexture(c.TexRef, before.TexRef) || c.VtxOffset != before.VtxOffset ||
            c.IdxOffset != before.IdxOffset + elements)
            return false;
        elements += c.ElemCount;
        inside = {std::max(inside.x, c.ClipRect.x), std::max(inside.y, c.ClipRect.y), std::min(inside.z, c.ClipRect.z),
                  std::min(inside.w, c.ClipRect.w)};
    }
    // The renderers cut a clip rect to whole pixels.
    inside = {std::ceil(inside.x), std::ceil(inside.y), std::floor(inside.z), std::floor(inside.w)};
    for (int i = vertex; i < list.VtxBuffer.Size; ++i) {
        const ImDrawVert& v = list.VtxBuffer.Data[i];
        if (v.col == 0 && v.uv.x == 0.0f && v.uv.y == 0.0f) continue; // mark()'s triangle, which draws nothing
        if (!(v.pos.x >= inside.x && v.pos.x <= inside.z && v.pos.y >= inside.y && v.pos.y <= inside.w)) return false;
    }
    before.ElemCount = elements;
    list.CmdBuffer.resize(command);
    return true;
}

/// The child windows of `window` from `from` on, whole, with theirs. Popups and tooltips that are children of a window
/// (a combo box's list, a menu) are left: they are placed as windows of their own.
void transformChildren(const ImGuiWindow& window, int from, const DrawTransform& t, bool move, bool clips,
                       ImVec4 bound) {
    for (int i = from; i < window.DC.ChildWindows.Size; ++i) {
        const ImGuiWindow* child = window.DC.ChildWindows.Data[i];
        if (!(child->Flags & ImGuiWindowFlags_ChildWindow) ||
            (child->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip)))
            continue;
        transformList(*child->DrawList, 0, 0, t, move, clips, bound);
        transformChildren(*child, 0, t, move, clips, bound);
    }
}

/// Whether the quad of vertices `v` (ImGui's order: top left, top right, bottom right, bottom left), from `texture`,
/// is a color glyph: drawn in white (with any alpha), over a rect of texels whose middle one isn't white.
bool colorGlyphQuad(const ImDrawVert* v, const ImTextureData& texture) {
    constexpr ImU32 rgbMask = ~(ImU32{0xFF} << imgui::colAlphaShift);
    for (int i = 0; i < 4; ++i)
        if ((v[i].col & rgbMask) != rgbMask) return false;
    const ImVec2 a = v[0].uv, c = v[2].uv;
    if (v[1].uv.x != c.x || v[1].uv.y != a.y || v[3].uv.x != a.x || v[3].uv.y != c.y || a.x == c.x || a.y == c.y)
        return false; // not a glyph's rect of texels (a fill samples one white texel)
    const int x = std::clamp(static_cast<int>((a.x + c.x) * 0.5f * static_cast<float>(texture.Width)), 0,
                             texture.Width - 1);
    const int y = std::clamp(static_cast<int>((a.y + c.y) * 0.5f * static_cast<float>(texture.Height)), 0,
                             texture.Height - 1);
    const auto* texel = static_cast<const unsigned char*>(texture.Pixels) +
                        (static_cast<std::size_t>(y) * static_cast<std::size_t>(texture.Width) +
                         static_cast<std::size_t>(x)) * 4;
    return !(texel[0] == 255 && texel[1] == 255 && texel[2] == 255);
}

/// fadeColorGlyphs() in the vertices from `vertex` on of `list`, in its indices from `index` on, from the command that
/// holds that index (the element's first vertices may have joined the command ImGui was appending to). `index` -1: the
/// mark's index count can't be trusted (taken in another draw channel), so from the start of the command before
/// `command`. Without the index, every disabled element would scan all that its window drew before it whenever that
/// is one command (text and shapes share the atlas): quadratic down a page of them.
void fadeColorGlyphsIn(ImDrawList& list, int vertex, int command, int index, const ImTextureData& texture,
                       ImU32 most) {
    constexpr ImU32 alphaMask = ImU32{0xFF} << imgui::colAlphaShift;
    if (vertex >= list.VtxBuffer.Size || list.CmdBuffer.Size == 0) return; // nothing drawn since the mark
    int c = std::max(command - 1, 0);
    if (index >= 0) {
        // ImGui pops a trailing empty command that matches the one before it (a clip rect pushed and popped): the
        // index is then in a command before the mark's.
        c = std::min(c, list.CmdBuffer.Size - 1);
        while (c > 0 && list.CmdBuffer.Data[c].IdxOffset > static_cast<unsigned int>(index))
            --c;
    }
    for (; c < list.CmdBuffer.Size; ++c) {
        const ImDrawCmd& cmd = list.CmdBuffer.Data[c];
        if (cmd.UserCallback || cmd.TexRef._TexData != &texture) continue;
        using Index = decltype(list.IdxBuffer)::value_type;
        const Index* idx = list.IdxBuffer.Data + cmd.IdxOffset;
        // The indices before the mark's are of what was drawn before (their vertices are before `vertex`). Indices are
        // written in whole triangles, and a command starts at one, so this one starts a triangle too.
        unsigned int from = 0;
        if (index >= 0 && cmd.IdxOffset < static_cast<unsigned int>(index)) {
            from = static_cast<unsigned int>(index) - cmd.IdxOffset;
            from -= from % 3;
        }
        // Triangles, and a glyph is two of them: (a, a+1, a+2), (a, a+2, a+3).
        for (unsigned int k = from; k + 6 <= cmd.ElemCount; k += 3) {
            const Index* t = idx + k;
            const unsigned int first = t[0];
            if (t[1] != first + 1 || t[2] != first + 2 || t[3] != first || t[4] != first + 2 || t[5] != first + 3)
                continue;
            const auto at = static_cast<int>(cmd.VtxOffset + first);
            if (at < vertex || at + 4 > list.VtxBuffer.Size) continue;
            ImDrawVert* v = list.VtxBuffer.Data + at;
            if (colorGlyphQuad(v, texture))
                for (int i = 0; i < 4; ++i)
                    if (((v[i].col & alphaMask) >> imgui::colAlphaShift) > most)
                        v[i].col = (v[i].col & ~alphaMask) | (most << imgui::colAlphaShift);
            k += 3; // past the quad's second triangle
        }
    }
}

/// fadeColorGlyphs() in the child windows of `window` from `from` on, as transformChildren() reaches them.
void fadeColorGlyphsInChildren(const ImGuiWindow& window, int from, const ImTextureData& texture, ImU32 most) {
    for (int i = from; i < window.DC.ChildWindows.Size; ++i) {
        const ImGuiWindow* child = window.DC.ChildWindows.Data[i];
        if (!(child->Flags & ImGuiWindowFlags_ChildWindow) ||
            (child->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip)))
            continue;
        fadeColorGlyphsIn(*child->DrawList, 0, 0, 0, texture, most);
        fadeColorGlyphsInChildren(*child, 0, texture, most);
    }
}

/// Widens the current window's clip rect (ImGui's culling and the draw list's) to also hold what `t` takes into
/// `bound`; whether it pushed one.
bool widen(ImGuiWindow& window, ImVec4 bound, const DrawTransform& t) {
    const ImVec4 clip{window.ClipRect.Min.x, window.ClipRect.Min.y, window.ClipRect.Max.x, window.ClipRect.Max.y};
    if (empty(bound) || empty(clip)) return false; // rendered unseen: it stays so
    const ImVec2 a = unplace({bound.x, bound.y}, t);
    const ImVec2 b = unplace({bound.z, bound.w}, t);
    const ImVec2 min{std::min({clip.x, a.x, b.x}), std::min({clip.y, a.y, b.y})};
    const ImVec2 max{std::max({clip.z, a.x, b.x}), std::max({clip.w, a.y, b.y})};
    if (min.x == clip.x && min.y == clip.y && max.x == clip.z && max.y == clip.w) return false; // enlarged, or none
    ImGui::PushClipRect(min, max, false);
    return true;
}

/// An index buffer's address in 31 bits (DrawMark::indexChannel): equal for the same buffer; two buffers that share
/// one (one in two thousand million) only make fadeColorGlyphs() trust a count of another channel's indices.
std::uint32_t indexTag(const void* data) {
    const auto at = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(data));
    return static_cast<std::uint32_t>((at ^ (at >> 31)) & 0x7FFFFFFFu);
}

} // namespace

DrawMark mark(ImGuiID element, bool moves, const DrawTransform* expected) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    ImDrawList* list = window->DrawList;
    ImDrawList* foreground = ImGui::GetForegroundDrawList(window->Viewport);
    DrawMark m{.window = window,
               .vertices = list->VtxBuffer.Size,
               .commands = list->CmdBuffer.Size,
               .indices = list->IdxBuffer.Size,
               .children = window->DC.ChildWindows.Size,
               .bound = list->_CmdHeader.ClipRect,
               .foreground = foreground,
               .foregroundVertices = foreground->VtxBuffer.Size,
               .indexChannel = indexTag(list->IdxBuffer.Data),
               .widened = 0};
    if (element != 0 && layer.element == element && layer.frame == ImGui::GetFrameCount()) m.bound = layer.bound;
    if (!moves) return m;
    // The command the element's first vertices go into must be its own, so its clip rect can move without moving that
    // of what was drawn before (ImGui appends to the last command while the clip rect and texture stay the same). An
    // empty last command will do, unless it is the only one: a table's column channel starts with one, and a channel
    // of a single command is merged with the other columns' (its clip rect replaced).
    if (list->CmdBuffer.Size < 2 || list->CmdBuffer.back().ElemCount != 0) list->AddDrawCmd();
    // A zero-area triangle, transparent: an empty command could be dropped (see above).
    list->PrimReserve(3, 1);
    const auto first = static_cast<decltype(list->IdxBuffer)::value_type>(list->_VtxCurrentIdx);
    list->PrimWriteVtx({m.bound.x, m.bound.y}, {}, 0);
    for (int i = 0; i < 3; ++i)
        list->PrimWriteIdx(first);
    m.commands = list->CmdBuffer.Size - 1; // PrimReserve() may have begun one (a new VtxOffset)
    m.indexChannel = indexTag(list->IdxBuffer.Data); // PrimReserve() may have grown it
    if (expected) m.widened = widen(*window, m.bound, *expected) ? 1 : 0;
    return m;
}

void transform(const DrawMark& m, const DrawTransform& t, bool unwinding) {
    if (!m.window) return;
    if (m.widened && !unwinding && ImGui::GetCurrentWindow() == m.window) ImGui::PopClipRect();
    // The props are clamped where the vertices stay finite: a transform that isn't moves nothing.
    const bool move = moves(t) && std::isfinite(t.offset.x) && std::isfinite(t.offset.y) && std::isfinite(t.scale.x) &&
                      std::isfinite(t.scale.y);
    if (!move && t.opacity == 1.0f) return;
    const bool clips = move && !unwinding;
    ImDrawList& list = *m.window->DrawList;
    transformList(list, m.vertices, m.commands, t, move, clips, m.bound);
    transformChildren(*m.window, m.children, t, move, clips, m.bound);
    // The foreground draw list isn't cut by the windows: its clip rect is the viewport, and stays.
    if (m.foreground) transformList(*m.foreground, m.foregroundVertices, 0, t, move, false, m.bound);
    if (!clips || list.CmdBuffer.Size == 0 || joinCommands(list, m.vertices, m.commands)) return;
    // ImGui appends what is drawn next to the last command, taking its clip rect to be the current one: a moved one
    // must not take it.
    ImDrawCmd& last = list.CmdBuffer.back();
    if (last.ElemCount != 0)
        list.AddDrawCmd();
    else
        last.ClipRect = list._CmdHeader.ClipRect;
}

void setLayerBound(ImGuiID element, ImVec4 bound) { layer = {element, ImGui::GetFrameCount(), bound}; }

void fadeColorGlyphs(const DrawMark& m, float alpha) {
    if (!m.window) return;
    const ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    const ImTextureData* texture = atlas ? atlas->TexData : nullptr;
    // A glyph in color is in an RGBA atlas only.
    if (!texture || !texture->Pixels || texture->Format != ImTextureFormat_RGBA32) return;
    const auto most = static_cast<ImU32>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    // The index count is of the draw channel the mark was taken in (a table's column): another one current now (its
    // buffer isn't the one marked; a grown one is told apart too, harmlessly) means scanning its commands whole. A
    // table begun and ended by the element keeps what was drawn before it in front (channel 0), so its count holds.
    ImDrawList& list = *m.window->DrawList;
    const bool sameChannel = indexTag(list.IdxBuffer.Data) == m.indexChannel && list.IdxBuffer.Size >= m.indices;
    fadeColorGlyphsIn(list, m.vertices, m.commands, sameChannel ? m.indices : -1, *texture, most);
    fadeColorGlyphsInChildren(*m.window, m.children, *texture, most);
    // The foreground draw list's indices aren't marked: an element seldom draws there, and one that didn't costs
    // nothing (no vertex since the mark).
    if (m.foreground) fadeColorGlyphsIn(*m.foreground, m.foregroundVertices, 0, -1, *texture, most);
}

} // namespace imlui::draw
