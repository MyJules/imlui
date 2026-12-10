// What an icon pack is: an icon font and its codepoints. Its names are its own (Material Icons Round's in the pack
// "material", Fluent UI System Icons' in "fluent"): no pack translates another's names. imlui.theme.icons resolves
// names against the packs the program links (imlui.theme.linked_icons); docs/theming.md, "Icons".
export module imlui.theme.icon_pack;

import std;

export namespace imlui {

struct IconPack {
    /// What names it: a design's iconPack, a qualified icon name ("fluent:dismiss"), iconPacks() in Lua. Lowercase
    /// letters, digits and _ (imlui_add_icon_pack checks the same for the CMake name, which should be this one).
    std::string name;
    std::string font;       ///< its icon font's resource name ("imlui:/fonts/FluentSystemIcons-Regular.ttf")
    /// The resource name of its name -> codepoint table ("imlui:/fonts/FluentSystemIcons-Regular.codepoints"): one
    /// "name hex" pair per line, as Material Icons ships it. Code points must be below
    /// U+10000 (ImGui's ImWchar is 16-bit): one beyond U+FFFF is skipped when the table is read, with a warning.
    std::string codepoints;
    /// The design sizes (px) the font has each icon at, as a `_<size>` suffix of the codepoints' names ("dismiss_20");
    /// empty: the names have no suffix. The size nearest the pixels drawn is used, a tie going to the one listed first;
    /// a name missing at that size takes the next nearest.
    std::vector<int> sizes;
    /// Whether a glyph is centered on its ink box (an icon font made for UI, whose glyphs needn't share a line box);
    /// false: on its line box, as Material Icons' glyphs are designed to sit.
    bool centerInk = true;
};

} // namespace imlui
