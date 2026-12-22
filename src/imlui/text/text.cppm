// Text, standalone icons, tooltips and dividers.
export module imlui.text.text;

import std;

import imgui;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.theme.font_scope;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;
import imlui.runtime.layout_box;
import imlui.widgets.common;
import imlui.text.shaping;
import imlui.text.text_overhang;

export namespace imlui::text {

/// Text in a Material type style. `wrap` wraps it at the layout box's right edge; `align` (0..1) positions unwrapped
/// text in the available width, and each line of wrapping text in the width it wraps at. Text of several lines
/// (wrapped, or with line breaks) spaces them by lineAdvance(), the type scale's line height (bodyMedium: 20dp lines of
/// 14dp text); one line is as high as its font size. `cache`, when given, keeps the lines of wrapping text between
/// frames (the caller clears it when `s` changes).
class WrapCache;
void text(std::string_view s, TextStyle style, std::optional<Color> color = std::nullopt, bool wrap = false,
          float align = 0.0f, WrapCache* cache = nullptr);
/// The size text() takes with the same arguments where `maxWidth` is available at the cursor (wrapping text wraps
/// at it; aligned text is offset in it, so it is as wide as its offset and its widest line). nullopt for unwrapped text
/// too long to measure cheaply (ImGui lays it out another way) and for wrapping text in an auto-sized window's box (it
/// wraps past the box's width): a caller then measures it by rendering.
[[nodiscard]] std::optional<ImVec2> textSize(std::string_view s, TextStyle style, bool wrap = false, float align = 0.0f,
                                             float maxWidth = 0.0f, WrapCache* cache = nullptr);
/// Unwrapped text in a box exactly `width` pixels wide: positioned in it by `align` (0..1) and, when longer, cut
/// with an ellipsis (a line) or clipped (several lines). Its size doesn't follow the text, so a value that changes
/// (a counter, a clock) doesn't move what comes after it.
void textIn(std::string_view s, TextStyle style, std::optional<Color> color, float width, float align = 0.0f);
/// The size textIn() takes: `width` by the text's height.
[[nodiscard]] ImVec2 textInSize(std::string_view s, TextStyle style, float width);

/// The lines ImGui lays `s` out in with the current font (ImGui::CalcTextSize's): broken at '\n' and, when `wrapWidth`
/// is positive, wrapped at words `wrapWidth` pixels wide (the blanks after a wrap skipped). A trailing '\n' starts no
/// line, nor one followed only by characters that are 0 wide (a '\r'), as ImGui counts them; empty text is one empty
/// line.
[[nodiscard]] std::vector<std::string_view> textLines(std::string_view s, float wrapWidth);
/// The lines of one text at the two widths it was last wrapped at: an element's box is asked for its size and drawn at
/// widths that may differ. Laid out again for other bytes (another address or length), font, size, theme or context.
/// The lines point into the text: its owner clears the cache when it changes the text in place.
class WrapCache {
public:
    struct Laid {
        const char* data = nullptr;
        std::size_t bytes = 0;
        std::uint64_t context = 0, theme = 0;
        const ImFont* font = nullptr;
        float size = 0.0f, wrap = 0.0f;
        std::vector<std::string_view> lines;
        ImVec2 extent{}; ///< ImGui::CalcTextSize()'s
    };
    /// The lines of `s` in the current font, wrapped `wrapWidth` pixels wide.
    const Laid& lay(std::string_view s, float wrapWidth);
    /// Forgets the lines: the text changed.
    void clear() { m_laid = {}; }

private:
    std::array<Laid, 2> m_laid;
    std::size_t m_last = 0;
};

/// Text of several lines at the cursor, wrapped `wrapWidth` pixels wide (0: at line breaks only) whatever the layout
/// box, its lines lineAdvance() apart: a tooltip's. In the current text color.
void textBlock(std::string_view s, TextStyle style, float wrapWidth = 0.0f);
/// The size of textBlock().
[[nodiscard]] ImVec2 textBlockSize(std::string_view s, TextStyle style, float wrapWidth = 0.0f);

/// A standalone icon item (size in dp).
void icon(std::string_view name, float size = 24.0f, std::optional<Color> color = std::nullopt);
/// The size of icon(): `size` dp square, as drawIcon() draws it: at most maxIconPixels, and 0 for a size that isn't
/// positive (or NaN). Always finite, so a script's `size = 1/0` never reaches ImGui's layout (which converts the
/// cursor position to int).
[[nodiscard]] ImVec2 iconSize(float size = 24.0f);

} // namespace imlui::text

module :private;

namespace imlui::text {

/// The height of `lines` lines of the current font's text spaced by `advance` pixels: a line's height (the font
/// size), plus `advance` for each line after the first.
[[nodiscard]] float linesHeight(int lines, float advance);

namespace {

/// Where text() puts a `w` wide line in `avail`: offset by the free width times `align`, if there is any.
float alignOffset(float w, float avail, float align) { return avail > w ? (avail - w) * align : 0.0f; }

/// The extra pixels between lines of `style` text (in its pushed font): the type scale's line advance over ImGui's.
float extraLeading(TextStyle style) { return std::max(0.0f, lineAdvance(style) - ImGui::GetFontSize()); }

/// The bytes of the UTF-8 character starting with `lead` (an invalid lead byte: 1, as ImGui skips it).
int utf8Length(unsigned char lead) {
    if (lead < 0x80) return 1;
    if ((lead & 0xE0) == 0xC0) return 2;
    if ((lead & 0xF0) == 0xE0) return 3;
    if ((lead & 0xF8) == 0xF0) return 4;
    return 1;
}

/// Draws `lines` (of `text`) `advance` pixels apart from `pos` (the current font and text color), skipping those out
/// of the clip rect. With `align` (0..1), each line is offset by that much of the room `width` leaves it. When the
/// shaper takes `text`, it draws every line, those it wouldn't take alone too: they were measured and wrapped by it.
void drawLines(std::string_view text, const std::vector<std::string_view>& lines, ImVec2 pos, float advance,
               float width = 0.0f, float align = 0.0f) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* f = ImGui::GetFont();
    const Shaping how = shapes(f, text) ? Shaping::Always : Shaping::Auto;
    const float size = ImGui::GetFontSize();
    const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
    const ImVec4 clip = dl->_CmdHeader.ClipRect;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const float y = pos.y + advance * static_cast<float>(i);
        if (y + size < clip.y) continue;
        if (y > clip.w) break;
        const std::string_view l = lines[i];
        if (l.empty()) continue;
        float x = pos.x;
        if (align > 0.0f) {
            // The blanks a line wrapped at are no part of it.
            const std::string_view shown = l.substr(0, l.find_last_not_of(" \t") + 1);
            x += alignOffset(calcTextSize(shown, 0.0f, how).x, width, align);
        }
        addText(dl, f, size, {x, y}, col, l, 0.0f, how);
    }
}

} // namespace

const WrapCache::Laid& WrapCache::lay(std::string_view s, float wrapWidth) {
    const std::uint64_t context = contextKey(), theme = themeGeneration();
    const ImFont* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize();
    for (std::size_t i = 0; i < m_laid.size(); ++i) {
        const Laid& l = m_laid[i];
        if (l.data == s.data() && l.bytes == s.size() && l.font == font && l.size == size && l.wrap == wrapWidth &&
            l.context == context && l.theme == theme) {
            m_last = i;
            return l;
        }
    }
    m_last = 1 - m_last; // the one not used last
    Laid& l = m_laid[m_last];
    l.lines = textLines(s, wrapWidth);
    l.lines.shrink_to_fit();
    l.extent = calcTextSize(s, wrapWidth);
    l.data = s.data();
    l.bytes = s.size();
    l.context = context;
    l.theme = theme;
    l.font = font;
    l.size = size;
    l.wrap = wrapWidth;
    return l;
}

void text(std::string_view s, TextStyle style, std::optional<Color> color, bool wrap, float align, WrapCache* cache) {
    FontScope fs{style};
    if (color) ImGui::PushStyleColor(ImGuiCol_Text, color->vec4());
    const float leading = extraLeading(style);
    // Each line of wrapping text in its place: ImGui puts them all at the start.
    const bool alignedLines = wrap && align > 0.0f;
    // Lines spaced wider than ImGui's (the type scale's line heights), or aligned: laid out and drawn here, line by
    // line. Text over 2000 bytes that doesn't wrap keeps ImGui's lines (ImGui lays it out lazily, a line at a time).
    if ((leading > 0.0f || alignedLines) && (wrap || (s.size() <= 2000 && s.find('\n') != std::string_view::npos))) {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float wrapWidth =
            wrap ? std::max(1.0f, layout::textWrapPos() + window->Pos.x - window->Scroll.x - p.x) : 0.0f;
        const WrapCache::Laid* laid = cache && wrap ? &cache->lay(s, wrapWidth) : nullptr;
        const std::vector<std::string_view> own = laid ? std::vector<std::string_view>{} : textLines(s, wrapWidth);
        const std::vector<std::string_view>& lines = laid ? laid->lines : own;
        if (lines.size() > 1 || alignedLines) {
            const ImVec2 size = laid ? laid->extent : calcTextSize(s, wrapWidth);
            // Unwrapped: the whole text offset in the available width. Wrapping: each line in the wrap width, and the
            // item as wide as the widest line's offset and the line.
            const float off =
                align > 0.0f ? alignOffset(size.x, wrap ? wrapWidth : layout::availableWidth(), align) : 0.0f;
            const float h = linesHeight(static_cast<int>(lines.size()), ImGui::GetFontSize() + leading);
            if (!window->SkipItems) {
                const float y = p.y + window->DC.CurrLineTextBaseOffset;
                const TextOverhangScope overhang{lineOverhang(style), y, y + h};
                if (alignedLines)
                    drawLines(s, lines, {p.x, y}, ImGui::GetFontSize() + leading, wrapWidth, align);
                else
                    drawLines(s, lines, {p.x + off, y}, ImGui::GetFontSize() + leading);
            }
            ImGui::Dummy({off + size.x, h});
            if (color) ImGui::PopStyleColor();
            return;
        }
    }
    // Unwrapped text stays on one line even in a box that mirrors its edge as ImGui's wrap position.
    ImGui::PushTextWrapPos(wrap ? layout::textWrapPos() : -1.0f);
    if (align > 0.0f && !wrap) {
        const float w = calcTextSize(s).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + alignOffset(w, layout::availableWidth(), align));
    }
    {
        const float y = ImGui::GetCursorScreenPos().y + ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset;
        const TextOverhangScope overhang{lineOverhang(style), y, y + ImGui::GetFontSize()};
        textUnformatted(s);
    }
    ImGui::PopTextWrapPos();
    if (color) ImGui::PopStyleColor();
}

std::optional<ImVec2> textSize(std::string_view s, TextStyle style, bool wrap, float align, float maxWidth,
                               WrapCache* cache) {
    if (wrap && layout::shrinkToFit()) return std::nullopt;
    // ImGui::TextUnformatted measures unwrapped text up to this long in one CalcTextSize(); longer text goes another
    // way. Wrapping text is measured in one, wrapped at the wrap position (at least a pixel from the cursor).
    if (!wrap && s.size() > 2000) return std::nullopt;
    FontScope fs{style};
    ImVec2 size = cache && wrap ? cache->lay(s, std::max(1.0f, maxWidth)).extent
                                : calcTextSize(s, wrap ? std::max(1.0f, maxWidth) : 0.0f);
    const float leading = extraLeading(style);
    if (leading > 0.0f && (wrap || s.find('\n') != std::string_view::npos)) {
        // As text() draws it: ImGui's lines (CalcTextSize's height is one font size a line) spaced wider.
        const auto lines = static_cast<int>(std::lround(size.y / std::max(1.0f, ImGui::GetFontSize())));
        if (lines > 1) size.y = linesHeight(lines, ImGui::GetFontSize() + leading);
    }
    if (align > 0.0f) size.x += alignOffset(size.x, wrap ? std::max(1.0f, maxWidth) : maxWidth, align);
    return size;
}

std::vector<std::string_view> textLines(std::string_view s, float wrapWidth) {
    // ImGui's own walk (ImFontCalcTextSizeEx): a wrap position found at a line's start holds until the walk reaches
    // it, also past a '\n' (ImGui doesn't look again after one).
    std::vector<std::string_view> lines;
    ImFont* f = ImGui::GetFont();
    const float size = ImGui::GetFontSize();
    const char* p = s.data();
    const char* end = p + s.size();
    const char* start = p;
    const char* eol = nullptr;
    // Who wraps, decided once for the text (as drawLines() draws it): every line by the shaper when it takes the text,
    // else by ImGui. Asking for each line with the rest of the text would scan the rest again at every line.
    const Shaping how = wrapWidth > 0.0f ? (shapes(f, s) ? Shaping::Always : Shaping::Never) : Shaping::Auto;
    while (p < end) {
        if (wrapWidth > 0.0f) {
            if (!eol) eol = wordWrapPosition(f, size, {p, static_cast<std::size_t>(end - p)}, wrapWidth, how);
            if (p >= eol) {
                lines.emplace_back(start, static_cast<std::size_t>(p - start));
                while (p < end && (*p == ' ' || *p == '\t'))
                    ++p;
                if (p < end && *p == '\n') ++p;
                start = p;
                eol = nullptr;
                continue;
            }
        }
        const char c = *p;
        p += std::min<std::ptrdiff_t>(utf8Length(static_cast<unsigned char>(c)), end - p);
        if (c == '\n') {
            lines.emplace_back(start, static_cast<std::size_t>(p - 1 - start));
            start = p;
        }
    }
    // The last line only when it takes room, as ImGui counts it: after a '\n', a line of characters that are 0 wide
    // (a '\r') isn't one. Measured only without a byte that surely is wide: a printable ASCII character or a blank.
    const std::string_view last{start, static_cast<std::size_t>(p - start)};
    const auto wide = [](char c) { return (c >= ' ' && c <= '~') || c == '\t'; };
    if (lines.empty() || (!last.empty() && (std::ranges::any_of(last, wide) || textExtent(f, size, last).x > 0.0f)))
        lines.push_back(last);
    return lines;
}

float linesHeight(int lines, float advance) {
    return ImGui::GetFontSize() + advance * static_cast<float>(std::max(0, lines - 1));
}

ImVec2 textInSize(std::string_view s, TextStyle style, float width) {
    FontScope fs{style};
    float h = calcTextSize(s).y;
    if (const float leading = extraLeading(style); leading > 0.0f && s.find('\n') != std::string_view::npos) {
        const auto lines = static_cast<int>(std::lround(h / std::max(1.0f, ImGui::GetFontSize())));
        h = linesHeight(lines, ImGui::GetFontSize() + leading);
    }
    return {std::max(0.0f, width), h};
}

void textIn(std::string_view s, TextStyle style, std::optional<Color> color, float width, float align) {
    FontScope fs{style};
    const ImVec2 text = calcTextSize(s);
    const bool multiline = s.find('\n') != std::string_view::npos;
    const float leading = multiline ? extraLeading(style) : 0.0f;
    // textInSize()'s height, from the size measured above rather than measuring the text again.
    float height = text.y;
    if (leading > 0.0f) {
        const auto lines = static_cast<int>(std::lround(height / std::max(1.0f, ImGui::GetFontSize())));
        height = linesHeight(lines, ImGui::GetFontSize() + leading);
    }
    const ImVec2 box{std::max(0.0f, width), height};
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(box);
    const ImVec2 min{p.x + alignOffset(text.x, box.x, align), p.y};
    const ImVec2 max{p.x + box.x, p.y + box.y};
    if (s.empty() || !draw::rectVisible(ImGui::GetWindowDrawList(), p, max)) return;
    if (color) ImGui::PushStyleColor(ImGuiCol_Text, color->vec4());
    // Clipped to the box's width only: its height is the text's, whose letters reach outside it.
    const TextOverhangScope overhang{lineOverhang(style), p.y, max.y};
    const float over = lineOverhang(style);
    ImGui::PushClipRect({p.x, p.y - over}, {max.x, max.y + over}, true);
    const bool tooLong = !multiline && text.x > box.x;
    const std::string cut = tooLong ? draw::fitText(style, s, box.x) : std::string{};
    const std::string_view shown = tooLong ? std::string_view{cut} : s;
    drawLines(shown, textLines(shown, 0.0f), min, ImGui::GetFontSize() + leading);
    ImGui::PopClipRect();
    if (color) ImGui::PopStyleColor();
}

ImVec2 textBlockSize(std::string_view s, TextStyle style, float wrapWidth) {
    const FontScope fs{style};
    const float w = calcTextSize(s, wrapWidth).x;
    const auto lines = static_cast<int>(textLines(s, wrapWidth).size());
    return {w, linesHeight(lines, ImGui::GetFontSize() + extraLeading(style))};
}

void textBlock(std::string_view s, TextStyle style, float wrapWidth) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(textBlockSize(s, style, wrapWidth));
    const FontScope fs{style};
    drawLines(s, textLines(s, wrapWidth), p, ImGui::GetFontSize() + extraLeading(style));
}

ImVec2 iconSize(float size) {
    const float px = dp(size);
    const float side = px > 0.0f ? std::min(px, draw::maxIconPixels) : 0.0f; // also NaN
    return {side, side};
}

void icon(std::string_view name, float size, std::optional<Color> color) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 box = iconSize(size);
    ImGui::Dummy(box);
    draw::drawIcon(ImGui::GetWindowDrawList(), name, {p.x + box.x * 0.5f, p.y + box.y * 0.5f}, size,
                   widgets::itemDisabled() ? widgets::disabledContent()
                                           : color.value_or(widgets::scheme().onSurfaceVariant));
}

} // namespace imlui::text
