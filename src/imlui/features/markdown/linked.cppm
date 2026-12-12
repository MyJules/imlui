// The markdown feature as an add-on (imlui.features.linked): what a program that links it (imlui_add_app's FEATURES
// markdown) lists in its generated linkedFeatures(). It has no Lua functions and no files: when the program registers
// its element types (registerTypes), it gives the core's Text its parser (imlui.text.markdown_format), so
// `format = "markdown"` reads the text as inline Markdown.
export module imlui.features.markdown.linked;

import std;

import imlui.features.linked;
import imlui.features.markdown;
import imlui.text.markdown_format;
import imlui.types.registry;

export namespace imlui::markdown {

/// Gives Text its parser (the registry itself gets no type).
inline void registerTypes(TypeRegistry&) { text::setMarkdownParser(&toSpans); }

/// The markdown feature in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "markdown",
    .permissions = {},
    .registerTypes = &registerTypes,
};

} // namespace imlui::markdown
