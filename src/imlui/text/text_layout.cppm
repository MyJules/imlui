// TextLayout: the lines of a paragraph whose parts are in different fonts and sizes, and what is where in it.
//
// The parts are one text: it wraps between words wherever the parts begin and end, by ImGui's own rules
// (ImFont::CalcWordWrapPosition), so a paragraph in one font has the lines text::textLines() gives it. The parts of a
// line share a baseline.
//
// Lines: a line is as high as its font size and the next one starts a line advance (imlui.theme.typography) below it,
// as in text::text. With several sizes in a line, the line reaches as far above and below the baseline as its largest
// part, and two baselines are the mean of their lines' advances apart, or more where the parts would overlap. The
// paragraph's own font counts in every line, so a line of small parts is as high as the others.
//
// Shaped parts. A run the shaper takes (text::shapes(), the textshaping feature: joined emoji, a script that joins) is
// the shaper's: it wraps by its clusters, each as wide as the shaper draws it in the run's line (text::clusterWidths,
// asked once a line of the run when the layout is built), never inside one; each of its fragments is measured, drawn
// and hit as the shaper draws that fragment alone (Shaping::Always), as an editor's line is. Within a fragment the
// shaper puts right-to-left text in its order; the fragments of a line are still left to right. Every other run is
// ImGui's, one glyph per character, and without a shaper all of them are.
//
// Positions are whole pixels down and fractions across, from the layout's top left corner. Offsets are bytes of the
// text, which must be valid UTF-8 (imlui.text.rich_text makes it so) with no NUL in it: they are always at the start
// of a character, and in a shaped run of a cluster. Built once for a text, its fonts and a width; the queries then look
// at a line, never at the whole text.
export module imlui.text.text_layout;

import std;

import imgui;
import imlui.text.shaping;

export namespace imlui::text {

/// A stretch of the text in one font.
struct TextRun {
    std::uint32_t begin = 0, end = 0;
    ImFont* font = nullptr;
    float size = 0.0f;    ///< the font's size in pixels (whole)
    float ascent = 0.0f;  ///< from the line's top to the baseline, pixels (textAscent())
    float advance = 0.0f; ///< from line to line, pixels
    float before = 0.0f;  ///< room before the run's first character and after its last (a background's padding)
    float after = 0.0f;
    std::uint32_t part = 0; ///< the caller's: which part it is
};

/// Where the baseline of `font` is below the top of a line `size` pixels high.
[[nodiscard]] float textAscent(ImFont* font, float size);

class TextLayout {
public:
    struct Line {
        std::uint32_t begin = 0, end = 0; ///< what it shows: without the blanks it wrapped at and the line break
        std::uint32_t next = 0;           ///< where the next line begins
        std::uint32_t fragment = 0, fragments = 0;
        float baseline = 0.0f;
        float above = 0.0f, below = 0.0f; ///< its reach from the baseline
        float x = 0.0f;                   ///< where it starts: aligned in the wrap width, 0 otherwise
        float width = 0.0f;
    };
    /// The part of a run on a line.
    struct Fragment {
        std::uint32_t run = 0;
        std::uint32_t begin = 0, end = 0;
        std::uint32_t line = 0;
        float x = 0.0f;     ///< with the room before it
        float width = 0.0f; ///< with the room around it
        float textX = 0.0f; ///< where its first character is
    };

    /// Lays out `text`, covered by `runs` in order, wrapped at `wrapWidth` pixels (0: at line breaks only), each line
    /// of wrapped text `align` (0..1) of the way into the room the wrap width leaves it, on a whole pixel. `base` is
    /// the paragraph's own font.
    void build(std::string_view text, std::vector<TextRun> runs, const TextRun& base, float wrapWidth,
               float align = 0.0f);

    [[nodiscard]] const std::vector<Line>& lines() const { return m_lines; } ///< at least one
    [[nodiscard]] const std::vector<Fragment>& fragments() const { return m_fragments; }
    [[nodiscard]] const std::vector<TextRun>& runs() const { return m_runs; }
    [[nodiscard]] ImVec2 size() const { return m_size; }

    /// The first line that ends below `y` (its reach, and half of the gap to the next one): the last one past the end.
    [[nodiscard]] std::size_t lineAt(float y) const;
    /// The line that shows the character at `offset`: the later one where a word is cut between two.
    [[nodiscard]] std::size_t lineOf(std::uint32_t offset) const;
    /// The top and bottom of what belongs to `line`: from halfway to the line before it to halfway to the one after.
    [[nodiscard]] std::pair<float, float> band(std::size_t line) const;
    /// Where the character at `offset` starts on `line` (the line's end for an offset past it); in a shaped fragment
    /// the caret's x there (text::caretX).
    [[nodiscard]] float xAt(std::string_view text, std::size_t line, std::uint32_t offset) const;
    /// The offset on `line` closest to `x`: a character's start, in a shaped fragment a cluster's.
    [[nodiscard]] std::uint32_t offsetAt(std::string_view text, std::size_t line, float x) const;
    /// Appends to `out` where [from, to) is drawn on `line`, left to right: from xAt(from) to xAt(to) (the line's end
    /// when `to` is past it), or on a line with a shaped fragment the stretches each fragment draws its part of it in
    /// (text::selectionSpans), touching ones merged.
    void selectionSpans(std::string_view text, std::size_t line, std::uint32_t from, std::uint32_t to,
                        std::vector<XRange>& out) const;
    /// Whether run `run` is the shaper's.
    [[nodiscard]] bool shaped(std::size_t run) const { return run < m_shaped.size() && m_shaped[run] != 0; }

private:
    /// A cluster of a shaped run and its width, while the layout is built.
    struct Cluster {
        std::uint32_t begin = 0, end = 0;
        float width = 0.0f;
    };

    /// Where the line from `begin` wraps, `run` the one its first character is in.
    [[nodiscard]] std::uint32_t wrapAt(std::string_view text, std::uint32_t begin, std::size_t run, float width) const;
    void addLine(std::string_view text, std::uint32_t begin, std::uint32_t end, std::uint32_t next, std::size_t run,
                 const TextRun& base);
    /// Which runs the shaper takes, and their clusters.
    void findShaped(std::string_view text);
    /// The cluster of a shaped run that holds `at`.
    [[nodiscard]] const Cluster* clusterAt(std::uint32_t at) const;
    /// What fragment `f` shows.
    [[nodiscard]] static std::string_view fragmentText(std::string_view text, const Fragment& f) {
        return text.substr(f.begin, f.end - f.begin);
    }

    std::vector<TextRun> m_runs;
    std::vector<Line> m_lines;
    std::vector<Fragment> m_fragments;
    std::vector<char> m_shaped;      ///< each run's: the shaper's; empty when none is
    std::vector<Cluster> m_clusters; ///< the shaped runs', in order, while it is built
    std::vector<float> m_advances;   ///< each line's, while it is built
    ImVec2 m_size{};
};

/// Walks the characters of `font` text at `size` pixels from text[begin] on, up to `end`: calls `f(offset, next,
/// advance)` for each, until it returns false.
template <class F>
void walkText(std::string_view text, std::uint32_t begin, std::uint32_t end, ImFont* font, float size, F&& f) {
    ImFontBaked* baked = font->GetFontBaked(size);
    const float scale = size / baked->Size;
    const char* base = text.data();
    for (std::uint32_t at = begin; at < end;) {
        auto c = static_cast<unsigned int>(static_cast<unsigned char>(base[at]));
        std::uint32_t next = at + 1;
        if (c >= 0x80) next = at + static_cast<std::uint32_t>(ImTextCharFromUtf8(&c, base + at, base + end));
        const float advance = c == '\r' || c == '\n' ? 0.0f : baked->GetCharAdvance(static_cast<ImWchar>(c)) * scale;
        if (!f(at, next, advance)) return;
        at = next;
    }
}

} // namespace imlui::text

module :private;

namespace imlui::text {

namespace {

enum class CharClass { Other, Blank, Punctuation };

/// ImGui's (ImTextInitClassifiers).
CharClass classOf(unsigned int c) {
    switch (c) {
    case ' ':
    case '\t':
    case 0x3000: return CharClass::Blank;
    case '.':
    case ',':
    case ';':
    case '!':
    case '?':
    case '"':
    case 0x3001:
    case 0x3002: return CharClass::Punctuation;
    default: return CharClass::Other;
    }
}

} // namespace

float textAscent(ImFont* font, float size) {
    const ImFontBaked* baked = font->GetFontBaked(size);
    // Rounded as ImGui places the glyphs of a baked font (ImFontAtlas's font_off_y).
    return std::round(std::round(baked->Ascent) * size / baked->Size);
}

std::uint32_t TextLayout::wrapAt(std::string_view text, std::uint32_t begin, std::size_t run, float width) const {
    // ImFontCalcWordWrapPositionEx over several fonts: the same sums in the same order, so one font wraps alike.
    const auto size = static_cast<std::uint32_t>(text.size());
    float lineWidth = 0.0f, blankWidth = 0.0f, wordWidth = 0.0f;
    std::uint32_t wordEnd = begin, at = begin;
    CharClass previous = CharClass::Other;
    ImFontBaked* baked = nullptr;
    float scale = 1.0f;
    std::uint32_t first = 0; // where the line's first character (cluster) ends
    while (at < size) {
        if (!baked || at >= m_runs[run].end) {
            while (at >= m_runs[run].end)
                ++run;
            baked = m_runs[run].font->GetFontBaked(m_runs[run].size);
            scale = m_runs[run].size / baked->Size;
        }
        const TextRun& r = m_runs[run];
        auto c = static_cast<unsigned int>(static_cast<unsigned char>(text[at]));
        std::uint32_t next = at + 1;
        if (c >= 0x80)
            next = at + static_cast<std::uint32_t>(ImTextCharFromUtf8(&c, text.data() + at, text.data() + size));
        if (c == '\n') return at;
        const Cluster* cluster = shaped(run) ? clusterAt(at) : nullptr;
        if (c == '\r' && !cluster) {
            at = next;
            continue;
        }
        float w = 0.0f;
        if (cluster) { // a shaped run's: a whole cluster, as wide as the shaper draws it
            next = cluster->end;
            w = cluster->width;
        } else {
            w = baked->GetCharAdvance(static_cast<ImWchar>(c)) * scale;
        }
        if (first == 0) first = next;
        if (at == r.begin) w += r.before;
        if (next == r.end) w += r.after;
        const CharClass type = classOf(c);
        if (type == CharClass::Blank) {
            if (previous != CharClass::Blank) {
                wordEnd = at;
                lineWidth += wordWidth;
                wordWidth = 0.0f;
            }
            blankWidth += w;
        } else {
            // After punctuation, unless a digit follows (3.14).
            if (previous == CharClass::Punctuation && type != CharClass::Punctuation && !(c >= '0' && c <= '9')) {
                wordEnd = at;
                lineWidth += wordWidth + blankWidth;
                wordWidth = blankWidth = 0.0f;
            }
            wordWidth += w;
        }
        if (wordWidth + blankWidth + lineWidth > width) {
            if (wordWidth + blankWidth > width) break; // a word longer than a line is cut
            return wordEnd;
        }
        previous = type;
        at = next;
    }
    if (at == begin && begin < size) { // not even one character fits
        if (first > begin) return first;
        unsigned int c = 0;
        at += std::max(1u, static_cast<std::uint32_t>(ImTextCharFromUtf8(&c, text.data() + begin, text.data() + size)));
    }
    return at;
}

void TextLayout::findShaped(std::string_view text) {
    m_shaped.clear();
    m_clusters.clear();
    if (!shaper()) return;
    std::vector<ClusterWidth> widths;
    for (std::size_t i = 0; i < m_runs.size(); ++i) {
        const TextRun& r = m_runs[i];
        if (!shapes(r.font, text.substr(r.begin, r.end - r.begin))) continue;
        if (m_shaped.empty()) m_shaped.assign(m_runs.size(), 0);
        m_shaped[i] = 1;
        // Its clusters, a line of it at a time, as the shaper draws that line.
        for (std::uint32_t a = r.begin; a < r.end;) {
            const std::size_t eol = text.substr(0, r.end).find('\n', a);
            const auto b = eol == std::string_view::npos ? r.end : static_cast<std::uint32_t>(eol);
            widths.clear();
            if (b > a) clusterWidths(r.font, r.size, text.substr(a, b - a), widths, Shaping::Always);
            for (std::size_t k = 0; k < widths.size(); ++k) {
                const std::uint32_t end = k + 1 < widths.size() ? a + widths[k + 1].begin : b;
                const std::uint32_t start = a + widths[k].begin;
                if (end > start) m_clusters.push_back({start, end, widths[k].width});
            }
            a = b + 1;
        }
    }
}

const TextLayout::Cluster* TextLayout::clusterAt(std::uint32_t at) const {
    const auto it = std::ranges::upper_bound(m_clusters, at, {}, &Cluster::begin);
    if (it == m_clusters.begin()) return nullptr;
    const Cluster* c = &*std::prev(it);
    return at < c->end ? c : nullptr;
}

void TextLayout::addLine(std::string_view text, std::uint32_t begin, std::uint32_t end, std::uint32_t next,
                         std::size_t run, const TextRun& base) {
    Line line{.begin = begin, .end = end, .next = next, .fragment = static_cast<std::uint32_t>(m_fragments.size())};
    line.above = base.ascent;
    line.below = base.size - base.ascent;
    float advance = base.advance, x = 0.0f;
    const auto reach = [&](const TextRun& r) {
        line.above = std::max(line.above, r.ascent);
        line.below = std::max(line.below, r.size - r.ascent);
        advance = std::max(advance, r.advance);
    };
    if (begin == end && run < m_runs.size()) reach(m_runs[run]); // an empty line: its line break's
    for (; run < m_runs.size() && m_runs[run].begin < end; ++run) {
        const TextRun& r = m_runs[run];
        reach(r);
        Fragment f{.run = static_cast<std::uint32_t>(run),
                   .begin = std::max(begin, r.begin),
                   .end = std::min(end, r.end),
                   .line = static_cast<std::uint32_t>(m_lines.size()),
                   .x = x};
        if (f.begin == r.begin) x += r.before;
        f.textX = x;
        if (shaped(run)) {
            x += textExtent(r.font, r.size, fragmentText(text, f), 0.0f, Shaping::Always).x;
        } else {
            walkText(text, f.begin, f.end, r.font, r.size, [&](std::uint32_t, std::uint32_t, float w) {
                x += w;
                return true;
            });
        }
        if (f.end == r.end) x += r.after;
        f.width = x - f.x;
        m_fragments.push_back(f);
        ++line.fragments;
    }
    line.width = x;
    if (m_lines.empty()) {
        line.baseline = line.above;
    } else {
        const Line& last = m_lines.back();
        line.baseline =
            last.baseline + std::max(std::ceil((m_advances.back() + advance) * 0.5f), last.below + line.above);
    }
    m_size.x = std::max(m_size.x, x);
    m_lines.push_back(line);
    m_advances.push_back(advance);
}

void TextLayout::build(std::string_view text, std::vector<TextRun> runs, const TextRun& base, float wrapWidth,
                       float align) {
    m_runs = std::move(runs);
    m_lines.clear();
    m_fragments.clear();
    m_advances.clear();
    m_size = {};
    findShaped(text);
    const auto size = static_cast<std::uint32_t>(text.size());
    std::size_t run = 0;
    for (std::uint32_t begin = 0; begin < size;) {
        while (run < m_runs.size() && begin >= m_runs[run].end)
            ++run;
        std::uint32_t end = 0, next = 0;
        if (wrapWidth > 0.0f) {
            end = next = wrapAt(text, begin, run, wrapWidth);
            while (next < size && (text[next] == ' ' || text[next] == '\t'))
                ++next;
            // A blank that a mark joins starts its cluster: the next line starts with it.
            if (const Cluster* c = clusterAt(next); c && c->begin < next && c->begin >= end) next = c->begin;
            if (next < size && text[next] == '\n') ++next;
        } else {
            const std::size_t eol = text.find('\n', begin);
            end = eol == std::string_view::npos ? size : static_cast<std::uint32_t>(eol);
            next = std::min(size, end + 1);
        }
        addLine(text, begin, end, next, run, base);
        begin = next;
    }
    if (m_lines.empty()) addLine(text, 0, 0, 0, m_runs.size(), base);
    if (wrapWidth > 0.0f && align > 0.0f) {
        m_size.x = 0.0f;
        for (Line& line : m_lines) {
            line.x = std::floor(std::max(0.0f, wrapWidth - line.width) * align);
            for (std::uint32_t i = line.fragment; i < line.fragment + line.fragments; ++i) {
                m_fragments[i].x += line.x;
                m_fragments[i].textX += line.x;
            }
            m_size.x = std::max(m_size.x, line.x + line.width);
        }
    }
    // The width as ImGui::CalcTextSize rounds it.
    m_size = {std::trunc(m_size.x + 0.99999f), m_lines.back().baseline + m_lines.back().below};
    m_advances = {};
    m_clusters = {};
}

std::pair<float, float> TextLayout::band(std::size_t line) const {
    const Line& l = m_lines[line];
    float top = l.baseline - l.above, bottom = l.baseline + l.below;
    if (line > 0) top = std::floor((m_lines[line - 1].baseline + m_lines[line - 1].below + top) * 0.5f);
    if (line + 1 < m_lines.size())
        bottom = std::floor((bottom + m_lines[line + 1].baseline - m_lines[line + 1].above) * 0.5f);
    return {top, bottom};
}

std::size_t TextLayout::lineAt(float y) const {
    std::size_t lo = 0, hi = m_lines.size() - 1;
    while (lo < hi) {
        const std::size_t mid = (lo + hi) / 2;
        if (band(mid).second > y)
            hi = mid;
        else
            lo = mid + 1;
    }
    return lo;
}

std::size_t TextLayout::lineOf(std::uint32_t offset) const {
    const auto it = std::ranges::upper_bound(m_lines, offset, {}, &Line::begin);
    return it == m_lines.begin() ? 0 : static_cast<std::size_t>(it - m_lines.begin()) - 1;
}

float TextLayout::xAt(std::string_view text, std::size_t line, std::uint32_t offset) const {
    const Line& l = m_lines[line];
    for (std::uint32_t i = l.fragment; i < l.fragment + l.fragments; ++i) {
        const Fragment& f = m_fragments[i];
        if (offset <= f.begin) return f.x;
        if (offset >= f.end) continue;
        const TextRun& r = m_runs[f.run];
        if (shaped(f.run))
            return f.textX + caretX(r.font, r.size, fragmentText(text, f), offset - f.begin, Shaping::Always);
        float x = f.textX;
        walkText(text, f.begin, f.end, r.font, r.size, [&](std::uint32_t at, std::uint32_t, float w) {
            if (at >= offset) return false;
            x += w;
            return true;
        });
        return x;
    }
    return l.x + l.width;
}

std::uint32_t TextLayout::offsetAt(std::string_view text, std::size_t line, float x) const {
    const Line& l = m_lines[line];
    for (std::uint32_t i = l.fragment; i < l.fragment + l.fragments; ++i) {
        const Fragment& f = m_fragments[i];
        if (x >= f.x + f.width) continue;
        const TextRun& r = m_runs[f.run];
        if (shaped(f.run))
            return f.begin + static_cast<std::uint32_t>(
                                 offsetAtX(r.font, r.size, fragmentText(text, f), x - f.textX, Shaping::Always));
        float at = f.textX;
        std::uint32_t found = f.end;
        walkText(text, f.begin, f.end, m_runs[f.run].font, m_runs[f.run].size,
                 [&](std::uint32_t offset, std::uint32_t, float w) {
                     if (x < at + w * 0.5f) {
                         found = offset;
                         return false;
                     }
                     at += w;
                     return true;
                 });
        return found;
    }
    return l.end;
}

void TextLayout::selectionSpans(std::string_view text, std::size_t line, std::uint32_t from, std::uint32_t to,
                                std::vector<XRange>& out) const {
    const Line& l = m_lines[line];
    const auto fragments = std::span{m_fragments}.subspan(l.fragment, l.fragments);
    if (std::ranges::none_of(fragments, [&](const Fragment& f) { return shaped(f.run); })) {
        out.push_back({xAt(text, line, from), to >= l.end ? l.x + l.width : xAt(text, line, to)});
        return;
    }
    // A hair over touching: stretches side by side meet at sums of advances, which may round apart.
    constexpr float touching = 1e-3f;
    const std::size_t first = out.size();
    const auto add = [&](XRange r) {
        if (!(r.max > r.min)) return;
        if (out.size() > first && r.min <= out.back().max + touching && r.max + touching >= out.back().min) {
            out.back().min = std::min(out.back().min, r.min);
            out.back().max = std::max(out.back().max, r.max);
        } else {
            out.push_back(r);
        }
    };
    std::vector<XRange> parts;
    for (const Fragment& f : fragments) {
        const std::uint32_t a = std::max(from, f.begin), b = std::min(to, f.end);
        if (a >= b) continue;
        if (a == f.begin && b == f.end) { // all of it, with the room around it
            add({f.x, f.x + f.width});
            continue;
        }
        if (!shaped(f.run)) {
            add({a == f.begin ? f.x : xAt(text, line, a), b == f.end ? f.x + f.width : xAt(text, line, b)});
            continue;
        }
        const TextRun& r = m_runs[f.run];
        parts.clear();
        text::selectionSpans(r.font, r.size, fragmentText(text, f), a - f.begin, b - f.begin, parts, Shaping::Always);
        for (const XRange& s : parts)
            add({f.textX + s.min, f.textX + s.max});
    }
}

} // namespace imlui::text
