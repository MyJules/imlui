// TextOverhangScope: letters at the edge of a clip rect drawn whole.
export module imlui.text.text_overhang;

import std;

import imgui;

export namespace imlui::text {

/// Lets the letters of text in a box from `top` to `bottom` end up to `over` pixels outside it (lineOverhang()) where
/// the box touches the edge of the clip rect: the first or last line of a scroll area that has no padding, which would
/// cut an accent or a descender off. Scrolled past the edge, the text is cut there as ever.
class TextOverhangScope {
public:
    TextOverhangScope(float over, float top, float bottom);
    ~TextOverhangScope();
    TextOverhangScope(const TextOverhangScope&) = delete;
    TextOverhangScope& operator=(const TextOverhangScope&) = delete;

private:
    bool m_pushed = false;
};

} // namespace imlui::text

module :private;

namespace imlui::text {

TextOverhangScope::TextOverhangScope(float over, float top, float bottom) {
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    const bool above = top >= clip.Min.y && top - over < clip.Min.y && top < clip.Max.y;
    const bool below = bottom <= clip.Max.y && bottom + over > clip.Max.y && bottom > clip.Min.y;
    m_pushed = above || below;
    if (m_pushed)
        ImGui::PushClipRect({clip.Min.x, above ? top - over : clip.Min.y},
                            {clip.Max.x, below ? bottom + over : clip.Max.y}, false);
}

TextOverhangScope::~TextOverhangScope() {
    if (m_pushed) ImGui::PopClipRect();
}

} // namespace imlui::text
