// RichText: a paragraph of differently looking parts (TextSpan) with links, whose text can be selected and copied.
//
// One object per paragraph, kept by its element: it keeps the text, its layout (imlui.text.text_layout) and the
// selection. The layout is built when the text, a font, a size or the width changed; a frame looks only at the lines in
// view and the links, so a long text costs what its visible lines do.
//
// Links are ImGui items (Tab, Space or Enter; one for a link however many lines it is on): the pointer is over one only
// over its words, not over the box around all its lines.
//
// Selecting: a press on the text starts it, a drag extends it by characters, after a double click by words, after a
// triple click by paragraphs; Shift + click and Shift + arrows (Home, End; with Ctrl: words, the text's ends) move its
// end. The press is yielded to a clickable element around the text (imlui.runtime.press_yield), and a press on a link
// is the link's: a drag takes it back. Under a finger a drag scrolls, and a long press selects a word (then a drag
// extends the selection by words). One text in the app has a selection at a time, and a click elsewhere takes it away
// once it is over: the click's handler still finds it. A character here is a cluster of its part (text::clusterStart:
// with the textshaping feature a joined emoji is one; a code point without it), so a selection, a key, a word and the
// ellipsis's cut never split one. Main thread only.
export module imlui.text.rich_text;

import std;

import imgui;
import imlui.color;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;
import imlui.runtime.press_yield;
import imlui.runtime.touch_scroll;
import imlui.theme.dpi;
import imlui.theme.font_face_scope;
import imlui.theme.font_library;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.skin.registry;
import imlui.widgets.common;
import imlui.text.shaping;
import imlui.text.text_layout;
import imlui.text.text_overhang;
import imlui.text.text_span;

export namespace imlui::text {

class RichText {
public:
    /// The paragraph's look, in the fonts of the scope (FontFaceScope, TextSizeScope).
    struct Options {
        TextStyle style = TextStyle::BodyLarge;
        std::optional<Color> color; ///< unset: ImGui's text color
        Color link;
        /// Wraps at this many pixels; 0: at line breaks only.
        float wrapWidth = 0.0f;
        /// The width of a box the text is in, whatever it says: a line longer than it is cut with an ellipsis, several
        /// lines are clipped. Not with wrapWidth.
        std::optional<float> box;
        /// 0..1: where the text is in `available` (or the box), when it leaves room; with `wrapWidth`, where each
        /// line is in it.
        float align = 0.0f;
        float available = 0.0f; ///< pixels
        bool selectable = false;
        bool menuOpen = false; ///< the text's context menu is open: a click in it keeps the selection
        /// Shown in a terminal's characters: a background has no room around its part, which would be a cell more.
        bool characters = false;
    };
    /// What the user did with it on this frame.
    struct Events {
        std::optional<std::string> link; ///< the target of the link chosen
        std::optional<ImVec2> menu;      ///< a context menu was asked for, here
    };

    /// The text: its parts. A selection stays when the text up to its end does (a log that grows), else it is gone.
    void set(std::vector<TextSpan> spans);

    /// The size draw() takes.
    [[nodiscard]] ImVec2 size(const Options& o);
    /// Draws the text at the cursor, an item of size().
    Events draw(const Options& o);
    /// Draws the text with its top left at `at` in the current window, without an item: what a skin draws in a
    /// control of its own (text::SpanLine). Its links look like links but aren't tracked, and nothing is selected.
    void paintAt(ImVec2 at, const Options& o);

    [[nodiscard]] bool hasSelection() const { return m_selection.end > m_selection.begin; }
    [[nodiscard]] std::string selectedText() const;
    void selectAll();
    void clearSelection();
    /// Copies the selection to the clipboard; false when there is none.
    bool copySelection() const;

    /// The keys a selectable text copies its selection with and selects all of it with (its menu shows them).
    static constexpr ImGuiKeyChord copyChord = ImGuiMod_Ctrl | ImGuiKey_C;
    static constexpr ImGuiKeyChord selectAllChord = ImGuiMod_Ctrl | ImGuiKey_A;

private:
    enum class Unit { Character, Word, Paragraph };
    /// A press on the text: watched (it is another item's, or a finger's) or selecting.
    enum class Press { None, Watching, Selecting };
    struct Range {
        std::uint32_t begin = 0, end = 0;
    };
    struct Link {
        std::string target;
        Range text;
    };
    /// What a layout was built for.
    struct Key {
        std::uint64_t content = 0, context = 0, theme = 0;
        const ImFont* font = nullptr;
        float size = 0.0f, advance = 0.0f, scale = 0.0f, wrap = 0.0f;
        float align = 0.0f; ///< the lines' (wrapping text's only)
        bool characters = false;
        bool operator==(const Key&) const = default;
    };
    struct Laid {
        Key key;
        TextLayout layout;
        std::vector<Range> links; ///< each link's fragments
    };
    /// Where the text is on this frame.
    struct Place {
        const Laid* laid = nullptr;
        ImVec2 origin{};           ///< the layout's top left, whole pixels
        ImRect rect;               ///< the text's item
        std::uint32_t cut = noCut; ///< a line too long for its box: `dots` stands for what is from here on,
        float cutAt = 0.0f;        ///< at this x from the origin; empty when not even it fits
        std::string dots;
    };
    static constexpr std::uint32_t noCut = std::numeric_limits<std::uint32_t>::max();

    const Laid& layoutFor(const Options& o);
    [[nodiscard]] std::vector<TextRun> runsFor(TextStyle style, const TextRun& base, bool characters) const;
    void cutLine(Place& p, const Options& o) const;

    void trackLinks(const Place& p, std::optional<std::string>& chosen);
    void trackSelection(const Place& p, const Options& o, Events& events);
    void startPress(const Place& p, ImGuiID id);
    void trackPress(const Place& p, ImGuiID id, Events& events);
    void trackKeys(const Place& p, ImGuiID id);
    /// Makes the press the text's: it selects from here on.
    void takePress(ImGuiID id);
    /// A selection of nothing at `offset`: where Shift + click or an arrow starts.
    void placeCaret(std::uint32_t offset);
    /// Moves the end of the selection to `offset`, by whole units.
    void moveCaret(std::uint32_t offset);
    void releaseSelection();
    [[nodiscard]] std::uint32_t offsetAt(const Place& p, ImVec2 at) const;
    /// The word or paragraph at `offset`.
    [[nodiscard]] Range around(std::uint32_t offset, Unit unit) const;
    /// The start of the cluster that holds byte `at`: of its character, or with a shaper of its cluster in its part
    /// (text::clusterStart; a cluster never goes on into the next part, as the layout lays the parts out apart).
    [[nodiscard]] std::uint32_t clusterAt(std::uint32_t at) const;
    /// The cluster after and before `at`, a cluster's start.
    [[nodiscard]] std::uint32_t nextCluster(std::uint32_t at) const;
    [[nodiscard]] std::uint32_t previousCluster(std::uint32_t at) const;
    /// Where `key` takes the caret from `offset`.
    [[nodiscard]] std::uint32_t stepFrom(const TextLayout& l, std::uint32_t offset, ImGuiKey key, bool ctrl);

    void paint(const Place& p, const Options& o) const;
    void paintSelection(const Place& p, const Options& o, std::size_t first, std::size_t last) const;
    void paintFocus(const Place& p) const;

    std::vector<TextSpan> m_spans; ///< without their text
    std::vector<Range> m_parts;    ///< each span's text, in m_text
    std::vector<int> m_linkOf;     ///< each span's link, -1: none
    std::vector<Link> m_links;
    std::string m_text; ///< every part's text, one after the other, as it is copied: valid UTF-8, U+FFFD for what isn't
    std::uint64_t m_content = 0; ///< counts the texts
    std::array<Laid, 2> m_laid;  ///< two: a parent may measure at another width than it renders at
    std::size_t m_lastLaid = 0;

    int m_hoveredLink = -1, m_heldLink = -1, m_focusedLink = -1;

    Range m_selection;
    Range m_anchor; ///< what the selection was started with: it always holds it
    std::uint32_t m_caret = 0;
    std::uint32_t m_touched = 0;   ///< what a finger's press is on
    ImVec2 m_pointer{};            ///< while selecting: a finger that lifts has no position any more
    std::optional<float> m_caretX; ///< while Shift + Up / Down: the column it keeps to
    Unit m_unit = Unit::Character;
    Press m_press = Press::None;
    bool m_pressByTouch = false;
    bool m_hasCaret = false;
    bool m_deselect = false; ///< a click elsewhere, not over yet
    double m_seen = 0.0;     ///< ImGui's time it was last drawn at
};

} // namespace imlui::text

module :private;

namespace imlui::text {

namespace {

/// The text that has the selection, and the context it is in.
struct Owner {
    std::uint64_t context = 0;
    const RichText* text = nullptr; ///< only compared: it may be gone
};
Owner owner;

/// The bytes of the valid UTF-8 character at the start of `s`, 0 when there is none.
std::size_t validCharacter(std::string_view s) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const unsigned char lead = byte(0);
    const std::size_t size = lead < 0x80   ? 1
                             : lead < 0xC2 ? 0
                             : lead < 0xE0 ? 2
                             : lead < 0xF0 ? 3
                             : lead < 0xF5 ? 4
                                           : 0;
    if (size == 0 || size > s.size()) return 0;
    for (std::size_t i = 1; i < size; ++i)
        if ((byte(i) & 0xC0) != 0x80) return 0;
    if ((lead == 0xE0 && byte(1) < 0xA0) || (lead == 0xED && byte(1) > 0x9F) || // too long a form, a surrogate
        (lead == 0xF0 && byte(1) < 0x90) || (lead == 0xF4 && byte(1) > 0x8F))
        return 0;
    return size;
}

/// Appends `s` with U+FFFD for each character that isn't valid (as many as ImGui draws) and for a NUL, which the
/// clipboard's text would end at.
void appendValid(std::string& out, std::string_view s) {
    constexpr std::string_view replacement = "\xEF\xBF\xBD";
    std::size_t kept = 0;
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c != 0 && c < 0x80) {
            ++i;
            continue;
        }
        if (const std::size_t size = c != 0 ? validCharacter(s.substr(i)) : 0; size > 0) {
            i += size;
            continue;
        }
        out += s.substr(kept, i - kept);
        out += replacement;
        unsigned int read = 0;
        const int skip = c == 0 ? 1 : ImTextCharFromUtf8(&read, s.data() + i, s.data() + s.size());
        i = std::min(s.size(), i + static_cast<std::size_t>(std::max(1, skip)));
        kept = i;
    }
    out += s.substr(kept);
}

/// The character after and before `at`.
std::uint32_t nextCharacter(std::string_view s, std::uint32_t at) {
    if (at < s.size()) ++at;
    while (at < s.size() && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80)
        ++at;
    return at;
}
std::uint32_t previousCharacter(std::string_view s, std::uint32_t at) {
    if (at > 0) --at;
    while (at > 0 && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80)
        --at;
    return at;
}

/// What a double click takes together: letters, digits and '_'; blanks; other signs.
enum class WordClass { Word, Blank, Break, Other };

WordClass classAt(std::string_view s, std::uint32_t at) {
    unsigned int c = 0;
    ImTextCharFromUtf8(&c, s.data() + at, s.data() + s.size());
    if (c == '\n') return WordClass::Break;
    if (c == ' ' || c == '\t' || c == '\r' || c == 0xA0 || c == 0x3000) return WordClass::Blank;
    if (c < 0x80) {
        const bool word = c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        return word ? WordClass::Word : WordClass::Other;
    }
    // Latin-1's signs but its ordinals and micro, general punctuation but the apostrophe, CJK punctuation.
    if ((c < 0xC0 && c != 0xAA && c != 0xB5 && c != 0xBA) || (c >= 0x2000 && c <= 0x206F && c != 0x2019) ||
        (c >= 0x3001 && c <= 0x303F))
        return WordClass::Other;
    return WordClass::Word;
}

/// classAt(), with the apostrophe in "don't" part of the word.
WordClass wordClass(std::string_view s, std::uint32_t at) {
    if (s[at] == '\'' && at > 0 && at + 1 < s.size() && classAt(s, previousCharacter(s, at)) == WordClass::Word &&
        classAt(s, at + 1) == WordClass::Word)
        return WordClass::Word;
    return classAt(s, at);
}

/// Where a fragment's letters are drawn: the top left of its line.
ImVec2 fragmentAt(const TextLayout& l, const TextLayout::Fragment& f, ImVec2 origin) {
    return {origin.x + f.textX, origin.y + l.lines()[f.line].baseline - l.runs()[f.run].ascent};
}

ImRect fragmentRect(const TextLayout& l, const TextLayout::Fragment& f, ImVec2 origin) {
    const float y = fragmentAt(l, f, origin).y;
    return {{origin.x + f.x, y}, {origin.x + f.x + f.width, y + l.runs()[f.run].size}};
}

/// Draws `f`'s characters up to `cut`. Of a long one only what is in the clip rect's width: ImGui makes room for every
/// character it is given. A shaped one is the shaper's, all of it (up to the cut): it was measured whole.
void drawFragment(ImDrawList* dl, std::string_view text, const TextLayout& l, const TextLayout::Fragment& f,
                  ImVec2 origin, ImU32 color, std::uint32_t cut) {
    const TextRun& r = l.runs()[f.run];
    ImVec2 at = fragmentAt(l, f, origin);
    std::uint32_t begin = f.begin, end = std::min(f.end, cut);
    if (l.shaped(f.run)) {
        if (begin < end) addText(dl, r.font, r.size, at, color, text.substr(begin, end - begin), 0.0f, Shaping::Always);
        return;
    }
    if (end > begin + 512) {
        const ImVec4 clip = dl->_CmdHeader.ClipRect;
        float x = at.x;
        std::uint32_t last = begin;
        bool started = false;
        walkText(text, begin, end, r.font, r.size, [&](std::uint32_t offset, std::uint32_t next, float w) {
            if (x > clip.z + r.size) return false; // a letter may reach left of where it starts
            if (!started && x + w >= clip.x - r.size) {
                started = true;
                begin = offset;
                at.x = x;
            }
            x += w;
            last = next;
            return true;
        });
        if (!started) return;
        end = last;
    }
    if (begin < end) dl->AddText(r.font, r.size, at, color, text.data() + begin, text.data() + end);
}

/// Scrolls the view around the text toward a pointer outside it (a drag that selects), the faster the further out.
void scrollToward(ImVec2 mouse) {
    const float dt = ImGui::GetIO().DeltaTime;
    for (const bool across : {true, false}) {
        const auto of = [&](ImVec2 v) { return across ? v.x : v.y; };
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        while (w && of(w->ScrollMax) <= 0.0f)
            w = (w->Flags & ImGuiWindowFlags_ChildWindow) != 0 ? w->ParentWindow : nullptr;
        if (!w) continue;
        const float lo = of(w->InnerClipRect.Min), hi = of(w->InnerClipRect.Max), at = of(mouse);
        const float out = at < lo ? at - lo : at > hi ? at - hi : 0.0f;
        if (out == 0.0f) continue;
        const float speed = std::copysign(std::min(dp(60) + std::abs(out) * 10.0f, dp(3000)), out);
        const float to = std::clamp(of(w->Scroll) + speed * dt, 0.0f, of(w->ScrollMax));
        if (across)
            ImGui::SetScrollX(w, to);
        else
            ImGui::SetScrollY(w, to);
        requestFrame();
    }
}

/// Whether a scrollbar around the text has the press: scrolling keeps the selection.
bool pressOnScrollbar() {
    const ImGuiID active = ImGui::GetCurrentContext()->ActiveId;
    if (active == 0) return false;
    for (ImGuiWindow* w = ImGui::GetCurrentWindow(); w;
         w = (w->Flags & ImGuiWindowFlags_ChildWindow) != 0 ? w->ParentWindow : nullptr)
        if (active == ImGui::GetWindowScrollbarID(w, ImGuiAxis_X) ||
            active == ImGui::GetWindowScrollbarID(w, ImGuiAxis_Y))
            return true;
    return false;
}

} // namespace

// ---------------------------------------------------------------- the text and its layout

void RichText::set(std::vector<TextSpan> spans) {
    std::string text;
    m_parts.clear();
    m_links.clear();
    m_linkOf.clear();
    for (TextSpan& s : spans) {
        const auto begin = static_cast<std::uint32_t>(text.size());
        appendValid(text, s.text);
        const auto end = static_cast<std::uint32_t>(text.size());
        s.text = {};
        m_parts.push_back({begin, end});
        int link = -1;
        if (!s.link.empty() && end > begin) {
            if (m_links.empty() || m_links.back().text.end != begin || m_links.back().target != s.link)
                m_links.push_back({s.link, {begin, end}});
            m_links.back().text.end = end;
            link = static_cast<int>(m_links.size()) - 1;
        }
        m_linkOf.push_back(link);
    }
    m_spans = std::move(spans);
    ++m_content;
    m_hoveredLink = m_heldLink = m_focusedLink = -1;
    const std::size_t used = std::max({m_selection.end, m_anchor.end, m_caret});
    const bool kept = used <= text.size() && used <= m_text.size() &&
                      std::string_view{text}.substr(0, used) == std::string_view{m_text}.substr(0, used);
    m_text = std::move(text);
    m_touched = clusterAt(std::min(m_touched, static_cast<std::uint32_t>(m_text.size())));
    if (!kept) releaseSelection();
}

std::uint32_t RichText::clusterAt(std::uint32_t at) const {
    if (at >= m_text.size()) return static_cast<std::uint32_t>(m_text.size());
    // The last part that starts at or before it (an empty part before it starts there too).
    const auto part = std::ranges::upper_bound(m_parts, at, {}, &Range::begin);
    if (part == m_parts.begin()) return at;
    const Range p = *std::prev(part);
    const std::string_view text = std::string_view{m_text}.substr(p.begin, p.end - p.begin);
    return p.begin + static_cast<std::uint32_t>(clusterStart(text, at - p.begin));
}

std::uint32_t RichText::nextCluster(std::uint32_t at) const {
    at = nextCharacter(m_text, at);
    while (at < m_text.size() && clusterAt(at) != at)
        at = nextCharacter(m_text, at);
    return at;
}

std::uint32_t RichText::previousCluster(std::uint32_t at) const { return clusterAt(previousCharacter(m_text, at)); }

std::vector<TextRun> RichText::runsFor(TextStyle style, const TextRun& base, bool characters) const {
    std::vector<TextRun> runs;
    runs.reserve(m_spans.size());
    const TextSpan* last = nullptr; // the part before, when it has a background
    for (std::size_t i = 0; i < m_spans.size(); ++i) {
        const TextSpan& s = m_spans[i];
        if (m_parts[i].begin == m_parts[i].end) continue;
        TextRun r = base;
        r.begin = m_parts[i].begin;
        r.end = m_parts[i].end;
        r.part = static_cast<std::uint32_t>(i);
        if (!s.font.empty() || s.size > 0.0f || s.bold || s.code) {
            const bool mono = s.font.empty() && s.code && namedFont("mono") != nullptr;
            const FontFaceScope face{mono ? std::string_view{"mono"} : std::string_view{s.font}};
            const TextSizeScope sized{s.size};
            r.font = font(style);
            if (s.bold && r.font == regularFace() && mediumFace()) r.font = mediumFace();
            r.size = linePixels(style);
            r.ascent = textAscent(r.font, r.size);
            r.advance = lineAdvance(style);
        }
        // Room around a background, not between two parts on the same one. In characters none: a quarter of the size
        // is half a cell, which would push the part's characters and those after it a cell on.
        if (s.background || s.code) {
            const bool joins = last && last->background == s.background && (s.background || last->code == s.code);
            const float room = characters ? 0.0f : std::round(r.size * 0.25f);
            if (joins) runs.back().after = 0.0f;
            r.before = joins ? 0.0f : room;
            r.after = room;
            last = &s;
        } else {
            last = nullptr;
        }
        runs.push_back(r);
    }
    return runs;
}

const RichText::Laid& RichText::layoutFor(const Options& o) {
    const Key key{.content = m_content,
                  .context = contextKey(),
                  .theme = themeGeneration(),
                  .font = font(o.style),
                  .size = linePixels(o.style),
                  .advance = lineAdvance(o.style),
                  .scale = fontPixels(1.0f), // the parts' sizes follow it
                  .wrap = o.wrapWidth,
                  .align = o.wrapWidth > 0.0f ? o.align : 0.0f,
                  .characters = o.characters};
    for (std::size_t i = 0; i < m_laid.size(); ++i)
        if (m_laid[i].key == key) {
            m_lastLaid = i;
            return m_laid[i];
        }
    m_lastLaid = 1 - m_lastLaid; // the one not used last
    Laid& laid = m_laid[m_lastLaid];
    laid.key = key;
    TextRun base;
    base.font = font(o.style);
    base.size = key.size;
    base.ascent = textAscent(base.font, base.size);
    base.advance = key.advance;
    laid.layout.build(m_text, runsFor(o.style, base, o.characters), base, o.wrapWidth, key.align);
    laid.links.assign(m_links.size(), {});
    const std::vector<TextLayout::Fragment>& fragments = laid.layout.fragments();
    for (std::uint32_t i = 0; i < fragments.size(); ++i) {
        const int link = m_linkOf[laid.layout.runs()[fragments[i].run].part];
        if (link < 0) continue;
        Range& r = laid.links[static_cast<std::size_t>(link)];
        if (r.begin == r.end) r.begin = i;
        r.end = i + 1;
    }
    return laid;
}

ImVec2 RichText::size(const Options& o) {
    const ImVec2 s = layoutFor(o).layout.size();
    if (o.box) return {std::max(0.0f, *o.box), s.y};
    return {s.x + std::max(0.0f, o.available - s.x) * o.align, s.y};
}

void RichText::cutLine(Place& p, const Options& o) const {
    const TextLayout& l = p.laid->layout;
    if (!o.box || l.lines().size() != 1 || l.lines()[0].width <= *o.box) return;
    // Cut as draw::fitText does, in the font of the part at the box's end.
    const std::uint32_t at = l.offsetAt(m_text, 0, *o.box);
    const auto f = std::ranges::find_if(l.fragments(), [&](const TextLayout::Fragment& x) { return at <= x.end; });
    const TextRun& r = l.runs()[f->run];
    ImFont* const face = setFaceOverride(r.font);
    std::string dots = draw::ellipsis(o.style);
    setFaceOverride(face);
    const float room =
        *o.box - r.font->CalcTextSizeA(r.size, draw::hugeExtent, 0.0f, dots.data(), dots.data() + dots.size()).x;
    p.cut = 0;
    if (room < 0.0f) return;
    p.dots = std::move(dots);
    p.cut = l.offsetAt(m_text, 0, room);
    p.cutAt = l.xAt(m_text, 0, p.cut);
    while (p.cut > 0 && (p.cutAt > room || m_text[p.cut - 1] == ' ')) {
        p.cut = previousCluster(p.cut);
        p.cutAt = l.xAt(m_text, 0, p.cut);
    }
}

void RichText::paintAt(ImVec2 at, const Options& o) {
    if (ImGui::GetCurrentWindow()->SkipItems) return;
    Place p;
    p.laid = &layoutFor(o);
    const ImVec2 size = p.laid->layout.size();
    p.origin = {std::trunc(at.x), std::trunc(at.y)};
    p.rect = {p.origin, {p.origin.x + (o.box ? std::max(0.0f, *o.box) : size.x), p.origin.y + size.y}};
    cutLine(p, o);
    paint(p, o);
}

RichText::Events RichText::draw(const Options& o) {
    Place p;
    p.laid = &layoutFor(o);
    const ImVec2 size = p.laid->layout.size();
    const float room = o.box.value_or(o.available) - size.x;
    const float off = room > 0.0f ? room * o.align : 0.0f;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float top = at.y + (o.box ? 0.0f : g.CurrentWindow->DC.CurrLineTextBaseOffset);
    p.origin = {std::trunc(at.x + off), std::trunc(top)};
    p.rect = o.box ? ImRect{{at.x, top}, {at.x + std::max(0.0f, *o.box), top + size.y}}
                   : ImRect{{at.x + off, top}, {at.x + off + size.x, top + size.y}};
    cutLine(p, o);
    ImGui::Dummy(o.box ? ImVec2{std::max(0.0f, *o.box), size.y} : ImVec2{off + size.x, size.y});
    Events events;
    if (g.CurrentWindow->SkipItems) return events;
    const auto lastItem = g.LastItemData; // the text stays the last item (its tooltip, its parent's layout)
    if (!m_links.empty()) trackLinks(p, events.link);
    if (o.selectable)
        trackSelection(p, o, events);
    else
        releaseSelection();
    g.LastItemData = lastItem;
    paint(p, o);
    return events;
}

// ---------------------------------------------------------------- drawing

void RichText::paint(const Place& p, const Options& o) const {
    const TextLayout& l = p.laid->layout;
    const std::vector<TextLayout::Line>& lines = l.lines();
    if (l.fragments().empty() && !hasSelection()) return;
    const float over = lineOverhang(o.style);
    const TextOverhangScope overhang{over, p.rect.Min.y, p.rect.Max.y};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 outerMin{p.rect.Min.x, p.rect.Min.y - over}, outerMax{p.rect.Max.x, p.rect.Max.y + over};
    if (!draw::rectVisible(dl, outerMin, outerMax)) return;
    if (o.box) ImGui::PushClipRect(outerMin, outerMax, true);

    // The lines in view, and those that reach into it.
    const ImVec4 clip = dl->_CmdHeader.ClipRect;
    const std::size_t first = l.lineAt(clip.y - p.origin.y - over);
    const std::size_t last = l.lineAt(clip.w - p.origin.y + over) + 1;
    const std::uint32_t begin = lines[first].fragment;
    const std::uint32_t end = lines[last - 1].fragment + lines[last - 1].fragments;
    const auto spanOf = [&](const TextLayout::Fragment& f) -> const TextSpan& { return m_spans[l.runs()[f.run].part]; };
    const Color text = o.color.value_or(Color::from(ImGui::GetStyleColorVec4(ImGuiCol_Text)));

    const auto backgroundOf = [&](const TextSpan& s) -> std::optional<Color> {
        if (s.background) return s.background;
        return s.code ? std::optional{text.withAlpha(text.a * 0.08f)} : std::nullopt;
    };
    for (std::uint32_t i = begin; i < end; ++i) {
        const TextLayout::Fragment& f = l.fragments()[i];
        const std::optional<Color> color = backgroundOf(spanOf(f));
        if (!color || f.begin >= p.cut) continue;
        ImRect r = fragmentRect(l, f, p.origin);
        // One box for the parts of a line on the same background.
        for (; i + 1 < end && l.fragments()[i + 1].line == f.line; ++i) {
            const TextLayout::Fragment& next = l.fragments()[i + 1];
            if (l.runs()[next.run].before > 0.0f || backgroundOf(spanOf(next)) != color) break;
            r.Add(fragmentRect(l, next, p.origin));
        }
        const float pad = std::round((r.Max.y - r.Min.y) * 0.1f);
        draw::fillRoundRect(dl, {r.Min.x, r.Min.y - pad}, {r.Max.x, r.Max.y + pad}, dp(4), *color);
    }
    if (hasSelection()) paintSelection(p, o, first, last);

    const auto flags = dl->Flags;
    for (std::uint32_t i = begin; i < end; ++i) {
        const TextLayout::Fragment& f = l.fragments()[i];
        const TextRun& r = l.runs()[f.run];
        const TextSpan& s = spanOf(f);
        const int link = m_linkOf[r.part];
        Color c = s.color.value_or(link >= 0 ? o.link : text);
        // Toward the text color under the pointer, further while held.
        if (link >= 0 && (link == m_hoveredLink || link == m_heldLink))
            c = mix(c, text, link == m_heldLink ? 0.6f : 0.35f);
        const ImU32 color = widgets::col(c);
        // At a fraction of a pixel across, as the letters of one text are: ImGui would start each part at a whole one.
        dl->Flags |= ImDrawFlags_TextNoPixelSnap;
        drawFragment(dl, m_text, l, f, p.origin, color, p.cut);
        const bool ends = p.cut <= f.end;
        if (ends && !p.dots.empty())
            dl->AddText(r.font, r.size, {p.origin.x + p.cutAt, fragmentAt(l, f, p.origin).y}, color, p.dots.data(),
                        p.dots.data() + p.dots.size());
        dl->Flags = flags;

        const float from = std::round(p.origin.x + f.textX);
        const float to = std::round(p.origin.x + (ends ? p.cutAt : f.x + f.width - (f.end == r.end ? r.after : 0.0f)));
        const float baseline = p.origin.y + lines[f.line].baseline;
        const float thick = std::max(1.0f, std::round(r.size / 16.0f));
        const auto rule = [&](float y) {
            if (to > from) dl->AddRectFilled({from, y}, {to, y + thick}, color);
        };
        if (s.underline.value_or(link >= 0)) rule(baseline + std::max(1.0f, std::round(r.size * 0.09f)));
        if (s.strikethrough) rule(std::round(baseline - r.size * 0.27f - thick * 0.5f));
        if (ends) break;
    }
    if (m_focusedLink >= 0) paintFocus(p);
    if (o.box) ImGui::PopClipRect();
}

void RichText::paintSelection(const Place& p, const Options& o, std::size_t first, std::size_t last) const {
    const TextLayout& l = p.laid->layout;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 color = ImGui::GetColorU32(ImGuiCol_TextSelectedBg);
    const float around = std::floor((lineAdvance(o.style) - linePixels(o.style)) * 0.5f);
    std::vector<XRange> spans;
    for (std::size_t i = std::max(first, l.lineOf(m_selection.begin)); i < last; ++i) {
        const TextLayout::Line& line = l.lines()[i];
        if (line.begin >= m_selection.end) break;
        spans.clear();
        if (line.begin == line.end) { // a line break alone
            const float from = l.xAt(m_text, i, m_selection.begin);
            spans.push_back({from, from + std::round((line.above + line.below) * 0.3f)});
        } else {
            l.selectionSpans(m_text, i, m_selection.begin, m_selection.end, spans);
        }
        auto [top, bottom] = l.band(i);
        if (i == 0) top -= around; // as high as the lines in between
        if (i + 1 == l.lines().size()) bottom += around;
        for (const XRange& s : spans) {
            const float to = p.cut != noCut ? std::min(s.max, *o.box) : s.max;
            if (to > s.min)
                dl->AddRectFilled({std::round(p.origin.x + s.min), p.origin.y + top},
                                  {std::round(p.origin.x + to), p.origin.y + bottom}, color);
        }
    }
}

void RichText::paintFocus(const Place& p) const {
    // The skin's focus stroke (whole pixels, at least 1 unless 0), at most 2dp around words.
    const float stroke = skin().tokens().focusStrokeWidth;
    const float thick = stroke <= 0.0f ? 0.0f : std::min(std::max(1.0f, std::round(dp(stroke))), std::round(dp(2)));
    if (thick <= 0.0f) return;
    // A ring around the link's words on each line.
    const TextLayout& l = p.laid->layout;
    const Range link = p.laid->links[static_cast<std::size_t>(m_focusedLink)];
    for (std::uint32_t i = link.begin; i < link.end; ++i) {
        ImRect r = fragmentRect(l, l.fragments()[i], p.origin);
        for (; i + 1 < link.end && l.fragments()[i + 1].line == l.fragments()[i].line; ++i)
            r.Add(fragmentRect(l, l.fragments()[i + 1], p.origin));
        const float out = thick + std::round(dp(1));
        draw::strokeRoundRect(ImGui::GetWindowDrawList(), {r.Min.x - out, r.Min.y - out},
                              {r.Max.x + out, r.Max.y + out}, dp(4), widgets::scheme().secondary, thick);
    }
}

// ---------------------------------------------------------------- links

void RichText::trackLinks(const Place& p, std::optional<std::string>& chosen) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const TextLayout& l = p.laid->layout;
    const ImVec2 mouse = ImGui::GetMousePos();
    m_hoveredLink = m_heldLink = m_focusedLink = -1;
    for (std::size_t i = 0; i < m_links.size(); ++i) {
        const Range own = p.laid->links[i];
        if (own.begin == own.end || l.fragments()[own.begin].begin >= p.cut) continue;
        // The pointer is over its words: the rest of the box around them is other text.
        ImRect box = fragmentRect(l, l.fragments()[own.begin], p.origin);
        ImRect hit = box;
        for (std::uint32_t k = own.begin; k < own.end; ++k) {
            const ImRect r = fragmentRect(l, l.fragments()[k], p.origin);
            box.Add(r);
            if (r.Contains(mouse)) hit = r;
        }
        if (p.cut != noCut) {
            box.ClipWith(p.rect);
            hit.ClipWith(p.rect);
        }
        const ImGuiID id = g.CurrentWindow->GetID(static_cast<int>(i));
        if (!ImGui::ItemAdd(box, id)) continue;
        bool hovered = false, held = false;
        if (ImGui::ButtonBehavior(hit, id, &hovered, &held)) chosen = m_links[i].target;
        if (hovered && g.HoveredId == id && hit.Contains(mouse)) { // not the keyboard's focus, hovered to ImGui
            m_hoveredLink = static_cast<int>(i);
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        if (held) m_heldLink = static_cast<int>(i);
        if (widgets::focusVisible()) m_focusedLink = static_cast<int>(i);
    }
}

// ---------------------------------------------------------------- selecting

std::uint32_t RichText::offsetAt(const Place& p, ImVec2 at) const {
    const TextLayout& l = p.laid->layout;
    const float x = at.x - p.origin.x, y = at.y - p.origin.y;
    const auto size = static_cast<std::uint32_t>(m_text.size());
    if (y < 0.0f) return 0;
    if (y >= l.size().y) return size;
    if (p.cut != noCut && x >= p.cutAt) return size; // the ellipsis stands for the rest
    return l.offsetAt(m_text, l.lineAt(y), x);
}

RichText::Range RichText::around(std::uint32_t offset, Unit unit) const {
    const auto size = static_cast<std::uint32_t>(m_text.size());
    if (unit == Unit::Character || size == 0) return {offset, offset};
    if (unit == Unit::Paragraph) {
        const std::size_t before = offset > 0 ? m_text.rfind('\n', offset - 1) : std::string::npos;
        const std::size_t after = m_text.find('\n', offset);
        return {before == std::string::npos ? 0 : static_cast<std::uint32_t>(before + 1),
                after == std::string::npos ? size : static_cast<std::uint32_t>(after)};
    }
    std::uint32_t at = offset;
    if (at == size || m_text[at] == '\n') { // at the end of a line: the word before it
        if (at == 0 || m_text[at - 1] == '\n') return {at, at};
        at = previousCluster(at);
    }
    // By clusters, each of its first character's class: an emoji's joiner doesn't end a word.
    const WordClass type = wordClass(m_text, at);
    Range r{at, nextCluster(at)};
    while (r.begin > 0) {
        const std::uint32_t before = previousCluster(r.begin);
        if (wordClass(m_text, before) != type) break;
        r.begin = before;
    }
    while (r.end < size && wordClass(m_text, r.end) == type)
        r.end = nextCluster(r.end);
    return r;
}

void RichText::placeCaret(std::uint32_t offset) {
    releaseSelection();
    owner = {contextKey(), this};
    m_unit = Unit::Character;
    m_caret = offset;
    m_anchor = m_selection = {offset, offset};
    m_hasCaret = true;
}

void RichText::moveCaret(std::uint32_t offset) {
    const Range unit = around(offset, m_unit);
    m_caret = offset < m_anchor.begin ? unit.begin : unit.end;
    m_selection = {std::min(m_anchor.begin, unit.begin), std::max(m_anchor.end, unit.end)};
    m_deselect = false;
}

void RichText::releaseSelection() {
    m_selection = m_anchor = {};
    m_caret = 0;
    m_caretX.reset();
    m_hasCaret = m_deselect = false;
    m_press = Press::None;
}

void RichText::takePress(ImGuiID id) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGui::SetActiveID(id, g.CurrentWindow);
    g.ActiveIdMouseButton = ImGuiMouseButton_Left;
    ImGui::SetFocusID(id, g.CurrentWindow);
    ImGui::FocusWindow(g.CurrentWindow);
    m_press = Press::Selecting;
}

void RichText::trackSelection(const Place& p, const Options& o, Events& events) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiIO& io = g.IO;
    const ImGuiID id = g.CurrentWindow->GetID("##text");
    // The keyboard's focus moves between the links and the other items; the text only has it after a click on it.
    const bool shown = ImGui::ItemAdd(p.rect, id, nullptr, ImGuiItemFlags_NoNav | ImGuiItemFlags_NoTabStop);
    if (g.NavId == id) g.NavIdIsAlive = true;

    // Another text has the selection now, the text is disabled, or it was out of sight during a click elsewhere.
    const bool disabled = (g.CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    const bool missedClick = io.MouseClickedTime[0] > m_seen && !io.MouseClicked[0];
    if (disabled || owner.text != this || owner.context != contextKey() || missedClick) releaseSelection();
    m_seen = ImGui::GetTime();

    const bool onLink = m_hoveredLink >= 0;
    const bool hovered = shown && !onLink && ImGui::ItemHoverable(p.rect, id, g.LastItemData.ItemFlags);
    if (disabled) return;
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);

    if (io.MouseClicked[0] && (hovered || onLink)) {
        startPress(p, id);
    } else if (io.MouseClicked[0]) {
        m_press = Press::None;
        m_deselect = hasSelection() && !o.menuOpen && !pressOnScrollbar();
    } else {
        if (m_press != Press::None) trackPress(p, id, events);
        if (m_deselect && touch::owner() != 0) m_deselect = false; // a finger scrolls: no click
        if (m_deselect && !io.MouseDown[0]) {
            // A frame after the click is over: what it did has had the selection.
            if (io.MouseReleased[0])
                requestFrame();
            else
                releaseSelection();
        }
    }
    if (m_press == Press::None && g.ActiveId == id) ImGui::ClearActiveID();

    if (io.MouseReleased[1] && (hovered || onLink) && g.ActiveId == 0) {
        if (!hasSelection()) placeCaret(offsetAt(p, io.MousePos));
        ImGui::SetFocusID(id, g.CurrentWindow);
        ImGui::FocusWindow(g.CurrentWindow);
        events.menu = io.MousePos;
    }
    trackKeys(p, id);
}

void RichText::startPress(const Place& p, ImGuiID id) {
    const ImGuiIO& io = ImGui::GetIO();
    const bool onLink = m_hoveredLink >= 0;
    const std::uint32_t at = offsetAt(p, io.MousePos);
    const int count = io.MouseClickedCount[0];
    m_pressByTouch = io.MouseSource == ImGuiMouseSource_TouchScreen;
    m_caretX.reset();
    if (m_pressByTouch) {
        // A tap, a scroll or a long press: the selection stays until it is known.
        m_touched = at;
        // The context too: the owner may be a text of a context that is gone (a test harness's) that had this one's
        // address, and trackSelection() would drop the press on the next frame.
        if (owner.text != this || owner.context != contextKey()) placeCaret(at);
        if (!onLink) {
            takePress(id);
            press::yield(id);
        }
        m_press = Press::Watching;
        return;
    }
    if (onLink) {
        placeCaret(at);
        m_press = Press::Watching;
        return;
    }
    if (count == 1 && !(io.KeyShift && m_hasCaret)) {
        placeCaret(at);
        takePress(id);
        press::yield(id);
        return;
    }
    if (count > 1) {
        placeCaret(at);
        m_unit = count == 2 ? Unit::Word : Unit::Paragraph;
        m_anchor = around(at, m_unit);
    }
    moveCaret(at);
    takePress(id);
}

void RichText::trackPress(const Place& p, ImGuiID id, Events& events) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiIO& io = g.IO;
    if (!io.MouseDown[0]) {
        if (m_pressByTouch && m_press == Press::Selecting)
            events.menu = m_pointer; // a finger has no right button
        else if (m_pressByTouch)
            placeCaret(m_touched); // a tap
        m_press = Press::None;
        return;
    }
    if (g.DragDropActive || touch::owner() != 0 || press::kept(id)) {
        m_press = Press::None;
        return;
    }
    if (m_pressByTouch && m_press == Press::Watching) {
        const float slop = dp(touch::slopDp);
        const float left = touch::longPress - io.MouseDownDuration[0];
        if (io.MouseDragMaxDistanceSqr[0] > slop * slop) {
            m_press = Press::None;
        } else if (left > 0.0f) {
            requestFrameAfter(static_cast<double>(left));
        } else {
            touch::claimPress(); // the finger is the selection's from here on: no view scrolls with it
            placeCaret(m_touched);
            m_unit = Unit::Word;
            m_anchor = around(m_touched, m_unit);
            moveCaret(m_touched);
            m_pointer = io.MousePos;
            takePress(id);
        }
        return;
    }
    // The press went to a clickable element around the text, or is a link's: theirs until it is a drag.
    if (m_press == Press::Selecting && g.ActiveId != id) m_press = Press::Watching;
    if (m_press == Press::Watching && io.MouseDragMaxDistanceSqr[0] >= io.MouseDragThreshold * io.MouseDragThreshold)
        takePress(id);
    if (m_press != Press::Selecting) return;
    m_pointer = io.MousePos;
    moveCaret(offsetAt(p, io.MousePos));
    scrollToward(io.MousePos);
    ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
}

std::uint32_t RichText::stepFrom(const TextLayout& l, std::uint32_t offset, ImGuiKey key, bool ctrl) {
    const auto size = static_cast<std::uint32_t>(m_text.size());
    const std::size_t line = l.lineOf(offset);
    if (key == ImGuiKey_UpArrow || key == ImGuiKey_DownArrow) {
        if (!m_caretX) m_caretX = l.xAt(m_text, line, offset);
        if (key == ImGuiKey_UpArrow) return line == 0 ? 0 : l.offsetAt(m_text, line - 1, *m_caretX);
        return line + 1 == l.lines().size() ? size : l.offsetAt(m_text, line + 1, *m_caretX);
    }
    m_caretX.reset();
    if (key == ImGuiKey_Home) return ctrl ? 0 : l.lines()[line].begin;
    if (key == ImGuiKey_End) return ctrl ? size : std::max(offset, l.lines()[line].end);
    std::uint32_t at = offset;
    if (key == ImGuiKey_LeftArrow) {
        at = previousCluster(at);
        if (!ctrl) return at > 0 && m_text[at] == '\n' && m_text[at - 1] == '\r' ? at - 1 : at;
        while (at > 0 && wordClass(m_text, at) != WordClass::Word)
            at = previousCluster(at);
        return at == 0 ? 0 : around(at, Unit::Word).begin;
    }
    if (!ctrl) {
        at = nextCluster(at);
        return at > 0 && at < size && m_text[at - 1] == '\r' && m_text[at] == '\n' ? at + 1 : at;
    }
    while (at < size && wordClass(m_text, at) != WordClass::Word)
        at = nextCluster(at);
    return at == size ? size : around(at, Unit::Word).end;
}

void RichText::trackKeys(const Place& p, ImGuiID id) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const bool focused = g.NavId == id;
    if (hasSelection() && ImGui::Shortcut(copyChord, ImGuiInputFlags_RouteFocused, id))
        copySelection();
    if ((focused || hasSelection()) && ImGui::Shortcut(selectAllChord, ImGuiInputFlags_RouteFocused, id))
        selectAll();
    if (!focused || !m_hasCaret || !g.IO.KeyShift || g.IO.KeyAlt) return;
    for (const ImGuiKey key :
         {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_Home, ImGuiKey_End}) {
        const bool pressed = ImGui::IsKeyPressed(key, ImGuiInputFlags_Repeat, id);
        ImGui::SetKeyOwner(key, id); // not the keyboard navigation's while Shift is down
        if (!pressed) continue;
        ImGui::NavMoveRequestCancel(); // one that this key started before the text had it
        const TextLayout& l = p.laid->layout;
        const std::uint32_t to = stepFrom(l, m_caret, key, g.IO.KeyCtrl);
        // By characters from here on: the end that the caret isn't at stays.
        const std::uint32_t fixed = m_caret == m_selection.begin ? m_selection.end : m_selection.begin;
        m_unit = Unit::Character;
        m_anchor = {fixed, fixed};
        moveCaret(to);
        const std::size_t line = l.lineOf(to);
        const auto [top, bottom] = l.band(line);
        const float x = p.origin.x + l.xAt(m_text, line, to);
        ImGui::ScrollToRect(g.CurrentWindow, {{x, p.origin.y + top}, {x + 1.0f, p.origin.y + bottom}});
        requestFrame();
    }
}

std::string RichText::selectedText() const {
    return m_text.substr(m_selection.begin, m_selection.end - m_selection.begin);
}

void RichText::selectAll() {
    placeCaret(0);
    moveCaret(static_cast<std::uint32_t>(m_text.size()));
    if (ImGui::GetCurrentContext()) m_seen = ImGui::GetTime();
    requestFrame();
}

void RichText::clearSelection() {
    releaseSelection();
    requestFrame();
}

bool RichText::copySelection() const {
    if (!hasSelection()) return false;
    ImGui::SetClipboardText(selectedText().c_str());
    return true;
}

} // namespace imlui::text
