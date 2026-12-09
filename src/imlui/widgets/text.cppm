// Text, standalone icons, tooltips and dividers.
export module imlui.widgets.text;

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
import imlui.widgets.text_overhang;

export namespace imlui::md {

/// Text in a Material type style. `wrap` wraps it at the layout box's right edge; `align` (0..1) positions unwrapped
/// text in the available width. Text of several lines (wrapped, or with line breaks) spaces them by lineAdvance(), the
/// type scale's line height (bodyMedium: 20dp lines of 14dp text); one line is as high as its font size.
/// `cache`, when given, keeps the lines of wrapping text between frames (the caller clears it when `s` changes).
class WrapCache;
void text(std::string_view s, TextStyle style, std::optional<Color> color = std::nullopt, bool wrap = false,
          float align = 0.0f, WrapCache* cache = nullptr);
/// The size text() takes with the same arguments where `maxWidth` is available at the cursor (wrapping text wraps
/// at it; aligned text is offset in it, so it is as wide as its offset and its line). nullopt for unwrapped text too
/// long to measure cheaply (ImGui lays it out another way) and for wrapping text in an auto-sized window's box (it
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
/// line; empty text is one empty line.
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

/// The height of `lines` lines of the current font's text spaced by `advance` pixels: a line's height (the font
/// size), plus `advance` for each line after the first.
[[nodiscard]] float linesHeight(int lines, float advance);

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

/// Plain tooltip (inverseSurface) for the last item. None for an empty text, or inside an inert scope
/// (md::beginInert: an exiting element).
void tooltip(std::string_view s);

/// 1dp outlineVariant line across `width` (0: the available width).
void divider(float insetStart = 0.0f, float insetEnd = 0.0f, float width = 0.0f);
/// The size of divider() `width` wide.
[[nodiscard]] ImVec2 dividerSize(float width);

} // namespace imlui::md

module :private;

namespace imlui::md {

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

/// Draws `lines` `advance` pixels apart from `pos` (the current font and text color), skipping those out of the clip
/// rect.
void drawLines(const std::vector<std::string_view>& lines, ImVec2 pos, float advance) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* f = ImGui::GetFont();
    const float size = ImGui::GetFontSize();
    const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
    const ImVec4 clip = dl->_CmdHeader.ClipRect;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const float y = pos.y + advance * static_cast<float>(i);
        if (y + size < clip.y) continue;
        if (y > clip.w) break;
        const std::string_view l = lines[i];
        if (!l.empty()) dl->AddText(f, size, {pos.x, y}, col, l.data(), l.data() + l.size());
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
    l.extent = ImGui::CalcTextSize(s.data(), s.data() + s.size(), false, wrapWidth);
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
    // Lines spaced wider than ImGui's (the type scale's line heights): laid out and drawn here, line by line. Text over
    // 2000 bytes that doesn't wrap keeps ImGui's lines (ImGui lays it out lazily, a line at a time).
    if (leading > 0.0f && (wrap || (s.size() <= 2000 && s.find('\n') != std::string_view::npos))) {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float wrapWidth =
            wrap ? std::max(1.0f, layout::textWrapPos() + window->Pos.x - window->Scroll.x - p.x) : 0.0f;
        const WrapCache::Laid* laid = cache && wrap ? &cache->lay(s, wrapWidth) : nullptr;
        const std::vector<std::string_view> own = laid ? std::vector<std::string_view>{} : textLines(s, wrapWidth);
        const std::vector<std::string_view>& lines = laid ? laid->lines : own;
        if (lines.size() > 1) {
            const ImVec2 size =
                laid ? laid->extent : ImGui::CalcTextSize(s.data(), s.data() + s.size(), false, wrapWidth);
            const float off = align > 0.0f && !wrap ? alignOffset(size.x, layout::availableWidth(), align) : 0.0f;
            const float h = linesHeight(static_cast<int>(lines.size()), ImGui::GetFontSize() + leading);
            if (!window->SkipItems) {
                const float y = p.y + window->DC.CurrLineTextBaseOffset;
                const TextOverhangScope overhang{lineOverhang(style), y, y + h};
                drawLines(lines, {p.x + off, y}, ImGui::GetFontSize() + leading);
            }
            ImGui::Dummy({off + size.x, h});
            if (color) ImGui::PopStyleColor();
            return;
        }
    }
    // Unwrapped text stays on one line even in a box that mirrors its edge as ImGui's wrap position.
    ImGui::PushTextWrapPos(wrap ? layout::textWrapPos() : -1.0f);
    if (align > 0.0f && !wrap) {
        const float w = ImGui::CalcTextSize(s.data(), s.data() + s.size()).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + alignOffset(w, layout::availableWidth(), align));
    }
    {
        const float y = ImGui::GetCursorScreenPos().y + ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset;
        const TextOverhangScope overhang{lineOverhang(style), y, y + ImGui::GetFontSize()};
        ImGui::TextUnformatted(s.data(), s.data() + s.size());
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
                                : ImGui::CalcTextSize(s.data(), s.data() + s.size(), false,
                                                      wrap ? std::max(1.0f, maxWidth) : 0.0f);
    const float leading = extraLeading(style);
    if (leading > 0.0f && (wrap || s.find('\n') != std::string_view::npos)) {
        // As text() draws it: ImGui's lines (CalcTextSize's height is one font size a line) spaced wider.
        const auto lines = static_cast<int>(std::lround(size.y / std::max(1.0f, ImGui::GetFontSize())));
        if (lines > 1) size.y = linesHeight(lines, ImGui::GetFontSize() + leading);
    }
    if (align > 0.0f && !wrap) size.x += alignOffset(size.x, maxWidth, align);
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
    while (p < end) {
        if (wrapWidth > 0.0f) {
            if (!eol) eol = f->CalcWordWrapPosition(size, p, end, wrapWidth);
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
    if (p > start || lines.empty()) lines.emplace_back(start, static_cast<std::size_t>(p - start));
    return lines;
}

float linesHeight(int lines, float advance) {
    return ImGui::GetFontSize() + advance * static_cast<float>(std::max(0, lines - 1));
}

ImVec2 textInSize(std::string_view s, TextStyle style, float width) {
    FontScope fs{style};
    float h = ImGui::CalcTextSize(s.data(), s.data() + s.size()).y;
    if (const float leading = extraLeading(style); leading > 0.0f && s.find('\n') != std::string_view::npos) {
        const auto lines = static_cast<int>(std::lround(h / std::max(1.0f, ImGui::GetFontSize())));
        h = linesHeight(lines, ImGui::GetFontSize() + leading);
    }
    return {std::max(0.0f, width), h};
}

void textIn(std::string_view s, TextStyle style, std::optional<Color> color, float width, float align) {
    FontScope fs{style};
    const char* begin = s.data();
    const char* end = begin + s.size();
    const ImVec2 text = ImGui::CalcTextSize(begin, end);
    const bool multiline = s.find('\n') != std::string_view::npos;
    const float leading = multiline ? extraLeading(style) : 0.0f;
    const ImVec2 box{std::max(0.0f, width), textInSize(s, style, width).y};
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(box);
    const ImVec2 min{p.x + alignOffset(text.x, box.x, align), p.y};
    const ImVec2 max{p.x + box.x, p.y + box.y};
    if (s.empty() || !rectVisible(ImGui::GetWindowDrawList(), p, max)) return;
    if (color) ImGui::PushStyleColor(ImGuiCol_Text, color->vec4());
    // Clipped to the box's width only: its height is the text's, whose letters reach outside it.
    const TextOverhangScope overhang{lineOverhang(style), p.y, max.y};
    const float over = lineOverhang(style);
    ImGui::PushClipRect({p.x, p.y - over}, {max.x, max.y + over}, true);
    const bool tooLong = !multiline && text.x > box.x;
    const std::string cut = tooLong ? fitText(style, s, box.x) : std::string{};
    drawLines(textLines(tooLong ? std::string_view{cut} : s, 0.0f), min, ImGui::GetFontSize() + leading);
    ImGui::PopClipRect();
    if (color) ImGui::PopStyleColor();
}

ImVec2 textBlockSize(std::string_view s, TextStyle style, float wrapWidth) {
    const FontScope fs{style};
    const float w = ImGui::CalcTextSize(s.data(), s.data() + s.size(), false, wrapWidth).x;
    const auto lines = static_cast<int>(textLines(s, wrapWidth).size());
    return {w, linesHeight(lines, ImGui::GetFontSize() + extraLeading(style))};
}

void textBlock(std::string_view s, TextStyle style, float wrapWidth) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(textBlockSize(s, style, wrapWidth));
    const FontScope fs{style};
    drawLines(textLines(s, wrapWidth), p, ImGui::GetFontSize() + extraLeading(style));
}

ImVec2 iconSize(float size) {
    const float px = dp(size);
    const float side = px > 0.0f ? std::min(px, maxIconPixels) : 0.0f; // also NaN
    return {side, side};
}

void icon(std::string_view name, float size, std::optional<Color> color) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 box = iconSize(size);
    ImGui::Dummy(box);
    drawIcon(ImGui::GetWindowDrawList(), name, {p.x + box.x * 0.5f, p.y + box.y * 0.5f}, size,
             itemDisabled() ? disabledContent() : color.value_or(scheme().onSurfaceVariant));
}

void tooltip(std::string_view s) {
    // Not inside an inert scope: an exiting element (or one inside it) is going, and its disabled item flag would not
    // stop the hover test, which allows disabled items.
    if (inertDepth() != 0 || s.empty()) return;
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        // Hovered but the tooltip delay hasn't passed: keep frames coming until it shows.
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) requestFrameAfter(0.1);
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_PopupBg, scheme().inverseSurface.vec4());
    ImGui::PushStyleColor(ImGuiCol_Text, scheme().inverseOnSurface.vec4());
    const ImVec2 pad{dp(8), dp(4)};
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, dp(shape().extraSmall));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    {
        // At the element, not the mouse: centered 4dp above it (below without room), as Material's plain tooltip.
        const ImVec2 text = textBlockSize(s, TextStyle::BodySmall);
        placeTooltip({text.x + 2.0f * pad.x, text.y + 2.0f * pad.y}, true, dp(4));
    }
    ImGui::BeginTooltip();
    textBlock(s, TextStyle::BodySmall);
    ImGui::EndTooltip();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

ImVec2 dividerSize(float width) { return {width, dp(1)}; }

void divider(float insetStart, float insetEnd, float width) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = width > 0.0f ? width : layout::availableWidth();
    ImGui::Dummy(dividerSize(w));
    hLine(ImGui::GetWindowDrawList(), p.x + dp(insetStart), p.x + w - dp(insetEnd), p.y, scheme().outlineVariant,
          dp(1));
}

} // namespace imlui::md
