// TextArea: the multi-line TextField, as a typed subclass (TypeBuilder::extends).
module;

export module imlui.ui.elements.text_area;

import imlui.types.type_builder;
import imlui.ui.elements.text_field;

export namespace imlui {

/// A multi-line TextField: every TextField prop and signal but the single-line ones (placeholderText, imeAction,
/// arrowKeys, onAccepted, onArrowPressed), which it doesn't have.
///
/// Props:   wrap = true
/// Raw:     height (default 120dp)
class TextArea final : public TextField {
public:
    static void declare(TypeBuilder<TextArea>& type);

    TextArea();

    /// Long lines wrap at the field's width; false: they scroll sideways.
    [[nodiscard]] bool wrap() const;
    void setWrap(bool wrap);
};

} // namespace imlui

module :private;

namespace imlui {

void TextArea::declare(TypeBuilder<TextArea>& type) {
    type.doc("A multi-line `TextField`: its props and signals but the single-line ones (`placeholderText`, "
             "`imeAction`, `arrowKeys`, `onAccepted`, `onArrowPressed`); Enter inserts a new line, long lines wrap.\n"
             "Natural size: fills the width (`width`, raw); 120dp high (`height`, raw), plus the supporting text.")
        .extends<TextField>(&TextField::declareShared)
        .docMember("text", "**Two-way.** The content, lines separated by `\\n`.")
        .property("wrap", &TextArea::wrap, &TextArea::setWrap)
        .doc("Long lines wrap at the field's width (default); `false`: they stay whole and the text scrolls sideways "
             "to the caret.");
}

TextArea::TextArea() { m_multiline = true; }

bool TextArea::wrap() const { return m_wrap; }
void TextArea::setWrap(bool wrap) { m_wrap = wrap; }

} // namespace imlui
