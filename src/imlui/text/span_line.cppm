// SpanLine: parts of text (TextSpan) as a StyledLine, for a skin to draw where it would draw a plain label: a
// ListItem's `spans`. Drawn only, through a RichText of its own: its links look like links but aren't clicked (the row
// is), and nothing in it is selected.
export module imlui.text.span_line;

import std;

import imgui;
import imlui.color;
import imlui.controls.styled_line;
import imlui.skin.registry;
import imlui.theme.typography;
import imlui.text.rich_text;
import imlui.text.text_span;

export namespace imlui::text {

class SpanLine final : public StyledLine {
public:
    /// The parts; plain() is their text, joined.
    void set(std::vector<TextSpan> spans);
    [[nodiscard]] const std::string& plain() const { return m_plain; }
    /// Shown in a terminal's characters (RichText::Options::characters).
    void setCharacters(bool characters) { m_characters = characters; }

    [[nodiscard]] float width(TextStyle style) const override;
    void draw(TextStyle style, ImVec2 at, float room, Color color) const override;

private:
    [[nodiscard]] RichText::Options options(TextStyle style) const;

    mutable RichText m_text; ///< its layouts are kept between frames
    std::string m_plain;
    bool m_characters = false;
};

} // namespace imlui::text

module :private;

namespace imlui::text {

void SpanLine::set(std::vector<TextSpan> spans) {
    m_plain.clear();
    for (const TextSpan& s : spans)
        m_plain += s.text;
    m_text.set(std::move(spans));
}

RichText::Options SpanLine::options(TextStyle style) const {
    RichText::Options o;
    o.style = style;
    o.characters = m_characters;
    return o;
}

float SpanLine::width(TextStyle style) const { return m_text.size(options(style)).x; }

void SpanLine::draw(TextStyle style, ImVec2 at, float room, Color color) const {
    if (!(room > 0.0f)) return;
    RichText::Options o = options(style);
    o.color = color;
    o.link = skin().linkColor().value_or(Color::from(ImGui::GetStyleColorVec4(ImGuiCol_TextLink)));
    o.box = room;
    m_text.paintAt(at, o);
}

} // namespace imlui::text
