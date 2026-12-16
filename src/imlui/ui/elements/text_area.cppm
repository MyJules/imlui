// TextArea: the multi-line TextField, as a typed subclass (TypeBuilder::extends).
module;

export module imlui.ui.elements.text_area;

import imlui.types.type_builder;
import imlui.ui.elements.text_field;

export namespace imlui {

/// A multi-line TextField: every TextField prop and signal but the single-line ones (placeholderText, imeAction,
/// arrowKeys, onAccepted, onArrowPressed), which it doesn't have.
///
/// Raw:     height (default 120dp)
class TextArea final : public TextField {
public:
    static void declare(TypeBuilder<TextArea>& type);

    TextArea();
};

} // namespace imlui

module :private;

namespace imlui {

void TextArea::declare(TypeBuilder<TextArea>& type) {
    type.doc("A multi-line `TextField`: its props and signals but the single-line ones (`placeholderText`, "
             "`imeAction`, `arrowKeys`, `onAccepted`, `onArrowPressed`); Enter inserts a new line.\n"
             "Natural size: fills the width (`width`, raw); 120dp high (`height`, raw), plus the supporting text.")
        .extends<TextField>(&TextField::declareShared)
        .docMember("text", "**Two-way.** The content, lines separated by `\\n`.");
}

TextArea::TextArea() { m_multiline = true; }

} // namespace imlui
