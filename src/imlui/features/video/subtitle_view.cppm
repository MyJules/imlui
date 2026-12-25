// SubtitleView: the subtitles of the moment, as a Video shows them: which cues, their text, and that drawn over a
// picture. White on a dark box, whatever the skin or the theme (the picture under it is neither's), in the theme's font
// and sized by the picture.
// Main thread only.
export module imlui.features.video.subtitle_view;

import std;

import imgui;
import imlui.color;
import imlui.features.video.subtitles;
import imlui.text.rich_text;
import imlui.text.text_span;
import imlui.theme.typography;
import imlui.types.frame;

export namespace imlui::video {

class SubtitleView {
public:
    /// Other subtitles, or none. Nothing is current until the next follow().
    void set(Subtitles subtitles);
    [[nodiscard]] const Subtitles& subtitles() const { return m_subtitles; }

    /// The cues at `seconds` are the current ones; none without a time.
    void follow(std::optional<double> seconds);
    /// The current cues' text, theirs under each other; "" without one.
    [[nodiscard]] const std::string& text() const { return m_text; }

    /// Draws the current cues into the box from `min` to `max` (pixels), centered at its bottom.
    void draw(const Frame& frame, ImVec2 min, ImVec2 max);

private:
    Subtitles m_subtitles;
    std::vector<std::size_t> m_current;
    std::vector<std::size_t> m_next; ///< follow()'s, kept for its memory
    std::string m_text;
    text::RichText m_drawn;
};

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

constexpr TextStyle cueStyle = TextStyle::BodyLarge; // a regular face, so that bold is bolder
/// The letters' size: a share of the box's height, held to one of its width (a phone's upright video), and to what is
/// read well (dp).
constexpr float cueOfHeight = 0.055f;
constexpr float cueOfWidth = 0.05f;
constexpr float cueLeast = 12.0f;
constexpr float cueMost = 48.0f;
/// The part of the box's width a line takes at most, and of its height that is left under the text.
constexpr float cueWidth = 0.9f;
constexpr float cueGap = 0.04f;
constexpr float cueBoxOpacity = 0.7f;

} // namespace

void SubtitleView::set(Subtitles subtitles) {
    m_subtitles = std::move(subtitles);
    m_current.clear();
    m_text.clear();
    m_drawn.set({});
}

void SubtitleView::follow(std::optional<double> seconds) {
    m_next.clear();
    if (seconds) m_subtitles.at(*seconds, m_next);
    if (m_next == m_current) return;
    m_current.swap(m_next);
    m_text.clear();
    std::vector<text::TextSpan> spans;
    const auto add = [&](const CuePart& part) {
        m_text += part.text;
        text::TextSpan& span = spans.emplace_back();
        span.text = part.text;
        span.bold = part.bold;
        span.underline = part.underline;
    };
    for (const std::size_t i : m_current) {
        if (!m_text.empty()) add({.text = "\n"});
        for (const CuePart& part : m_subtitles.cues()[i].parts) add(part);
    }
    m_drawn.set(std::move(spans));
}

void SubtitleView::draw(const Frame& frame, ImVec2 min, ImVec2 max) {
    const float width = max.x - min.x;
    const float height = max.y - min.y;
    const float dp = frame.dp(1.0f);
    if (m_text.empty() || width <= 0.0f || height <= 0.0f || dp <= 0.0f) return;
    const float alpha = ImGui::GetStyle().Alpha;
    const float size = std::clamp(std::min(height * cueOfHeight, width * cueOfWidth) / dp, cueLeast, cueMost);
    const TextSizeScope sized{size};
    const float letters = linePixels(cueStyle);
    const ImVec2 padding{std::round(letters * 0.4f), std::round(letters * 0.2f)};
    text::RichText::Options look;
    look.style = cueStyle;
    look.color = Color{1.0f, 1.0f, 1.0f, alpha};
    look.wrapWidth = std::max(1.0f, std::floor(width * cueWidth - 2.0f * padding.x));
    // As wide as its longest line, each line centered in that; a pixel more, or that line may wrap.
    look.wrapWidth = std::min(look.wrapWidth, std::ceil(m_drawn.size(look).x) + 1.0f);
    look.align = 0.5f;
    const float tall = m_drawn.size(look).y;
    const ImVec2 at{std::round(min.x + (width - look.wrapWidth) * 0.5f),
                    std::round(max.y - height * cueGap - padding.y - tall)};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushClipRect(min, max, true);
    dl->AddRectFilled({at.x - padding.x, at.y - padding.y},
                      {at.x + look.wrapWidth + padding.x, at.y + tall + padding.y},
                      Color{0.0f, 0.0f, 0.0f, cueBoxOpacity * alpha}.u32(), std::round(letters * 0.2f));
    m_drawn.paintAt(at, look);
    ImGui::PopClipRect();
}

} // namespace imlui::video
