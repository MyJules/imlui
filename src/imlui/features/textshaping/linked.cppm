// The textshaping feature as an add-on (imlui.features.linked): what a program that links it (imlui_add_app's FEATURES
// textshaping) lists in its generated linkedFeatures(). It has no Lua functions and no files: when the program
// registers its element types (registerTypes), it gives the core its shaper (imlui.text.shaping), and the font library
// its hook for the faces it removes (their glyph fonts go with them).
export module imlui.features.textshaping.linked;

import std;

import imlui.features.linked;
import imlui.features.textshaping.shaper;
import imlui.text.shaping;
import imlui.theme.font_library;
import imlui.types.registry;

export namespace imlui::textshaping {

/// Gives the core the shaper (the registry itself gets no type).
inline void registerTypes(TypeRegistry&) {
    setFontRemovedHook(&faceRemoved);
    text::setShaper(&shaper());
}

/// The textshaping feature in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "textshaping",
    .permissions = {},
    .registerTypes = &registerTypes,
};

} // namespace imlui::textshaping
