// A Text's `format = "markdown"`: the core's side of it. The parser is the markdown feature's (imlui_add_app's FEATURES
// markdown, src/imlui/features/markdown/), which sets it here when the program's element types are registered
// (LinkedFeature::registerTypes); the core refers to no feature. Without the feature there is no parser, and a Text
// told `format = "markdown"` reports markdownNotLinked() once and shows its text as it is.
export module imlui.text.markdown_format;

import std;

import imlui.text.text_span;

export namespace imlui::text {

/// Inline Markdown as spans (imlui.features.markdown's toSpans).
using MarkdownParser = std::vector<TextSpan> (*)(std::string_view text);

/// Sets the parser (the markdown feature, once its program registers its types; the same one again is harmless).
void setMarkdownParser(MarkdownParser parser);
/// The parser, or null when the program doesn't link the markdown feature.
[[nodiscard]] MarkdownParser markdownParser();
/// What a Text reports for `format = "markdown"` in a program without the feature: the "isn't linked" error the
/// features' Lua names give, for a value.
[[nodiscard]] std::string markdownNotLinked();

} // namespace imlui::text

module :private;

namespace imlui::text {

namespace {

std::atomic<MarkdownParser> markdownParserSet{nullptr};

} // namespace

void setMarkdownParser(MarkdownParser p) { markdownParserSet.store(p, std::memory_order_relaxed); }

MarkdownParser markdownParser() { return markdownParserSet.load(std::memory_order_relaxed); }

std::string markdownNotLinked() {
    return "format \"markdown\": the markdown feature isn't linked in this program: add it to the program's FEATURES "
           "(imlui_add_app(<target> ... FEATURES markdown))";
}

} // namespace imlui::text
