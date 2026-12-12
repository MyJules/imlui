// Fuzz target `markdown`: a Text's `format = "markdown"` (the markdown feature, imlui.features.markdown), which a
// script may feed with text from anywhere. No span is empty, two spans next to each other look different, a span's
// text is made of the input's bytes in their order, and a link's target is a piece of the input. Nothing may crash or
// hang.
import std;

import imlui.features.markdown;
import imlui.text.text_span;

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

namespace {

void check(bool ok) {
    if (!ok) std::abort();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view input{reinterpret_cast<const char*>(data), size};
    std::vector<imlui::text::TextSpan> spans = imlui::markdown::toSpans(input);
    std::size_t at = 0;
    for (const imlui::text::TextSpan& s : spans) {
        check(!s.text.empty());
        for (const char c : s.text) {
            at = input.find(c, at);
            check(at++ != std::string_view::npos);
        }
        check(s.link.size() <= imlui::markdown::maxLinkTarget && input.contains(s.link));
    }
    for (imlui::text::TextSpan& s : spans)
        s.text.clear();
    for (std::size_t i = 1; i < spans.size(); ++i)
        check(spans[i] != spans[i - 1]);
    return 0;
}
