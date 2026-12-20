// Module wrapper around a private copy of stb_truetype (imstb_truetype.h, the one ImGui compiles into
// imgui_draw.cpp: same file, so the same parser, charstring interpreter and rasterizer), for imlui.theme.font_check and
// for the layers of color glyphs (imlui.theme.color_font), which ImGui's loader can't draw. Nothing else in the project
// includes the header.
//
// The copy is needed, not ImGui's: ImGui builds its copy STBTT_STATIC (nothing of it is visible outside
// imgui_draw.cpp), and its STBTT_assert aborts. Here STBTT_assert sets errno to -1, a value no library function sets,
// and AssertWatch reads it: nothing else can be declared in this fragment, and an exception can't be used
// (stb_truetype's functions are extern "C", which the MSVC exception model assumes never throw). stb_truetype's buffer
// reads are bounds-checked and clamp where they assert, so it carries on safely. This copy is STBTT_STATIC too, so its
// functions are internal to this file: the module exports forwarding functions, not using-declarations.
module;

#include <errno.h> // errno: where STBTT_assert records a failure

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_assert(x) ((x) ? (void)0 : (void)(errno = -1))
#include "imstb_truetype.h"

export module stb_truetype;

import std;

export namespace stbtt {

using ::stbtt_fontinfo;
using ::stbtt_vertex;

/// stbtt_vertex::type of a quadratic curve (STBTT_vcurve).
constexpr unsigned char vcurve = STBTT_vcurve;

int initFont(stbtt_fontinfo* info, const unsigned char* data, int offset);
/// Where font `index` of a font file starts (a collection's, .ttc; 0 for a lone font's index 0); -1 if it has none.
int fontOffsetForIndex(const unsigned char* data, int index);
int findGlyphIndex(const stbtt_fontinfo* info, int codepoint);
int getGlyphBox(const stbtt_fontinfo* info, int glyph, int* x0, int* y0, int* x1, int* y1);
int getGlyphShape(const stbtt_fontinfo* info, int glyph, stbtt_vertex** vertices);
void freeShape(const stbtt_fontinfo* info, stbtt_vertex* vertices);
/// The scale that makes the font's ascender to descender `pixels` high (ImGui's scale for a font of that size).
float scaleForPixelHeight(const stbtt_fontinfo* info, float pixels);
void getGlyphHMetrics(const stbtt_fontinfo* info, int glyph, int* advance, int* leftSideBearing);
/// The pixels `glyph`'s bitmap covers at `scaleX` by `scaleY`, y down from the baseline.
void getGlyphBitmapBox(const stbtt_fontinfo* info, int glyph, float scaleX, float scaleY, int* x0, int* y0, int* x1,
                       int* y1);
/// Rasterizes `glyph` into `out` (`w` by `h` coverage bytes, rows `stride` apart), its box as getGlyphBitmapBox()'s.
void makeGlyphBitmap(const stbtt_fontinfo* info, unsigned char* out, int w, int h, int stride, float scaleX,
                     float scaleY, int glyph);

/// What running a glyph's CFF charstring takes.
struct CharstringCost {
    std::size_t steps = 0;   ///< numbers and operators run, subroutines' included; `limit` when it would be more
    bool localSubrs = false; ///< it calls a local subroutine: in a CID font, stb_truetype looks their INDEX up first
};

/// The cost of `glyph`'s charstring, up to `limit` steps: stb_truetype runs it to its end, however far that is
/// (subroutines call others 10 levels deep, each as often as it likes). Runs the calls, what decides where they go (the
/// numbers on the stack) and the hint masks' lengths as stbtt__run_charstring does, with its own functions, and draws
/// nothing. A drawing operator that finds too few numbers ends the charstring there; here it goes on, so a broken
/// charstring may count for more than it takes, never for less. May trip an STBTT_assert.
CharstringCost charstringCost(const stbtt_fontinfo* info, int glyph, std::size_t limit);

/// Records whether an STBTT_assert trips while it lives (calls on this thread only). Restores errno when it goes.
class AssertWatch {
public:
    AssertWatch();
    ~AssertWatch();
    AssertWatch(const AssertWatch&) = delete;
    AssertWatch& operator=(const AssertWatch&) = delete;

    /// Whether an STBTT_assert tripped since this watch began.
    [[nodiscard]] bool tripped() const;

private:
    int m_saved;
};

} // namespace stbtt

module :private;

namespace stbtt {

int initFont(stbtt_fontinfo* info, const unsigned char* data, int offset) { return stbtt_InitFont(info, data, offset); }
int fontOffsetForIndex(const unsigned char* data, int index) { return stbtt_GetFontOffsetForIndex(data, index); }
int findGlyphIndex(const stbtt_fontinfo* info, int codepoint) { return stbtt_FindGlyphIndex(info, codepoint); }
int getGlyphBox(const stbtt_fontinfo* info, int glyph, int* x0, int* y0, int* x1, int* y1) {
    return stbtt_GetGlyphBox(info, glyph, x0, y0, x1, y1);
}
int getGlyphShape(const stbtt_fontinfo* info, int glyph, stbtt_vertex** vertices) {
    return stbtt_GetGlyphShape(info, glyph, vertices);
}
void freeShape(const stbtt_fontinfo* info, stbtt_vertex* vertices) { stbtt_FreeShape(info, vertices); }
float scaleForPixelHeight(const stbtt_fontinfo* info, float pixels) { return stbtt_ScaleForPixelHeight(info, pixels); }
void getGlyphHMetrics(const stbtt_fontinfo* info, int glyph, int* advance, int* leftSideBearing) {
    stbtt_GetGlyphHMetrics(info, glyph, advance, leftSideBearing);
}
void getGlyphBitmapBox(const stbtt_fontinfo* info, int glyph, float scaleX, float scaleY, int* x0, int* y0, int* x1,
                       int* y1) {
    stbtt_GetGlyphBitmapBox(info, glyph, scaleX, scaleY, x0, y0, x1, y1);
}
void makeGlyphBitmap(const stbtt_fontinfo* info, unsigned char* out, int w, int h, int stride, float scaleX,
                     float scaleY, int glyph) {
    stbtt_MakeGlyphBitmap(info, out, w, h, stride, scaleX, scaleY, glyph);
}

CharstringCost charstringCost(const stbtt_fontinfo* info, int glyph, std::size_t limit) {
    CharstringCost cost;
    bool inHeader = true;
    int maskBits = 0;
    std::array<float, 48> stack{};
    std::size_t sp = 0;
    std::array<stbtt__buf, 10> callers{};
    std::size_t depth = 0;
    stbtt__buf subrs = info->subrs;
    stbtt__buf b = stbtt__cff_index_get(info->charstrings, glyph);
    for (; b.cursor < b.size && cost.steps < limit; ++cost.steps) {
        // The loop checked the cursor; a number's first byte is read once, not again after a step back as
        // stbtt__cff_int reads it (a third of the count's time for a large CJK font).
        const int op = b.data[b.cursor++];
        if (op >= 32 || op == 28) { // a number, with stbtt__cff_int's values
            float value = 0;
            if (op <= 246) {
                value = static_cast<float>(op == 28 ? static_cast<stbtt_int16>(stbtt__buf_get16(&b)) : op - 139);
            } else if (op <= 250) {
                value = static_cast<float>((op - 247) * 256 + stbtt__buf_get8(&b) + 108);
            } else if (op <= 254) {
                value = static_cast<float>(-(op - 251) * 256 - stbtt__buf_get8(&b) - 108);
            } else {
                value = static_cast<float>(static_cast<stbtt_int32>(stbtt__buf_get32(&b))) / 0x10000;
            }
            if (sp >= stack.size()) return cost;
            stack[sp++] = value;
            continue;
        }
        switch (op) {
        case 0x0A: // callsubr
            if (!cost.localSubrs && info->fdselect.size) subrs = stbtt__cid_get_glyph_subrs(info, glyph);
            cost.localSubrs = true;
            [[fallthrough]];
        case 0x1D: // callgsubr
            if (sp < 1 || depth >= callers.size()) return cost;
            callers[depth++] = b;
            b = stbtt__get_subr(op == 0x0A ? subrs : info->gsubrs, static_cast<int>(stack[--sp]));
            if (b.size == 0) return cost;
            b.cursor = 0;
            continue; // the stack stays
        case 0x0B:    // return
            if (depth == 0) return cost;
            b = callers[--depth];
            continue;
        case 0x0E: // endchar
            return cost;
        case 0x13: // hintmask
        case 0x14: // cntrmask
            if (inHeader) maskBits += static_cast<int>(sp / 2);
            inHeader = false;
            stbtt__buf_skip(&b, (maskBits + 7) / 8);
            break;
        case 0x01: // hstem
        case 0x03: // vstem
        case 0x12: // hstemhm
        case 0x17: // vstemhm
            maskBits += static_cast<int>(sp / 2);
            break;
        case 0x04: // vmoveto
        case 0x15: // rmoveto
        case 0x16: // hmoveto
            inHeader = false;
            break;
        case 0x0C: // the operators of two bytes (flex)
            stbtt__buf_get8(&b);
            break;
        default: // the operators that draw; the reserved ones end the charstring
            break;
        }
        sp = 0;
    }
    return cost;
}

AssertWatch::AssertWatch() : m_saved{errno} { errno = 0; }
AssertWatch::~AssertWatch() { errno = m_saved; }
bool AssertWatch::tripped() const { return errno == -1; } // a libc errno (ENOMEM) set inside stbtt is no assert

} // namespace stbtt
