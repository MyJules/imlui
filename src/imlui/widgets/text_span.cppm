// TextSpan: a part of a rich text with a look of its own (a Text's `spans`, imlui.widgets.rich_text).
export module imlui.widgets.text_span;

import std;

import imlui.color;

export namespace imlui::md {

/// A part of a paragraph. What isn't set is the paragraph's. A '\n' in the text breaks the line.
struct TextSpan {
    std::string text;
    /// In the theme's medium face (Roboto Medium, Selawik Semibold: the heaviest there is). Only where the text is in
    /// the regular face: a style that is medium already, and a font of its own, have no bolder one.
    bool bold = false;
    /// Inline code: the theme's font "mono" when it declares one, on a tint of the text color.
    bool code = false;
    std::string font;                 ///< a font the theme declares; "": the paragraph's
    float size = 0.0f;                ///< dp; 0, negative or not finite: the paragraph's
    std::optional<Color> color;       ///< unset: the paragraph's, the link color in a link
    std::optional<Color> background;  ///< drawn behind the part; unset: none (code: its tint)
    std::optional<bool> underline;    ///< unset: a link is underlined
    bool strikethrough = false;
    /// What a click on the part reports; "": no link. Parts next to each other with the same one are one link.
    std::string link;

    friend bool operator==(const TextSpan&, const TextSpan&) = default;
};

} // namespace imlui::md
