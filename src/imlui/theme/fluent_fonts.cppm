// The text fonts design "fluent" draws with: Selawik, bundled with the library (external/fonts, imlui:/fonts/), so
// Fluent looks the same on every OS. The theme's designFonts() puts them in the font set; the icons' are in
// imlui.theme.icons (Fluent UI System Icons).
export module imlui.theme.fluent_fonts;

import std;

export namespace imlui {

/// The faces design "fluent" draws with: Selawik Regular and Semibold (Microsoft's open-source, SIL OFL 1.1 stand-in
/// for Segoe UI, with its metrics), for Fluent 2's Regular and Semibold weights. A face a theme sets in `fonts` wins.
inline constexpr std::string_view fluentRegularFont = "imlui:/fonts/Selawik-Regular.ttf";
inline constexpr std::string_view fluentMediumFont = "imlui:/fonts/Selawik-Semibold.ttf";

} // namespace imlui
