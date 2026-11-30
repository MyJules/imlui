// Typography: the type scales (Material 3's, and Fluent 2's mapped onto the same styles) and the Roboto text fonts.
export module imlui.theme.typography;

import std;

import imgui;
import imlui.resources;
import imlui.theme.font_library;

export namespace imlui {

enum class TextStyle : int {
    DisplayLarge,
    DisplayMedium,
    DisplaySmall,
    HeadlineLarge,
    HeadlineMedium,
    HeadlineSmall,
    TitleLarge,
    TitleMedium,
    TitleSmall,
    BodyLarge,
    BodyMedium,
    BodySmall,
    LabelLarge,
    LabelMedium,
    LabelSmall,
    Count
};

enum class Weight { Regular, Medium };

struct TextStyleInfo {
    std::string_view name;
    float size; ///< dp
    Weight weight;
    /// dp from one line's top to the next one's in multi-line text; 0: the font's own line (its size). Material's
    /// scale keeps ImGui's lines (0); Fluent 2's has its ramp's line heights.
    float lineHeight = 0;
};

/// The sizes and weights the text styles have: Material 3's type scale, or Fluent 2's (design "fluent") mapped onto the
/// same styles. The theme sets it with the design, between frames.
enum class TypeScale { Material, Fluent };
void useTypeScale(TypeScale scale);
[[nodiscard]] TypeScale typeScale();

/// Name, size and weight of a text style in the type scale in use.
[[nodiscard]] const TextStyleInfo& textStyleInfo(TextStyle s);
/// The same in `scale`.
[[nodiscard]] const TextStyleInfo& textStyleInfo(TextStyle s, TypeScale scale);

/// The style named `name` ("bodyLarge", "titleSmall", ...).
std::optional<TextStyle> textStyleFromName(std::string_view name);

/// Clears the font atlas, points the font library at `resources` (see resetFontLibrary()) and loads the built-in
/// Roboto Regular/Medium (`imlui:/fonts/Roboto-Regular.ttf`, `-Medium.ttf`) as the faces in use. Fonts are
/// rasterized on demand at any size (ImGui 1.92), so one source per weight is enough. `resources` (its mounts) must
/// outlive the font atlas. Call before loadIcons() and before the first frame. A theme's FontSet replaces the faces
/// when the theme is applied.
void loadFonts(const Resources& resources);

/// The font of style `s`: the face override of the scope (FontFaceScope), else the theme's face for its weight;
/// ImGui's current font before loadFonts().
[[nodiscard]] ImFont* font(TextStyle s);
/// The largest text size in pixels: ImGui's own limit for a pushed font (IMGUI_FONT_SIZE_MAX), which fontPixels()
/// keeps to as well, so text measured or drawn with an explicit size never outgrows what PushFont() gives. Together
/// with font_check's maxGlyphExtent() it bounds a glyph's bitmap to half the side of ImGui's 8192-pixel font atlas:
/// the size is the theme's fontScale times the zoom times the monitor scale times the style's size, which reaches
/// thousands of pixels at the extremes (57dp displayLarge x 4 x 3 x a 2x monitor), and a glyph larger than the atlas
/// trips ImGui's "Out of texture memory" assert.
inline constexpr float maxTextPixels = 512.0f;

/// Size to pass to ImGui::PushFont (dp, before global scale factors).
[[nodiscard]] float fontSize(TextStyle s);
/// Final pixel size, for ImDrawList::AddText with an explicit font: at most maxTextPixels.
[[nodiscard]] float fontPixels(float sizeDp);
[[nodiscard]] float fontPixels(TextStyle s);
/// ImGui::GetFontSize() inside pushFont(s), without pushing it: fontPixels(s) rounded to a whole pixel and kept in
/// 1..maxTextPixels, as ImGui does (UpdateCurrentFontSize). The height of a line of `s` text in an ImGui item.
[[nodiscard]] float linePixels(TextStyle s);
void pushFont(TextStyle s);
/// The pixels from one line's top to the next one's in multi-line `s` text: the type scale's lineHeight (Fluent 2's
/// ramp, in proportion to linePixels(), so it follows fontScale, the zoom and the monitor), else linePixels(s) (ImGui's
/// own line, Material). Whole pixels.
[[nodiscard]] float lineAdvance(TextStyle s);

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Material 3 type scale (Roboto: Regular for display/headline/body, Medium for titles/labels).
constexpr std::array<TextStyleInfo, static_cast<int>(TextStyle::Count)> textStyles = {{
    {"displayLarge", 57, Weight::Regular},
    {"displayMedium", 45, Weight::Regular},
    {"displaySmall", 36, Weight::Regular},
    {"headlineLarge", 32, Weight::Regular},
    {"headlineMedium", 28, Weight::Regular},
    {"headlineSmall", 24, Weight::Regular},
    {"titleLarge", 22, Weight::Regular},
    {"titleMedium", 16, Weight::Medium},
    {"titleSmall", 14, Weight::Medium},
    {"bodyLarge", 16, Weight::Regular},
    {"bodyMedium", 14, Weight::Regular},
    {"bodySmall", 12, Weight::Regular},
    {"labelLarge", 14, Weight::Medium},
    {"labelMedium", 12, Weight::Medium},
    {"labelSmall", 11, Weight::Medium},
}};

/// Fluent 2's type ramp (packages/tokens/src/global/typographyStyles.ts of microsoft/fluentui, Regular and Semibold;
/// Medium is the Semibold face under Fluent) on the same styles: display = display 68 / largeTitle 40 / title1 32,
/// headline = title2 28 / title3 24 / subtitle1 20, title = subtitle1 20 / subtitle2 16 / body1Strong 14, body =
/// body2 16 / body1 14 / caption1 12, label = body1Strong 14 / caption1Strong 12 / caption2Strong 10.
constexpr std::array<TextStyleInfo, static_cast<int>(TextStyle::Count)> fluentTextStyles = {{
    {"displayLarge", 68, Weight::Medium, 92},
    {"displayMedium", 40, Weight::Medium, 52},
    {"displaySmall", 32, Weight::Medium, 40},
    {"headlineLarge", 28, Weight::Medium, 36},
    {"headlineMedium", 24, Weight::Medium, 32},
    {"headlineSmall", 20, Weight::Medium, 28},
    {"titleLarge", 20, Weight::Medium, 28},
    {"titleMedium", 16, Weight::Medium, 22},
    {"titleSmall", 14, Weight::Medium, 20},
    {"bodyLarge", 16, Weight::Regular, 22},
    {"bodyMedium", 14, Weight::Regular, 20},
    {"bodySmall", 12, Weight::Regular, 16},
    {"labelLarge", 14, Weight::Medium, 20},
    {"labelMedium", 12, Weight::Medium, 16},
    {"labelSmall", 10, Weight::Medium, 14},
}};

TypeScale currentScale = TypeScale::Material;

} // namespace

void useTypeScale(TypeScale scale) { currentScale = scale; }
TypeScale typeScale() { return currentScale; }

const TextStyleInfo& textStyleInfo(TextStyle s) { return textStyleInfo(s, currentScale); }
const TextStyleInfo& textStyleInfo(TextStyle s, TypeScale scale) {
    const auto i = static_cast<std::size_t>(s);
    return scale == TypeScale::Fluent ? fluentTextStyles[i] : textStyles[i];
}

std::optional<TextStyle> textStyleFromName(std::string_view name) {
    for (std::size_t i = 0; i < static_cast<std::size_t>(TextStyle::Count); ++i)
        if (textStyles[i].name == name) return static_cast<TextStyle>(i);
    return std::nullopt;
}

void loadFonts(const Resources& resources) {
    ImGui::GetIO().Fonts->Clear();
    resetFontLibrary(resources);
    useFontSet({});
}

ImFont* font(TextStyle s) {
    if (ImFont* f = faceOverride()) return f;
    ImFont* f = textStyleInfo(s).weight == Weight::Medium ? mediumFace() : regularFace();
    return f ? f : ImGui::GetFont();
}
float fontSize(TextStyle s) { return textStyleInfo(s).size; }
float fontPixels(float sizeDp) {
    const ImGuiStyle& st = ImGui::GetStyle();
    // The same products in the same order as ImGui's (FontSizeBase * FontScaleMain * FontScaleDpi), so linePixels()
    // matches GetFontSize() to the bit.
    return std::min(sizeDp * st.FontScaleMain * st.FontScaleDpi, maxTextPixels);
}
float fontPixels(TextStyle s) { return fontPixels(fontSize(s)); }
float lineAdvance(TextStyle s) {
    const TextStyleInfo& info = textStyleInfo(s);
    const float line = linePixels(s);
    if (!(info.lineHeight > info.size) || !(info.size > 0)) return line;
    return std::max(line, std::round(line * info.lineHeight / info.size));
}

float linePixels(TextStyle s) {
    // IM_ROUND, then ImGui's clamp: (float)(int)(v + 0.5f) is floor(v + 0.5f) for the positive sizes here.
    return std::clamp(std::floor(fontPixels(s) + 0.5f), 1.0f, maxTextPixels);
}
void pushFont(TextStyle s) { ImGui::PushFont(font(s), fontSize(s)); }

} // namespace imlui
