// The text fonts design "fluent" draws with: Windows system fonts, by their file names in the OS font folder
// (imlui.theme.system_fonts). The theme's designFonts() puts them in the font set; the icons' are in imlui.theme.icons
// (fluentIconFiles).
export module imlui.theme.fluent_fonts;

import std;

export namespace imlui {

/// The system fonts design "fluent" draws with on Windows: Segoe UI Variable (its default instance, Regular) and Segoe
/// UI Semibold, Fluent's body and strong text. They can't be bundled, so they come from the OS's font folder.
inline constexpr std::string_view fluentRegularFont = "SegUIVar.ttf";
inline constexpr std::string_view fluentMediumFont = "seguisb.ttf";

} // namespace imlui
