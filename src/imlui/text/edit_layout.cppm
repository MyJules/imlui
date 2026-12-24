// EditLayout: where an editor's text is: its visual lines, the caret, what a point hits and the selection's rectangles,
// for plain text in one font and size that changes on every keystroke and may be long (a TextArea with a megabyte of
// log). No ImGui item and no drawing: the widget draws the lines visibleLines() names.
//
// Paragraphs and lines. The text is cut at its '\n's into paragraphs; a paragraph index (the byte offset of each one's
// start) is rebuilt when the caller's revision number changes, a memchr walk over the text (with a wrap width, only
// over the part that changed, see below). A paragraph is one visual line, or with a wrap width several: it wraps
// between words by ImGui's rules (ImFont::CalcWordWrapPosition), as text::textLines() wraps it, the blanks a line
// wrapped at hanging past its end (they are on the line, not shown). A word longer than the width is cut at a cluster
// boundary (text::clusterStart), at least one cluster a line.
//
// What it costs. Without wrapping, a paragraph is exactly one line, so the line count and the total height need no
// paragraph measured; a paragraph is laid out (its lines and their widths) only when a query asks about it, and kept in
// a cache of at most `cachedParagraphs` paragraphs (the least recently used dropped). With a wrap width, the line count
// needs every paragraph's: they are all counted when the font, the size or the width changes (a walk over the whole
// text, as long as ImGui's measuring of it), and only the counts are kept, the lines of the cached paragraphs. When
// only the text changes (a keystroke, an input method's composition), only the paragraphs it changed are counted
// again: the layout keeps a copy of the text it counted, and the bytes the old and the new text share at their start
// and at their end hold paragraphs (with their line breaks) whose counts stay, those after the change moved by its
// size. So typing in a megabyte of log compares and copies it (memcmp, memcpy) instead of wrapping all of it again.
// size()'s width is the widest line laid out since the text or the measure changed, so without wrapping it grows as
// lines come into view.
//
// Measuring. One place answers how a line measures (the private EditMeasure): the x of an offset on a line, the offset
// closest to an x, the stretches a range is drawn in, and where a line wraps. A paragraph the shaper takes
// (text::shapes(), the textshaping feature) is the shaper's: it wraps at the shaper's text::wordWrapPosition() (as
// text::textLines() wraps a text the shaper takes), and each of its visual lines is shaped alone, as the widget draws
// it (LineRange::shaping, Shaping::Always), for its width, its carets (logical: the caret at an offset is at the
// leading edge of the cluster starting there, see text::Shaper), what an x hits and its selection, which in bidi text
// can be several rectangles on one line. A right-to-left line is still laid out from the left edge. Every other
// paragraph uses ImGui's metrics, one glyph per character. Positions are only at cluster boundaries.
//
// Offsets are bytes of the text, which must be valid UTF-8 with '\n' line breaks and no '\r', under 4 GiB. Positions
// are whole pixels down and fractions across, from the layout's top left: line n's top is n line advances down, its
// text a font size high. Password mode: every cluster measures as one bullet, the offsets staying those of the real
// text, and the text never wraps (as ImGui's InputText: no word wrap with a password) nor is shaped. Main thread only,
// like ImGui.
export module imlui.text.edit_layout;

import std;

import imgui;
import imlui.text.shaping;
import imlui.text.text_layout;

export namespace imlui::text {

class EditLayout {
public:
    /// Which line an offset at a soft wrap is on: it ends one visual line and starts the next. Upstream: the end of the
    /// line before (End on it); Downstream: the start of the next. Anywhere else both mean the one line it is on.
    enum class Affinity : std::uint8_t { Downstream, Upstream };
    /// A caret position: an offset at a cluster boundary, and the side of a soft wrap it is on.
    struct Position {
        std::uint32_t offset = 0;
        Affinity affinity = Affinity::Downstream;
        bool operator==(const Position&) const = default;
    };
    /// How the text measures. Lines are laid out again when the font, the size, the wrap width or the bullet change.
    struct Style {
        ImFont* font = nullptr;
        float size = 0.0f;        ///< the font's size in pixels
        float lineAdvance = 0.0f; ///< from a line's top to the next's, pixels (whole)
        float wrapWidth = 0.0f;   ///< pixels; 0: lines break at '\n' only
        unsigned int bullet = 0;  ///< password mode: the code point every cluster shows as; 0: the text itself
    };
    /// A visual line.
    struct LineRange {
        std::uint32_t begin = 0, end = 0; ///< what it shows: without the blanks it wrapped at and the line break
        std::uint32_t next = 0;           ///< where the next line begins (past the '\n'; the text's size for the last)
        float y = 0.0f;                   ///< its top
        float width = 0.0f;               ///< of what it shows
        /// How to measure and draw lineText() (text::addText's `how`), so it is drawn as it was laid out: Always for a
        /// line of a paragraph the shaper took (its plain lines too), Auto for the others.
        Shaping shaping = Shaping::Auto;
    };
    struct Caret {
        float x = 0.0f, y = 0.0f; ///< its top
        float height = 0.0f;      ///< the font size
    };
    struct Rect {
        ImVec2 min{}, max{};
    };
    /// Lines [first, last).
    struct Lines {
        std::size_t first = 0, last = 0;
    };

    /// How many paragraphs keep their lines at most.
    static constexpr std::size_t cachedParagraphs = 512;

    /// Takes the text to lay out, which must stay valid and unchanged until the next update(). `revision` is the
    /// caller's: a different one says the text changed (the same one with other bytes is a caller's error). Cheap when
    /// nothing changed: call it every frame.
    void update(std::string_view text, std::uint64_t revision, const Style& style);
    /// The next update() lays the whole text out again, whatever changed: for what changes how text measures behind
    /// the same font pointer (the font atlas rebuilt, a new DPI scale). Until then the queries answer as before.
    void invalidate();

    /// The widest line laid out since the text, the font, the size or the wrap width changed, by the total height.
    [[nodiscard]] ImVec2 size() const;
    /// At least one: an empty text, or one ending with '\n', has an empty last line.
    [[nodiscard]] std::size_t lineCount() const;
    /// The visual line `at` is on (an offset past the text: the last).
    [[nodiscard]] std::size_t lineOf(Position at) const;
    [[nodiscard]] LineRange lineRange(std::size_t line) const;
    /// What `line` shows: the text's bytes, or in password mode its bullets (written into `scratch`).
    [[nodiscard]] std::string_view lineText(std::size_t line, std::string& scratch) const;
    [[nodiscard]] Caret caretPos(Position at) const;
    /// The cluster boundary closest to (x, y): on the line under y (the first above it, the last below it), Upstream
    /// at the end of a line that wraps.
    [[nodiscard]] Position offsetAt(float x, float y) const;
    /// Up and Down: the position closest to `desiredX` on the line above / below; from the first line up, the text's
    /// start; from the last line down, its end.
    [[nodiscard]] Position offsetAbove(Position at, float desiredX) const;
    [[nodiscard]] Position offsetBelow(Position at, float desiredX) const;
    /// Page Up / Page Down: as many lines as fit in `height` (at least one) up (negative) or down, stopping at the
    /// first / last line, and from there at the text's start / end.
    [[nodiscard]] Position offsetPaged(Position at, float desiredX, float height) const;
    /// Home and End on the visual line: its start; its end (Upstream where it wraps, the paragraph's end otherwise).
    [[nodiscard]] Position lineStart(Position at) const;
    [[nodiscard]] Position lineEnd(Position at) const;
    /// Appends to `out` rectangles a line advance high for each visual line holding a part of [from, to) and in the
    /// band [yTop, yBottom), left to right on a line: one, or on a shaped line one for each stretch the part is drawn
    /// in (several when it crosses a change of direction); a selected line break adds half a space's width at the
    /// line's right end, as ImGui's InputText shows it.
    void selectionRects(std::uint32_t from, std::uint32_t to, float yTop, float yBottom, std::vector<Rect>& out) const;
    /// The lines in the band [yTop, yBottom): those to draw (lineRange() and lineText() each).
    [[nodiscard]] Lines visibleLines(float yTop, float yBottom) const;

    [[nodiscard]] std::size_t paragraphCount() const { return m_starts.size(); }
    /// How many times a paragraph was measured (laid out, or its lines counted) since this layout was made: the work it
    /// did, for tests and diagnostics.
    [[nodiscard]] std::size_t paragraphsMeasured() const { return m_measured; }

private:
    struct Line {
        std::uint32_t begin = 0, end = 0, next = 0;
        float width = 0.0f;
    };
    struct Paragraph {
        std::vector<Line> lines;
        std::uint64_t used = 0;
        bool shaped = false; ///< the shaper took it
    };
    /// A visual line and what holds it.
    struct LineRef {
        std::size_t line = 0, paragraph = 0;
        const Line* at = nullptr;
        bool last = false;          ///< the paragraph's last line
        bool shaped = false;        ///< its paragraph's
        std::uint32_t caretEnd = 0; ///< the farthest caret offset on it: `next` where it wraps, the paragraph's end
    };

    [[nodiscard]] bool wraps() const;
    [[nodiscard]] std::uint32_t paragraphStart(std::size_t paragraph) const { return m_starts[paragraph]; }
    [[nodiscard]] std::uint32_t paragraphEnd(std::size_t paragraph) const;
    [[nodiscard]] std::size_t paragraphOf(std::uint32_t offset) const;
    [[nodiscard]] std::size_t paragraphOfLine(std::size_t line) const;
    [[nodiscard]] std::size_t firstLine(std::size_t paragraph) const;
    /// The paragraph's lines, laid out now or from the cache.
    [[nodiscard]] const Paragraph& paragraph(std::size_t paragraph) const;
    /// Lays out a paragraph: its line count, and its lines into `out` when given.
    std::size_t layOut(std::size_t paragraph, Paragraph* out) const;
    /// Whether the shaper measures and draws the paragraph.
    [[nodiscard]] bool shaped(std::size_t paragraph) const;
    [[nodiscard]] LineRef lineRef(std::size_t line) const;
    [[nodiscard]] float top(std::size_t line) const;
    [[nodiscard]] float advance() const;
    /// The x of `offset` on the line.
    [[nodiscard]] float xOf(const LineRef& line, std::uint32_t offset) const;
    /// The position on `line` closest to x.
    [[nodiscard]] Position onLine(std::size_t line, float x) const;
    [[nodiscard]] Position moveLines(Position at, float desiredX, std::ptrdiff_t lines) const;
    /// With wrapping, the text changed from `old` (m_starts and m_lines are its) to m_text, the measure the same: the
    /// paragraphs it changed counted again, the others' counts kept.
    void recountEdited(std::string_view old);

    std::string_view m_text;
    std::uint64_t m_revision = 0;
    bool m_built = false;
    Style m_style{};
    std::vector<std::uint32_t> m_starts{0}; ///< each paragraph's first byte
    std::vector<std::uint32_t> m_lines;     ///< with wrapping: each paragraph's first line, then the line count
    std::string m_counted;                  ///< with wrapping: a copy of the text m_lines counts, to find what changed
    mutable std::unordered_map<std::uint32_t, Paragraph> m_cache;
    mutable std::uint64_t m_tick = 0;
    mutable float m_widest = 0.0f;
    mutable std::size_t m_measured = 0;
};

} // namespace imlui::text

module :private;

namespace imlui::text {

namespace {

/// The seam between the layout and how a line of a paragraph measures: offsets are the paragraph's, a line is the
/// bytes [begin, end) it shows and the blanks it wrapped at hang past `end` (up to its caret end). A paragraph the
/// shaper took measures each line as the shaper draws it alone (Shaping::Always), the blanks after it by ImGui's
/// advances; the others by ImGui's metrics (one glyph per character, walkText). Positions are only at cluster
/// boundaries.
class EditMeasure {
public:
    EditMeasure(const EditLayout::Style& style, std::string_view paragraph, bool shaped)
        : m_style{style}, m_paragraph{paragraph}, m_clusters{shaper() != nullptr}, m_shaped{shaped} {
        if (style.bullet != 0) {
            ImFontBaked* baked = style.font->GetFontBaked(style.size);
            m_bulletAdvance = baked->GetCharAdvance(static_cast<ImWchar>(style.bullet)) * style.size / baked->Size;
        }
    }

    /// The width of the line [begin, end).
    [[nodiscard]] float width(std::uint32_t begin, std::uint32_t end) const {
        if (!m_shaped) return plainX(begin, end);
        return textExtent(m_style.font, m_style.size, line(begin, end), 0.0f, Shaping::Always).x;
    }

    /// The x of `offset` (a cluster boundary, at least `begin`) on the line [begin, end).
    [[nodiscard]] float xOf(std::uint32_t begin, std::uint32_t end, std::uint32_t offset) const {
        if (!m_shaped) return plainX(begin, offset);
        if (offset <= end) return caretX(m_style.font, m_style.size, line(begin, end), offset - begin, Shaping::Always);
        return width(begin, end) + plainX(end, offset);
    }

    /// The cluster boundary in [begin, caretEnd] closest to x on the line [begin, end).
    [[nodiscard]] std::uint32_t offsetAt(std::uint32_t begin, std::uint32_t end, std::uint32_t caretEnd,
                                         float x) const {
        if (!m_shaped) return closest(begin, caretEnd, 0.0f, x);
        if (caretEnd > end) {
            // Right of the line, past half its first blank: among the blanks hanging past it (`end` itself is the
            // line's, its caret at the trailing edge of its last cluster).
            if (const float w = width(begin, end); x > w)
                if (const std::uint32_t blank = closest(end, caretEnd, w, x); blank > end) return blank;
        }
        return begin +
               static_cast<std::uint32_t>(offsetAtX(m_style.font, m_style.size, line(begin, end), x, Shaping::Always));
    }

    /// Appends to `out` the stretches [from, to) (within [begin, caretEnd]) of the line [begin, end) is drawn in, left
    /// to right.
    void spans(std::uint32_t begin, std::uint32_t end, std::uint32_t from, std::uint32_t to,
               std::vector<XRange>& out) const {
        if (from >= to) return;
        if (!m_shaped) {
            out.push_back({plainX(begin, from), plainX(begin, to)});
            return;
        }
        const std::size_t first = out.size();
        if (from < end)
            selectionSpans(m_style.font, m_style.size, line(begin, end), from - begin, std::min(to, end) - begin, out,
                           Shaping::Always);
        if (to > end) {
            // The blanks hanging past the line, on its right.
            const float w = width(begin, end);
            const XRange blanks{w + plainX(end, std::max(from, end)), w + plainX(end, to)};
            if (out.size() > first && out.back().max + 1e-3f >= blanks.min)
                out.back().max = std::max(out.back().max, blanks.max);
            else
                out.push_back(blanks);
        }
    }

    /// Where the line from `begin` ends wrapped `width` wide, before the blanks it wraps at: the paragraph's end when
    /// the rest fits, else a cluster boundary at least one cluster on.
    [[nodiscard]] std::uint32_t wrapEnd(std::uint32_t begin, float wrapWidth) const {
        const auto size = static_cast<std::uint32_t>(m_paragraph.size());
        const char* p = m_paragraph.data();
        // A shaped paragraph wraps as text::textLines() wraps a text the shaper takes: every line at the shaper's
        // position (decided once for the paragraph, not by scanning its rest at every line); the others at ImGui's.
        const char* at = m_shaped ? wordWrapPosition(m_style.font, m_style.size, m_paragraph.substr(begin), wrapWidth,
                                                     Shaping::Always)
                                  : m_style.font->CalcWordWrapPosition(m_style.size, p + begin, p + size, wrapWidth);
        const auto end = static_cast<std::uint32_t>(at - p);
        if (end >= size) return size;
        if (end > begin && boundary(end)) return end;
        if (end > begin) {
            if (const auto start = static_cast<std::uint32_t>(clusterStart(m_paragraph, end)); start > begin)
                return start;
        }
        // Nothing fits (or the cut falls in the first cluster): the first cluster.
        std::uint32_t first = size;
        clusters(begin, size, [&](std::uint32_t, std::uint32_t next, float) {
            first = next;
            return false;
        });
        return first;
    }

    /// How many clusters [begin, end) holds.
    [[nodiscard]] std::size_t clusterCount(std::uint32_t begin, std::uint32_t end) const {
        std::size_t n = 0;
        clusters(begin, end, [&](std::uint32_t, std::uint32_t, float) {
            ++n;
            return true;
        });
        return n;
    }

private:
    [[nodiscard]] std::string_view line(std::uint32_t begin, std::uint32_t end) const {
        return m_paragraph.substr(begin, end - begin);
    }

    /// The sum of ImGui's advances of [begin, offset) (bullets in password mode).
    [[nodiscard]] float plainX(std::uint32_t begin, std::uint32_t offset) const {
        float x = 0.0f;
        clusters(begin, offset, [&](std::uint32_t, std::uint32_t, float w) {
            x += w;
            return true;
        });
        return x;
    }

    /// The cluster boundary in [begin, end] closest to x by ImGui's advances, `begin` being at x0.
    [[nodiscard]] std::uint32_t closest(std::uint32_t begin, std::uint32_t end, float x0, float x) const {
        std::uint32_t found = end;
        float at = x0;
        clusters(begin, end, [&](std::uint32_t offset, std::uint32_t, float w) {
            if (x < at + w * 0.5f) {
                found = offset;
                return false;
            }
            at += w;
            return true;
        });
        return found;
    }

    [[nodiscard]] bool boundary(std::uint32_t at) const {
        if (at >= m_paragraph.size()) return true;
        if ((static_cast<unsigned char>(m_paragraph[at]) & 0xC0) == 0x80) return false;
        return !m_clusters || clusterStart(m_paragraph, at) == at;
    }

    /// Calls f(begin, end, advance) for each cluster of [begin, end), until it returns false.
    template <class F>
    void clusters(std::uint32_t begin, std::uint32_t end, F&& f) const {
        std::uint32_t start = begin;
        float advance = 0.0f;
        bool going = true;
        const bool password = m_style.bullet != 0;
        walkText(m_paragraph, begin, end, m_style.font, m_style.size, [&](std::uint32_t at, std::uint32_t, float w) {
            if (at != start && boundary(at)) {
                if (!f(start, at, password ? m_bulletAdvance : advance)) {
                    going = false;
                    return false;
                }
                start = at;
                advance = 0.0f;
            }
            advance += w;
            return true;
        });
        if (going && start < end) f(start, end, password ? m_bulletAdvance : advance);
    }

    const EditLayout::Style& m_style;
    std::string_view m_paragraph;
    bool m_clusters = false; ///< a shaper is set: clusters are its (text::clusterStart), not code points
    bool m_shaped = false;   ///< the shaper measures the paragraph
    float m_bulletAdvance = 0.0f;
};

bool editMeasureChanged(const EditLayout::Style& a, const EditLayout::Style& b) {
    return a.font != b.font || a.size != b.size || a.wrapWidth != b.wrapWidth || a.bullet != b.bullet;
}

/// Compared a block at a time (memcmp), then a byte at a time where the block differs.
constexpr std::size_t editCompareBlock = 256;

/// How many bytes `a` and `b` share at their start.
std::size_t editCommonStart(std::string_view a, std::string_view b) {
    const std::size_t n = std::min(a.size(), b.size());
    std::size_t at = 0;
    while (at + editCompareBlock <= n && std::memcmp(a.data() + at, b.data() + at, editCompareBlock) == 0)
        at += editCompareBlock;
    while (at < n && a[at] == b[at])
        ++at;
    return at;
}

/// How many bytes `a` and `b` share at their end, at most `most` (at most the shorter's size).
std::size_t editCommonEnd(std::string_view a, std::string_view b, std::size_t most) {
    std::size_t at = 0;
    while (at + editCompareBlock <= most &&
           std::memcmp(a.data() + (a.size() - at - editCompareBlock), b.data() + (b.size() - at - editCompareBlock),
                       editCompareBlock) == 0)
        at += editCompareBlock;
    while (at < most && a[a.size() - 1 - at] == b[b.size() - 1 - at])
        ++at;
    return at;
}

} // namespace

void EditLayout::invalidate() { m_built = false; }

void EditLayout::update(std::string_view text, std::uint64_t revision, const Style& style) {
    const bool textChanged = !m_built || revision != m_revision;
    const bool measureChanged = editMeasureChanged(style, m_style);
    // Only the text changed since the last update laid it out: what it didn't change keeps its line counts.
    const bool edited = m_built && textChanged && !measureChanged;
    m_text = text;
    m_style = style;
    m_revision = revision;
    m_built = true;
    if (!textChanged && !measureChanged) return;
    m_cache.clear();
    m_widest = 0.0f;
    if (edited && wraps()) {
        // The last update wrapped too (the same measure), so m_counted, m_starts and m_lines are the old text's.
        recountEdited(m_counted);
        m_counted.assign(text);
        return;
    }
    if (textChanged) {
        m_starts.clear();
        m_starts.push_back(0);
        for (std::size_t at = text.find('\n'); at != std::string_view::npos; at = text.find('\n', at + 1))
            m_starts.push_back(static_cast<std::uint32_t>(at + 1));
    }
    m_lines.clear();
    if (!wraps()) {
        m_counted = std::string{}; // its memory too: only wrapping needs it
        return;
    }
    m_lines.reserve(m_starts.size() + 1);
    std::uint32_t count = 0;
    for (std::size_t p = 0; p < m_starts.size(); ++p) {
        m_lines.push_back(count);
        count += static_cast<std::uint32_t>(layOut(p, nullptr));
    }
    m_lines.push_back(count);
    m_counted.assign(text);
}

void EditLayout::recountEdited(std::string_view old) {
    const std::string_view now = m_text;
    const std::size_t start = editCommonStart(old, now);
    const std::size_t end = editCommonEnd(old, now, std::min(old.size(), now.size()) - start);
    // The change: old [start, oldTail) became now [start, newTail).
    const std::size_t oldTail = old.size() - end, newTail = now.size() - end;
    // The paragraphs before it, [0, first): each with its line break in the shared start (paragraph i + 1 starts at
    // or before `start`). Paragraph `first` starts there too, the first changed.
    const auto first = static_cast<std::size_t>(std::ranges::upper_bound(m_starts, static_cast<std::uint32_t>(start)) -
                                                m_starts.begin()) -
                       1;
    // The paragraphs after it, [after, old count): the line break before each, its bytes and its end in the shared end.
    const auto after =
        std::max(first + 1, static_cast<std::size_t>(std::lower_bound(m_starts.begin() + 1, m_starts.end(),
                                                                      static_cast<std::uint32_t>(oldTail + 1)) -
                                                     m_starts.begin()));
    const auto moved = [&](std::uint32_t oldStart) {
        return static_cast<std::uint32_t>(newTail + (oldStart - oldTail));
    };
    const std::size_t oldCount = m_starts.size();
    std::vector<std::uint32_t> starts(m_starts.begin(), m_starts.begin() + static_cast<std::ptrdiff_t>(first + 1));
    // The changed paragraphs' line breaks: up to the one before the first paragraph after the change (else the end).
    const std::size_t limit = after < oldCount ? moved(m_starts[after]) - 1 : now.size();
    for (std::size_t at = now.find('\n', starts.back()); at != std::string_view::npos && at < limit;
         at = now.find('\n', at + 1))
        starts.push_back(static_cast<std::uint32_t>(at + 1));
    const std::size_t changedEnd = starts.size();
    for (std::size_t p = after; p < oldCount; ++p)
        starts.push_back(moved(m_starts[p]));
    m_starts = std::move(starts);

    const std::vector<std::uint32_t> oldLines = std::move(m_lines);
    m_lines.assign(oldLines.begin(), oldLines.begin() + static_cast<std::ptrdiff_t>(first));
    m_lines.reserve(m_starts.size() + 1);
    std::uint32_t count = oldLines[first];
    for (std::size_t p = first; p < changedEnd; ++p) {
        m_lines.push_back(count);
        count += static_cast<std::uint32_t>(layOut(p, nullptr));
    }
    for (std::size_t p = after; p < oldCount; ++p) {
        m_lines.push_back(count);
        count += oldLines[p + 1] - oldLines[p];
    }
    m_lines.push_back(count);
}

bool EditLayout::wraps() const { return m_style.wrapWidth > 0.0f && m_style.bullet == 0; }

std::uint32_t EditLayout::paragraphEnd(std::size_t paragraph) const {
    return paragraph + 1 < m_starts.size() ? m_starts[paragraph + 1] - 1 : static_cast<std::uint32_t>(m_text.size());
}

std::size_t EditLayout::paragraphOf(std::uint32_t offset) const {
    const auto it = std::ranges::upper_bound(m_starts, offset);
    return static_cast<std::size_t>(it - m_starts.begin()) - 1;
}

std::size_t EditLayout::paragraphOfLine(std::size_t line) const {
    if (!wraps()) return line;
    const auto it = std::ranges::upper_bound(m_lines.begin(), m_lines.end() - 1, line);
    return static_cast<std::size_t>(it - m_lines.begin()) - 1;
}

std::size_t EditLayout::firstLine(std::size_t paragraph) const { return wraps() ? m_lines[paragraph] : paragraph; }

std::size_t EditLayout::lineCount() const { return wraps() ? m_lines.back() : m_starts.size(); }

float EditLayout::advance() const { return std::max(1.0f, m_style.lineAdvance); }

float EditLayout::top(std::size_t line) const {
    return static_cast<float>(std::floor(static_cast<double>(line) * static_cast<double>(advance())));
}

bool EditLayout::shaped(std::size_t paragraph) const {
    const std::uint32_t base = paragraphStart(paragraph);
    return m_style.bullet == 0 && shapes(m_style.font, m_text.substr(base, paragraphEnd(paragraph) - base));
}

std::size_t EditLayout::layOut(std::size_t paragraph, Paragraph* out) const {
    ++m_measured;
    const std::uint32_t base = paragraphStart(paragraph), size = paragraphEnd(paragraph) - base;
    const std::uint32_t after =
        paragraph + 1 < m_starts.size() ? m_starts[paragraph + 1] : static_cast<std::uint32_t>(m_text.size());
    const bool isShaped = shaped(paragraph);
    if (out) out->shaped = isShaped;
    const EditMeasure measure{m_style, m_text.substr(base, size), isShaped};
    if (!wraps()) {
        if (out)
            out->lines.push_back({.begin = base, .end = base + size, .next = after, .width = measure.width(0, size)});
        return 1;
    }
    const std::string_view text = m_text.substr(base, size);
    std::size_t count = 0;
    for (std::uint32_t begin = 0;;) {
        const std::uint32_t end = measure.wrapEnd(begin, m_style.wrapWidth);
        std::uint32_t next = end;
        while (next < size && (text[next] == ' ' || text[next] == '\t'))
            ++next;
        // A blank that a mark joins starts its cluster: the next line starts with it.
        if (next > end && next < size) next = std::max(end, static_cast<std::uint32_t>(clusterStart(text, next)));
        // Blanks a line wrapped at that run to the paragraph's end start no line: they hang past this one's end.
        const bool last = next >= size;
        if (out)
            out->lines.push_back({.begin = base + begin,
                                  .end = base + end,
                                  .next = last ? after : base + next,
                                  .width = measure.width(begin, end)});
        ++count;
        if (last) return count;
        begin = next;
    }
}

const EditLayout::Paragraph& EditLayout::paragraph(std::size_t index) const {
    const auto key = static_cast<std::uint32_t>(index);
    if (const auto it = m_cache.find(key); it != m_cache.end()) {
        it->second.used = ++m_tick;
        return it->second;
    }
    if (m_cache.size() >= cachedParagraphs) {
        // Drops the least recently used: a query holds only the paragraphs it touched last.
        const auto oldest = std::ranges::min_element(m_cache, {}, [](const auto& e) { return e.second.used; });
        m_cache.erase(oldest);
    }
    Paragraph& p = m_cache[key];
    layOut(index, &p);
    for (const Line& line : p.lines)
        m_widest = std::max(m_widest, line.width);
    p.used = ++m_tick;
    return p;
}

EditLayout::LineRef EditLayout::lineRef(std::size_t line) const {
    line = std::min(line, lineCount() - 1);
    const std::size_t p = paragraphOfLine(line);
    const Paragraph& par = paragraph(p);
    const std::size_t index = std::min(line - firstLine(p), par.lines.size() - 1);
    LineRef ref{.line = line,
                .paragraph = p,
                .at = &par.lines[index],
                .last = index + 1 == par.lines.size(),
                .shaped = par.shaped};
    ref.caretEnd = ref.last ? paragraphEnd(p) : ref.at->next;
    return ref;
}

ImVec2 EditLayout::size() const { return {m_widest, top(lineCount() - 1) + m_style.size}; }

std::size_t EditLayout::lineOf(Position at) const {
    const std::uint32_t offset = std::min(at.offset, static_cast<std::uint32_t>(m_text.size()));
    const std::size_t p = paragraphOf(offset);
    if (!wraps()) return p;
    const std::vector<Line>& lines = paragraph(p).lines;
    auto index = static_cast<std::size_t>(std::ranges::upper_bound(lines, offset, {}, &Line::begin) - lines.begin());
    index = index == 0 ? 0 : index - 1;
    if (index > 0 && at.affinity == Affinity::Upstream && lines[index].begin == offset) --index;
    return firstLine(p) + index;
}

EditLayout::LineRange EditLayout::lineRange(std::size_t line) const {
    const LineRef ref = lineRef(line);
    return {.begin = ref.at->begin,
            .end = ref.at->end,
            .next = ref.at->next,
            .y = top(ref.line),
            .width = ref.at->width,
            .shaping = ref.shaped ? Shaping::Always : Shaping::Auto};
}

std::string_view EditLayout::lineText(std::size_t line, std::string& scratch) const {
    const LineRef ref = lineRef(line);
    const std::string_view shown = m_text.substr(ref.at->begin, ref.at->end - ref.at->begin);
    if (m_style.bullet == 0) return shown;
    const std::uint32_t base = paragraphStart(ref.paragraph);
    const EditMeasure measure{m_style, m_text.substr(base, paragraphEnd(ref.paragraph) - base), false};
    std::array<char, 5> bullet{};
    const auto bytes = static_cast<std::size_t>(ImTextCharToUtf8(bullet.data(), m_style.bullet));
    scratch.clear();
    for (std::size_t n = measure.clusterCount(ref.at->begin - base, ref.at->end - base); n > 0; --n)
        scratch.append(bullet.data(), bytes);
    return scratch;
}

float EditLayout::xOf(const LineRef& line, std::uint32_t offset) const {
    const std::uint32_t base = paragraphStart(line.paragraph);
    const EditMeasure measure{m_style, m_text.substr(base, paragraphEnd(line.paragraph) - base), line.shaped};
    offset = std::clamp(offset, line.at->begin, line.caretEnd);
    return measure.xOf(line.at->begin - base, line.at->end - base, offset - base);
}

EditLayout::Caret EditLayout::caretPos(Position at) const {
    const LineRef ref = lineRef(lineOf(at));
    return {.x = xOf(ref, at.offset), .y = top(ref.line), .height = m_style.size};
}

EditLayout::Position EditLayout::onLine(std::size_t line, float x) const {
    const LineRef ref = lineRef(line);
    const std::uint32_t base = paragraphStart(ref.paragraph);
    const EditMeasure measure{m_style, m_text.substr(base, paragraphEnd(ref.paragraph) - base), ref.shaped};
    const std::uint32_t offset =
        base + measure.offsetAt(ref.at->begin - base, ref.at->end - base, ref.caretEnd - base, x);
    return {.offset = offset,
            .affinity = offset == ref.caretEnd && !ref.last ? Affinity::Upstream : Affinity::Downstream};
}

EditLayout::Position EditLayout::offsetAt(float x, float y) const {
    const double line = std::floor(static_cast<double>(y) / static_cast<double>(advance()));
    const auto last = static_cast<double>(lineCount() - 1);
    return onLine(static_cast<std::size_t>(std::clamp(line, 0.0, last)), x);
}

EditLayout::Position EditLayout::moveLines(Position at, float desiredX, std::ptrdiff_t lines) const {
    const auto from = static_cast<std::ptrdiff_t>(lineOf(at));
    const std::ptrdiff_t to = std::clamp(from + lines, std::ptrdiff_t{0}, static_cast<std::ptrdiff_t>(lineCount()) - 1);
    if (lines == 0) return at;
    if (to == from) return {.offset = lines < 0 ? 0u : static_cast<std::uint32_t>(m_text.size())};
    return onLine(static_cast<std::size_t>(to), desiredX);
}

EditLayout::Position EditLayout::offsetAbove(Position at, float desiredX) const { return moveLines(at, desiredX, -1); }

EditLayout::Position EditLayout::offsetBelow(Position at, float desiredX) const { return moveLines(at, desiredX, 1); }

EditLayout::Position EditLayout::offsetPaged(Position at, float desiredX, float height) const {
    if (height == 0.0f) return at;
    const auto lines = std::max<std::ptrdiff_t>(1, static_cast<std::ptrdiff_t>(std::abs(height) / advance()));
    return moveLines(at, desiredX, height < 0.0f ? -lines : lines);
}

EditLayout::Position EditLayout::lineStart(Position at) const { return {.offset = lineRef(lineOf(at)).at->begin}; }

EditLayout::Position EditLayout::lineEnd(Position at) const {
    const LineRef ref = lineRef(lineOf(at));
    return {.offset = ref.caretEnd, .affinity = ref.last ? Affinity::Downstream : Affinity::Upstream};
}

void EditLayout::selectionRects(std::uint32_t from, std::uint32_t to, float yTop, float yBottom,
                                std::vector<Rect>& out) const {
    const auto size = static_cast<std::uint32_t>(m_text.size());
    from = std::min(from, size);
    to = std::min(to, size);
    if (from > to) std::swap(from, to);
    if (from == to) return;
    const Lines band = visibleLines(yTop, yBottom);
    const std::size_t first = std::max(band.first, lineOf({.offset = from}));
    const std::size_t last = std::min(band.last, lineOf({.offset = to, .affinity = Affinity::Upstream}) + 1);
    if (first >= last) return;
    // ImGui's (InputTextEx): half a space, in whole pixels.
    ImFontBaked* baked = m_style.font->GetFontBaked(m_style.size);
    const float eolWidth = std::trunc(baked->GetCharAdvance(' ') * m_style.size / baked->Size * 0.5f);
    std::vector<XRange> spans;
    for (std::size_t line = first; line < last; ++line) {
        const LineRef ref = lineRef(line);
        const std::uint32_t base = paragraphStart(ref.paragraph);
        const EditMeasure measure{m_style, m_text.substr(base, paragraphEnd(ref.paragraph) - base), ref.shaped};
        const std::uint32_t begin = ref.at->begin - base, end = ref.at->end - base;
        spans.clear();
        measure.spans(begin, end, std::max(from, ref.at->begin) - base, std::min(to, ref.caretEnd) - base, spans);
        if (ref.last && to > ref.caretEnd) {
            // Its line break is selected: at the line's right end.
            const float right = std::max(measure.width(begin, end), measure.xOf(begin, end, ref.caretEnd - base));
            if (!spans.empty() && spans.back().max + 1e-3f >= right)
                spans.back().max = std::max(spans.back().max, right) + eolWidth;
            else
                spans.push_back({right, right + eolWidth});
        }
        const float y = top(line);
        for (const XRange& s : spans)
            if (s.max > s.min) out.push_back({.min = {s.min, y}, .max = {s.max, y + advance()}});
    }
}

EditLayout::Lines EditLayout::visibleLines(float yTop, float yBottom) const {
    // Line n is in the band when its top is above yBottom and its bottom (a font size or a line advance down) below
    // yTop.
    const auto adv = static_cast<double>(advance());
    const double height = std::max(adv, static_cast<double>(m_style.size));
    const auto count = static_cast<double>(lineCount());
    const double first = std::clamp(std::floor((static_cast<double>(yTop) - height) / adv) + 1.0, 0.0, count);
    const double last = std::clamp(std::ceil(static_cast<double>(yBottom) / adv), first, count);
    return {static_cast<std::size_t>(first), static_cast<std::size_t>(last)};
}

} // namespace imlui::text
