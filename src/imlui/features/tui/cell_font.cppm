// The fonts of a terminal: an ImFontLoader that ignores the font files and makes every glyph one or two cells wide.
//
// Each glyph gets a pixel of its own in the atlas, for its identity rather than its look: the cell renderer reads the
// character (and the face) of a quad back from its texture coordinates.
// Glyphs are made when first drawn, as for any font: the braille dots of charts and canvas lines (U+2800..U+28FF,
// imlui.draw.dots) and the block eighths of bars (U+2581..U+2588) too: a pixel each when they first show (272 at most,
// a few hundred pixels of the atlas), nothing at startup.
module;
// ImFontLoader and the atlas packer: no one but a font loader needs them, so imlui's wrapper has none of it.
#include "imgui_internal.h"
export module imlui.features.tui.cell_font;

import std;
import imgui;
import imlui.draw.dots;
import imlui.features.tui.cells;

export namespace imlui::terminal {

/// How many cells the terminal draws `c` in: 1, 2 (East Asian wide, emoji) or 0 (combining, control).
[[nodiscard]] int cellsOf(char32_t c);

/// Makes the current context's font atlas (every face, the icon packs' too) measure and draw in cells. Call once the
/// context has its fonts; faces added later take it too.
void useCellFonts();

/// The character shown for a glyph of an icon font (a private-use code point), and any other character itself. Knows
/// the Material Icons; the Fluent pack gives the same code points to other icons.
[[nodiscard]] char32_t shownAs(char32_t c);

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

// The dots divide the cells these fonts draw in.
static_assert(draw::dotCellWidth == cellWidth && draw::dotCellHeight == cellHeight);

namespace {

struct CodeRange {
    char32_t first, last;
};

/// Characters drawn over the one before them: combining marks, joiners, variation selectors.
constexpr std::array combiningRanges = std::to_array<CodeRange>({
    {0x0300, 0x036F}, {0x0483, 0x0489},   {0x0591, 0x05BD}, {0x05BF, 0x05BF}, {0x05C1, 0x05C2}, {0x05C4, 0x05C5},
    {0x05C7, 0x05C7}, {0x0610, 0x061A},   {0x064B, 0x065F}, {0x0670, 0x0670}, {0x06D6, 0x06DC}, {0x06DF, 0x06E4},
    {0x06E7, 0x06E8}, {0x06EA, 0x06ED},   {0x0711, 0x0711}, {0x0730, 0x074A}, {0x0900, 0x0902}, {0x093A, 0x093A},
    {0x093C, 0x093C}, {0x0941, 0x0948},   {0x094D, 0x094D}, {0x0951, 0x0957}, {0x0E31, 0x0E31}, {0x0E34, 0x0E3A},
    {0x0E47, 0x0E4E}, {0x1160, 0x11FF},   {0x1AB0, 0x1AFF}, {0x1DC0, 0x1DFF}, {0x200B, 0x200F}, {0x202A, 0x202E},
    {0x2060, 0x2064}, {0x20D0, 0x20F0},   {0x302A, 0x302D}, {0x3099, 0x309A}, {0xFE00, 0xFE0F}, {0xFE20, 0xFE2F},
    {0xFEFF, 0xFEFF}, {0xE0100, 0xE01EF},
});

/// East Asian Width W and F (UAX #11), neighbors joined where what lies between is unassigned.
constexpr std::array wideRanges = std::to_array<CodeRange>({
    {0x1100, 0x115F},   {0x231A, 0x231B},   {0x2329, 0x232A},   {0x23E9, 0x23EC},   {0x23F0, 0x23F0},
    {0x23F3, 0x23F3},   {0x25FD, 0x25FE},   {0x2614, 0x2615},   {0x2630, 0x2637},   {0x2648, 0x2653},
    {0x267F, 0x267F},   {0x268A, 0x268F},   {0x2693, 0x2693},   {0x26A1, 0x26A1},   {0x26AA, 0x26AB},
    {0x26BD, 0x26BE},   {0x26C4, 0x26C5},   {0x26CE, 0x26CE},   {0x26D4, 0x26D4},   {0x26EA, 0x26EA},
    {0x26F2, 0x26F3},   {0x26F5, 0x26F5},   {0x26FA, 0x26FA},   {0x26FD, 0x26FD},   {0x2705, 0x2705},
    {0x270A, 0x270B},   {0x2728, 0x2728},   {0x274C, 0x274C},   {0x274E, 0x274E},   {0x2753, 0x2755},
    {0x2757, 0x2757},   {0x2795, 0x2797},   {0x27B0, 0x27B0},   {0x27BF, 0x27BF},   {0x2B1B, 0x2B1C},
    {0x2B50, 0x2B50},   {0x2B55, 0x2B55},   {0x2E80, 0x303E},   {0x3041, 0x3247},   {0x3250, 0xA4CF},
    {0xA960, 0xA97F},   {0xAC00, 0xD7A3},   {0xF900, 0xFAFF},   {0xFE10, 0xFE19},   {0xFE30, 0xFE6F},
    {0xFF01, 0xFF60},   {0xFFE0, 0xFFE6},   {0x16FE0, 0x18DFF}, {0x1AFF0, 0x1B2FF}, {0x1F004, 0x1F004},
    {0x1F0CF, 0x1F0CF}, {0x1F18E, 0x1F18E}, {0x1F191, 0x1F19A}, {0x1F200, 0x1F320}, {0x1F32D, 0x1F335},
    {0x1F337, 0x1F37C}, {0x1F37E, 0x1F393}, {0x1F3A0, 0x1F3CA}, {0x1F3CF, 0x1F3D3}, {0x1F3E0, 0x1F3F0},
    {0x1F3F4, 0x1F3F4}, {0x1F3F8, 0x1F43E}, {0x1F440, 0x1F440}, {0x1F442, 0x1F4FC}, {0x1F4FF, 0x1F53D},
    {0x1F54B, 0x1F54E}, {0x1F550, 0x1F567}, {0x1F57A, 0x1F57A}, {0x1F595, 0x1F596}, {0x1F5A4, 0x1F5A4},
    {0x1F5FB, 0x1F64F}, {0x1F680, 0x1F6C5}, {0x1F6CC, 0x1F6CC}, {0x1F6D0, 0x1F6D2}, {0x1F6D5, 0x1F6DF},
    {0x1F6EB, 0x1F6EC}, {0x1F6F4, 0x1F6FC}, {0x1F7E0, 0x1F7F0}, {0x1F90C, 0x1F93A}, {0x1F93C, 0x1F945},
    {0x1F947, 0x1F9FF}, {0x1FA70, 0x1FAFF}, {0x20000, 0x3FFFD},
});

struct IconChar {
    char32_t icon, shown;
};

/// Material Icons by code point (external/fonts/MaterialIconsRound-Regular.codepoints). Characters one cell wide
/// everywhere, from the sets consoles have had since DOS where one fits.
constexpr std::array iconChars = std::to_array<IconChar>({
    {0xE000, U'!'}, // error
    {0xE001, U'!'}, // error_outline
    {0xE002, U'⚠'}, // warning
    {0xE01F, U'»'}, // fast_forward
    {0xE020, U'«'}, // fast_rewind
    {0xE028, U'↻'}, // loop
    {0xE033, U'ø'}, // not_interested
    {0xE034, U'‖'}, // pause
    {0xE037, U'►'}, // play_arrow
    {0xE044, U'»'}, // skip_next
    {0xE045, U'«'}, // skip_previous
    {0xE047, U'■'}, // stop
    {0xE04D, U'♪'}, // volume_down
    {0xE04E, U'♪'}, // volume_mute
    {0xE04F, U'ø'}, // volume_off
    {0xE050, U'♫'}, // volume_up
    {0xE0BE, U'✉'}, // email
    {0xE0C8, U'♦'}, // location_on
    {0xE145, U'+'}, // add
    {0xE147, U'⊕'}, // add_circle
    {0xE148, U'⊕'}, // add_circle_outline
    {0xE14B, U'ø'}, // block
    {0xE14C, U'×'}, // clear
    {0xE152, U'≡'}, // filter_list
    {0xE153, U'⚑'}, // flag
    {0xE157, U'∞'}, // link
    {0xE158, U'✉'}, // mail
    {0xE15A, U'↷'}, // redo
    {0xE15B, U'−'}, // remove
    {0xE15C, U'⊖'}, // remove_circle
    {0xE15D, U'⊖'}, // remove_circle_outline
    {0xE161, U'↓'}, // save
    {0xE163, U'►'}, // send
    {0xE164, U'≡'}, // sort
    {0xE166, U'↶'}, // undo
    {0xE192, U'◷'}, // access_time
    {0xE25D, U'≡'}, // drag_handle
    {0xE2C4, U'↓'}, // file_download
    {0xE2C6, U'↑'}, // file_upload
    {0xE2C7, U'■'}, // folder
    {0xE2C8, U'□'}, // folder_open
    {0xE313, U'▼'}, // keyboard_arrow_down
    {0xE314, U'◄'}, // keyboard_arrow_left
    {0xE315, U'►'}, // keyboard_arrow_right
    {0xE316, U'▲'}, // keyboard_arrow_up
    {0xE31B, U'↵'}, // keyboard_return
    {0xE3A9, U'☼'}, // brightness_4
    {0xE3AA, U'☼'}, // brightness_5
    {0xE3C6, U'□'}, // crop_square
    {0xE3C9, U'✎'}, // edit
    {0xE405, U'♫'}, // music_note
    {0xE429, U'≡'}, // tune
    {0xE430, U'☼'}, // wb_sunny
    {0xE518, U'☼'}, // light_mode
    {0xE51C, U'☾'}, // dark_mode
    {0xE55F, U'♦'}, // place
    {0xE5C4, U'←'}, // arrow_back
    {0xE5C5, U'▼'}, // arrow_drop_down
    {0xE5C7, U'▲'}, // arrow_drop_up
    {0xE5C8, U'→'}, // arrow_forward
    {0xE5C9, U'×'}, // cancel
    {0xE5CA, U'✓'}, // check
    {0xE5CB, U'‹'}, // chevron_left
    {0xE5CC, U'›'}, // chevron_right
    {0xE5CD, U'×'}, // close
    {0xE5CE, U'▲'}, // expand_less
    {0xE5CF, U'▼'}, // expand_more
    {0xE5D0, U'□'}, // fullscreen
    {0xE5D2, U'≡'}, // menu
    {0xE5D4, U'⋮'}, // more_vert
    {0xE5D5, U'↻'}, // refresh
    {0xE5D7, U'↕'}, // unfold_more
    {0xE5D8, U'↑'}, // arrow_upward
    {0xE5DB, U'↓'}, // arrow_downward
    {0xE5DC, U'«'}, // first_page
    {0xE5DD, U'»'}, // last_page
    {0xE5DE, U'◄'}, // arrow_left
    {0xE5DF, U'►'}, // arrow_right
    {0xE5E0, U'‹'}, // arrow_back_ios
    {0xE5E1, U'›'}, // arrow_forward_ios
    {0xE627, U'↻'}, // sync
    {0xE7EF, U'☺'}, // group
    {0xE7F4, U'♪'}, // notifications
    {0xE7FB, U'☺'}, // people
    {0xE7FD, U'☺'}, // person
    {0xE80D, U'↗'}, // share
    {0xE834, U'☑'}, // check_box
    {0xE835, U'☐'}, // check_box_outline_blank
    {0xE836, U'○'}, // radio_button_unchecked
    {0xE837, U'◉'}, // radio_button_checked
    {0xE838, U'★'}, // star
    {0xE839, U'★'}, // star_half
    {0xE83A, U'☆'}, // star_border
    {0xE853, U'☺'}, // account_circle
    {0xE86C, U'✓'}, // check_circle
    {0xE872, U'⌫'}, // delete
    {0xE876, U'✓'}, // done
    {0xE878, U'▦'}, // event
    {0xE87D, U'♥'}, // favorite
    {0xE87E, U'♡'}, // favorite_border
    {0xE887, U'?'}, // help
    {0xE88A, U'⌂'}, // home
    {0xE88E, U'i'}, // info
    {0xE896, U'≡'}, // list
    {0xE89E, U'↗'}, // open_in_new
    {0xE8AC, U'○'}, // power_settings_new
    {0xE8B5, U'◷'}, // schedule
    {0xE8B6, U'⌕'}, // search
    {0xE8B8, U'⚙'}, // settings
    {0xE8D4, U'↔'}, // swap_horiz
    {0xE8D5, U'↕'}, // swap_vert
    {0xE8E3, U'↘'}, // trending_down
    {0xE8E5, U'↗'}, // trending_up
    {0xE8F4, U'◉'}, // visibility
    {0xE8F5, U'○'}, // visibility_off
    {0xE8FD, U'?'}, // help_outline
    {0xE8FF, U'+'}, // zoom_in
    {0xE900, U'−'}, // zoom_out
    {0xE909, U'▣'}, // indeterminate_check_box
    {0xE92D, U'✓'}, // check_circle_outline
    {0xE930, U'□'}, // maximize
    {0xE931, U'_'}, // minimize
    {0xE935, U'▦'}, // calendar_today
    {0xE945, U'⋮'}, // drag_indicator
    {0xE9B0, U'▦'}, // grid_view
    {0xE9BA, U'→'}, // logout
    {0xEA77, U'→'}, // login
    {0xEAE1, U'…'}, // more_horiz
    {0xEBCC, U'▦'}, // calendar_month
    {0xEF4A, U'●'}, // circle
    {0xF06F, U'☆'}, // star_outline
    {0xF090, U'↓'}, // download
    {0xF09B, U'↑'}, // upload
});
static_assert(std::ranges::is_sorted(combiningRanges, {}, &CodeRange::first));
static_assert(std::ranges::is_sorted(wideRanges, {}, &CodeRange::first));
static_assert(std::ranges::is_sorted(iconChars, {}, &IconChar::icon));

bool inRanges(std::span<const CodeRange> ranges, char32_t c) {
    const auto it = std::ranges::upper_bound(ranges, c, {}, &CodeRange::first);
    return it != ranges.begin() && c <= std::prev(it)->last;
}

/// A glyph's index is its code point: every font has every character. But 0 (ImGui's "none") and the tab, which ImGui
/// makes of spaces when the font has none.
int cellGlyphIndex(ImFontAtlas*, ImFontConfig*, ImWchar codepoint) {
    return codepoint == '\t' ? 0 : static_cast<int>(codepoint);
}

bool cellGlyphExists(ImFontAtlas*, ImFontConfig*, int index) { return index != 0; }

/// The line metrics of every size: the glyphs' box is a cell from the line's top, its baseline a quarter above the
/// bottom (rich text lines up fonts by it).
bool initCellMetrics(ImFontAtlas*, ImFontConfig*, ImFontBaked* baked, void*) {
    baked->Ascent = cellHeight * 0.75f;
    baked->Descent = -cellHeight * 0.25f;
    return true;
}

bool loadCellGlyph(ImFontAtlas* atlas, ImFontConfig* src, ImFontBaked* baked, void*, int index, ImFontGlyph* glyph,
                   float* advance) {
    const auto c = static_cast<char32_t>(index);
    const int cells = cellsOf(c);
    const float width = static_cast<float>(cells) * cellWidth;
    if (advance) { // the width alone, of a font at a large size
        *advance = width;
        return true;
    }
    glyph->AdvanceX = width;
    if (cells == 0 || c == U' ' || c == 0x00A0 || c == 0x3000 || (c >= 0x2000 && c <= 0x200A)) return true;
    const ImFontAtlasRectId place = ImFontAtlasPackAddRect(atlas, 1, 1);
    if (place == ImFontAtlasRectId_Invalid) return false;
    glyph->X1 = width;
    glyph->Y1 = cellHeight;
    glyph->Visible = true;
    glyph->PackId = place;
    constexpr unsigned char opaque = 255;
    ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, src, glyph, ImFontAtlasPackGetRect(atlas, place), &opaque,
                                       ImTextureFormat_Alpha8, 1);
    return true;
}

} // namespace

int cellsOf(char32_t c) {
    if (c < 0x20 || (c >= 0x7F && c < 0xA0)) return 0;
    if (c < 0x300) return 1;
    if (inRanges(combiningRanges, c)) return 0;
    return inRanges(wideRanges, c) ? 2 : 1;
}

void useCellFonts() {
    static const ImFontLoader loader = [] {
        ImFontLoader l;
        l.Name = "terminal cells";
        l.FontSrcGetGlyphIndexFromCodepoint = cellGlyphIndex;
        l.FontSrcContainsGlyph = cellGlyphExists;
        l.FontBakedInit = initCellMetrics;
        l.FontBakedLoadGlyph = loadCellGlyph;
        return l;
    }();
    ImGui::GetIO().Fonts->SetFontLoader(&loader);
}

char32_t shownAs(char32_t c) {
    if (c < 0xE000 || c > 0xF8FF) return c;
    const auto it = std::ranges::lower_bound(iconChars, c, {}, &IconChar::icon);
    return it != iconChars.end() && it->icon == c ? it->shown : U'•';
}

} // namespace imlui::terminal
