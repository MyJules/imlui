// Text shaping: the core's side of it. ImGui draws a character as one glyph, which is right for most text and wrong
// for the scripts that join, reorder or stack (Arabic, Hebrew written right to left, Devanagari) and for emoji made of
// several characters (a family joined by zero width joiners, a flag, a skin tone). The shaper that draws those is the
// textshaping feature's (imlui_add_app's FEATURES textshaping, src/imlui/features/textshaping/), which sets it here
// when the program's element types are registered (LinkedFeature::registerTypes); the core refers to no feature.
//
// The core's text code measures, wraps and draws through the functions below instead of ImGui's. Without a shaper
// each one is the ImGui call it stands for, so a program without the feature draws exactly as before; with one, a
// string the shaper takes (Shaper::takes: one with a character ImGui would draw wrong) is measured, wrapped and drawn
// by the shaper, every other string still by ImGui. Main thread only, like ImGui.
export module imlui.text.shaping;

import std;

import imgui;

export namespace imlui::text {

/// A stretch of a line across, in pixels from its left edge: a part of a selection.
struct XRange {
    float min = 0.0f, max = 0.0f;
    bool operator==(const XRange&) const = default;
};

/// A cluster of a line, by its first byte, and how wide it is drawn (in bidi text its pieces' widths added up).
struct ClusterWidth {
    std::uint32_t begin = 0;
    float width = 0.0f;
    bool operator==(const ClusterWidth&) const = default;
};

/// What draws shaped text: the textshaping feature's functions. Sizes are pixels; `wrapWidth` 0 wraps at line breaks
/// only, as ImGui's.
///
/// An editor's queries (caretX, offsetAtX, selectionSpans) are about one line `s` (no '\n': a paragraph or a wrapped
/// piece of it), shaped alone as it is drawn alone (addText with Shaping::Always), with byte offsets of `s` at cluster
/// boundaries (clusterStart). Carets are logical: the caret at an offset is at the leading edge of the cluster that
/// starts there (its left edge in left-to-right text, its right edge in right-to-left), and at the line's end at the
/// trailing edge of its last cluster in logical order; so at a direction change the caret is beside the cluster after
/// it, not the one before. A ligature that holds several clusters (lam alef) is divided evenly among them, in its
/// direction, so every cluster has a caret place. Each returns nullopt (false) when the shaper can't shape `font`:
/// ImGui's metrics answer then.
struct Shaper {
    /// Whether the shaper measures and draws `s` in `font` (else ImGui does): text with a character ImGui's one glyph
    /// per character gets wrong. Fast for text it doesn't take.
    bool (*takes)(ImFont* font, std::string_view s) = nullptr;
    /// ImFont::CalcTextSizeA(size, FLT_MAX, wrapWidth, s): the widest line by the lines' height.
    ImVec2 (*size)(ImFont* font, float size, std::string_view s, float wrapWidth) = nullptr;
    /// ImFont::CalcWordWrapPosition: where the first line of `s` ends when wrapped `wrapWidth` wide (never inside a
    /// cluster, at least one cluster on).
    const char* (*wrapPosition)(ImFont* font, float size, std::string_view s, float wrapWidth) = nullptr;
    /// ImDrawList::AddText: `s` drawn with its top left at `pos`, its lines wholly above or below `clip` skipped as
    /// ImGui skips them (null: every line, for text whose vertices are moved afterwards).
    void (*draw)(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view s, float wrapWidth,
                 const ImVec4* clip) = nullptr;
    /// The start of the cluster (the characters that draw together: a letter and its marks, an emoji sequence) that
    /// holds byte `at` of `s`: where text may be cut.
    std::size_t (*clusterStart)(std::string_view s, std::size_t at) = nullptr;
    /// The x of the caret at byte `offset` of line `s` (see above).
    std::optional<float> (*caretX)(ImFont* font, float size, std::string_view s, std::size_t offset) = nullptr;
    /// The cluster boundary of line `s` closest to `x`: the nearer edge of the cluster under x (the first or last
    /// cluster when x is off the line), as the offset on that side of it; where the direction changes and that
    /// offset's caret is elsewhere, the offset across the edge whose caret is there.
    std::optional<std::size_t> (*offsetAtX)(ImFont* font, float size, std::string_view s, float x) = nullptr;
    /// Appends to `out` the stretches of line `s` its bytes [from, to) are drawn in, left to right, touching ones
    /// merged: several when the range crosses a change of direction.
    bool (*selectionSpans)(ImFont* font, float size, std::string_view s, std::size_t from, std::size_t to,
                           std::vector<XRange>& out) = nullptr;
    /// Appends to `out` the clusters of line `s` in logical order, each with its width: what a layout over several
    /// fonts (imlui.text.text_layout) adds up to wrap a shaped part between clusters.
    bool (*clusterWidths)(ImFont* font, float size, std::string_view s, std::vector<ClusterWidth>& out) = nullptr;
};

/// Who measures and draws a string: the shaper when it takes the string (Auto), or the shaper whenever there is one
/// (Always: a line of a text it takes, which must be drawn as the text was measured and wrapped, its plain lines too),
/// or ImGui whatever the string (Never: a piece of a text the caller already found the shaper doesn't take, so the
/// piece isn't scanned again; a walk over a long text's lines would scan its rest at every line).
enum class Shaping { Auto, Always, Never };

/// Sets the shaper (the textshaping feature, once its program registers its types; the same one again is harmless).
/// Null: none, ImGui draws all text.
void setShaper(const Shaper* shaper);
/// The shaper, or null when the program doesn't link the textshaping feature.
[[nodiscard]] const Shaper* shaper();
/// Whether the shaper measures and draws `s` in `font` (Shaper::takes); false without one.
[[nodiscard]] bool shapes(ImFont* font, std::string_view s);

/// ImFont::CalcTextSizeA(size, FLT_MAX, wrapWidth, s), or the shaper's size of `s`.
[[nodiscard]] ImVec2 textExtent(ImFont* font, float size, std::string_view s, float wrapWidth = 0.0f,
                                Shaping how = Shaping::Auto);
/// ImGui::CalcTextSize(s, false, wrapWidth) in the current font and size: textExtent() with its width rounded up as
/// ImGui rounds it.
[[nodiscard]] ImVec2 calcTextSize(std::string_view s, float wrapWidth = 0.0f, Shaping how = Shaping::Auto);
/// ImFont::CalcWordWrapPosition(size, s, wrapWidth), or the shaper's. A walk over a text's lines, which asks with the
/// rest of the text at each, decides once for the whole text (shapes()) and passes Always or Never.
[[nodiscard]] const char* wordWrapPosition(ImFont* font, float size, std::string_view s, float wrapWidth,
                                           Shaping how = Shaping::Auto);
/// ImDrawList::AddText(font, size, pos, color, s, wrapWidth), or the shaper's drawing of `s`.
void addText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view s,
             float wrapWidth = 0.0f, Shaping how = Shaping::Auto);
/// ImFont::RenderText with no clip rect, or the shaper's drawing of `s` with none: every line drawn wherever the clip
/// rect is, for text whose vertices are moved afterwards (a Canvas's turned or stretched text).
void addTextUnclipped(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view s);
/// ImGui::TextUnformatted(s): an item as large as the text in the current font, wrapped at ImGui's wrap position
/// (PushTextWrapPos) when there is one, drawn in the current text color.
void textUnformatted(std::string_view s);
/// Where `s` may be cut at or before byte `at` (at most s.size()): the start of the code point there, or with a shaper
/// the start of its cluster.
[[nodiscard]] std::size_t clusterStart(std::string_view s, std::size_t at);

/// The x of the caret at byte `offset` (a cluster boundary, at most s.size()) of the one line `s`: the shaper's
/// (Shaper::caretX), or the sum of ImGui's advances before it.
[[nodiscard]] float caretX(ImFont* font, float size, std::string_view s, std::size_t offset,
                           Shaping how = Shaping::Auto);
/// The cluster boundary of the one line `s` closest to `x`: the shaper's (Shaper::offsetAtX), or the code point
/// boundary nearest x by ImGui's advances.
[[nodiscard]] std::size_t offsetAtX(ImFont* font, float size, std::string_view s, float x, Shaping how = Shaping::Auto);
/// Appends to `out` where bytes [from, to) of the one line `s` are drawn, left to right: the shaper's
/// (Shaper::selectionSpans, several stretches in bidi text), or one stretch by ImGui's advances. Nothing for an empty
/// range.
void selectionSpans(ImFont* font, float size, std::string_view s, std::size_t from, std::size_t to,
                    std::vector<XRange>& out, Shaping how = Shaping::Auto);
/// Appends to `out` the clusters of the one line `s` in logical order with their widths: the shaper's
/// (Shaper::clusterWidths), or each code point with ImGui's advance.
void clusterWidths(ImFont* font, float size, std::string_view s, std::vector<ClusterWidth>& out,
                   Shaping how = Shaping::Auto);

} // namespace imlui::text

module :private;

namespace imlui::text {

namespace {

constinit std::atomic<const Shaper*> shaperSet{nullptr};

/// The shaper when it takes `s` in `font` (with Always: when there is one; with Never: none), else null.
const Shaper* shaperFor(ImFont* font, std::string_view s, Shaping how = Shaping::Auto) {
    if (how == Shaping::Never) return nullptr;
    const Shaper* sh = shaperSet.load(std::memory_order_relaxed);
    return sh && font && !s.empty() && (how == Shaping::Always || (sh->takes && sh->takes(font, s))) ? sh : nullptr;
}

/// Calls f(offset, next, advance) for each code point of `s` with ImGui's advance at `size` (a '\r' or '\n' none, as
/// ImGui measures them), until it returns false.
template <class F>
void forEachPlainChar(ImFont* font, float size, std::string_view s, F&& f) {
    ImFontBaked* baked = font->GetFontBaked(size);
    const float scale = size / baked->Size;
    for (std::size_t at = 0; at < s.size();) {
        auto c = static_cast<unsigned int>(static_cast<unsigned char>(s[at]));
        std::size_t next = at + 1;
        if (c >= 0x80)
            next =
                at + static_cast<std::size_t>(std::max(1, ImTextCharFromUtf8(&c, s.data() + at, s.data() + s.size())));
        const float advance = c == '\r' || c == '\n' ? 0.0f : baked->GetCharAdvance(static_cast<ImWchar>(c)) * scale;
        if (!f(at, next, advance)) return;
        at = next;
    }
}

float plainCaretX(ImFont* font, float size, std::string_view s, std::size_t offset) {
    float x = 0.0f;
    forEachPlainChar(font, size, s, [&](std::size_t at, std::size_t, float w) {
        if (at >= offset) return false;
        x += w;
        return true;
    });
    return x;
}

} // namespace

void setShaper(const Shaper* s) { shaperSet.store(s, std::memory_order_relaxed); }

const Shaper* shaper() { return shaperSet.load(std::memory_order_relaxed); }

bool shapes(ImFont* font, std::string_view s) { return shaperFor(font, s) != nullptr; }

ImVec2 textExtent(ImFont* font, float size, std::string_view s, float wrapWidth, Shaping how) {
    if (const Shaper* sh = shaperFor(font, s, how)) return sh->size(font, size, s, wrapWidth);
    return font->CalcTextSizeA(size, std::numeric_limits<float>::max(), wrapWidth, s.data(), s.data() + s.size());
}

ImVec2 calcTextSize(std::string_view s, float wrapWidth, Shaping how) {
    ImFont* font = ImGui::GetFont();
    const Shaper* sh = shaperFor(font, s, how);
    if (!sh) return ImGui::CalcTextSize(s.data(), s.data() + s.size(), false, wrapWidth);
    ImVec2 size = sh->size(font, ImGui::GetFontSize(), s, wrapWidth);
    size.x = std::trunc(size.x + 0.99999f); // as ImGui::CalcTextSize
    return size;
}

const char* wordWrapPosition(ImFont* font, float size, std::string_view s, float wrapWidth, Shaping how) {
    if (const Shaper* sh = shaperFor(font, s, how)) return sh->wrapPosition(font, size, s, wrapWidth);
    return font->CalcWordWrapPosition(size, s.data(), s.data() + s.size(), wrapWidth);
}

void addText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view s, float wrapWidth,
             Shaping how) {
    if (const Shaper* sh = shaperFor(font, s, how)) {
        if ((color & imgui::colAlphaMask) != 0)
            sh->draw(dl, font, size, pos, color, s, wrapWidth, &dl->_CmdHeader.ClipRect);
        return;
    }
    dl->AddText(font, size, pos, color, s.data(), s.data() + s.size(), wrapWidth);
}

void addTextUnclipped(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view s) {
    if (const Shaper* sh = shaperFor(font, s)) {
        if ((color & imgui::colAlphaMask) != 0) sh->draw(dl, font, size, pos, color, s, 0.0f, nullptr);
        return;
    }
    constexpr float far = 1e30f;
    font->RenderText(dl, size, pos, color, ImVec4{-far, -far, far, far}, s.data(), s.data() + s.size());
}

void textUnformatted(std::string_view s) {
    ImFont* font = ImGui::GetFont();
    const Shaper* sh = shaperFor(font, s);
    if (!sh) {
        ImGui::TextUnformatted(s.data(), s.data() + s.size());
        return;
    }
    // ImGui::TextEx's item for text that isn't long: on the line's text baseline, wrapped at the wrap position.
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return;
    const ImVec2 pos{window->DC.CursorPos.x, window->DC.CursorPos.y + window->DC.CurrLineTextBaseOffset};
    const float wrapPos = window->DC.TextWrapPos;
    const float wrapWidth = wrapPos >= 0.0f ? ImGui::CalcWrapWidthForPos(window->DC.CursorPos, wrapPos) : 0.0f;
    const ImVec2 size = calcTextSize(s, wrapWidth);
    const ImRect bb{pos, {pos.x + size.x, pos.y + size.y}};
    ImGui::ItemSize(size, 0.0f);
    if (!ImGui::ItemAdd(bb, 0)) return;
    sh->draw(window->DrawList, font, ImGui::GetFontSize(), pos, ImGui::GetColorU32(ImGuiCol_Text), s, wrapWidth,
             &window->DrawList->_CmdHeader.ClipRect);
}

std::size_t clusterStart(std::string_view s, std::size_t at) {
    at = std::min(at, s.size());
    if (const Shaper* sh = shaperSet.load(std::memory_order_relaxed); sh && at < s.size())
        return sh->clusterStart(s, at);
    while (at > 0 && at < s.size() && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80)
        --at;
    return at;
}

float caretX(ImFont* font, float size, std::string_view s, std::size_t offset, Shaping how) {
    offset = std::min(offset, s.size());
    if (const Shaper* sh = shaperFor(font, s, how); sh && sh->caretX)
        if (const std::optional<float> x = sh->caretX(font, size, s, offset)) return *x;
    return font ? plainCaretX(font, size, s, offset) : 0.0f;
}

std::size_t offsetAtX(ImFont* font, float size, std::string_view s, float x, Shaping how) {
    if (const Shaper* sh = shaperFor(font, s, how); sh && sh->offsetAtX)
        if (const std::optional<std::size_t> offset = sh->offsetAtX(font, size, s, x)) return *offset;
    if (!font) return 0;
    std::size_t found = s.size();
    float at = 0.0f;
    forEachPlainChar(font, size, s, [&](std::size_t offset, std::size_t, float w) {
        if (x < at + w * 0.5f) {
            found = offset;
            return false;
        }
        at += w;
        return true;
    });
    return found;
}

void selectionSpans(ImFont* font, float size, std::string_view s, std::size_t from, std::size_t to,
                    std::vector<XRange>& out, Shaping how) {
    from = std::min(from, s.size());
    to = std::min(to, s.size());
    if (from > to) std::swap(from, to);
    if (from == to) return;
    if (const Shaper* sh = shaperFor(font, s, how);
        sh && sh->selectionSpans && sh->selectionSpans(font, size, s, from, to, out))
        return;
    if (!font) return;
    out.push_back({plainCaretX(font, size, s, from), plainCaretX(font, size, s, to)});
}

void clusterWidths(ImFont* font, float size, std::string_view s, std::vector<ClusterWidth>& out, Shaping how) {
    if (const Shaper* sh = shaperFor(font, s, how); sh && sh->clusterWidths && sh->clusterWidths(font, size, s, out))
        return;
    if (!font) return;
    forEachPlainChar(font, size, s, [&](std::size_t at, std::size_t, float w) {
        out.push_back({static_cast<std::uint32_t>(at), w});
        return true;
    });
}

} // namespace imlui::text
