// Module wrapper around a private copy of stb_truetype (imstb_truetype.h, the one ImGui compiles into
// imgui_draw.cpp: same file, so the same parser and charstring interpreter), for imlui.theme.font_check. Nothing else
// in the project includes the header.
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

export namespace stbtt {

using ::stbtt_fontinfo;
using ::stbtt_vertex;

/// stbtt_vertex::type of a quadratic curve (STBTT_vcurve).
constexpr unsigned char vcurve = STBTT_vcurve;

int initFont(stbtt_fontinfo* info, const unsigned char* data, int offset);
int findGlyphIndex(const stbtt_fontinfo* info, int codepoint);
int getGlyphBox(const stbtt_fontinfo* info, int glyph, int* x0, int* y0, int* x1, int* y1);
int getGlyphShape(const stbtt_fontinfo* info, int glyph, stbtt_vertex** vertices);
void freeShape(const stbtt_fontinfo* info, stbtt_vertex* vertices);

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
int findGlyphIndex(const stbtt_fontinfo* info, int codepoint) { return stbtt_FindGlyphIndex(info, codepoint); }
int getGlyphBox(const stbtt_fontinfo* info, int glyph, int* x0, int* y0, int* x1, int* y1) {
    return stbtt_GetGlyphBox(info, glyph, x0, y0, x1, y1);
}
int getGlyphShape(const stbtt_fontinfo* info, int glyph, stbtt_vertex** vertices) {
    return stbtt_GetGlyphShape(info, glyph, vertices);
}
void freeShape(const stbtt_fontinfo* info, stbtt_vertex* vertices) { stbtt_FreeShape(info, vertices); }

AssertWatch::AssertWatch() : m_saved{errno} { errno = 0; }
AssertWatch::~AssertWatch() { errno = m_saved; }
bool AssertWatch::tripped() const { return errno == -1; } // a libc errno (ENOMEM) set inside stbtt is no assert

} // namespace stbtt
