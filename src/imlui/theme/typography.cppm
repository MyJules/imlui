// Typography: the type scale in use (each design brings its own as data, imlui.theme.theme's Design; the theme sets its
// design's) and the text fonts (the font library's built-in faces, the default design's, until a theme names others).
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
    float size; ///< dp, the em's, as in the design specs, CSS and Android (the font library scales every font to it)
    Weight weight;
    /// dp from one line's top to the next one's in multi-line text (Material's and Fluent 2's scales give their
    /// designs'); 0: the font size, ImGui's own line, which is tight: the letters of two lines can touch.
    float lineHeight = 0;

    friend bool operator==(const TextStyleInfo&, const TextStyleInfo&) = default;
};

/// A type scale: the size, weight and line height of every text style, indexed by TextStyle. A design maps its own
/// type ramp onto these styles (imlui.theme.theme's Design::typeScale); each entry's `name` is the style's Lua name,
/// as baseTypeScale() has it.
using TypeScale = std::array<TextStyleInfo, static_cast<std::size_t>(TextStyle::Count)>;

/// The design-neutral type scale: every style named, at the 16dp base size, Regular. A Design's default, and the type
/// scale in use until a design's replaces it (imlui.theme.theme's registerDesign() of the default theme's design, at
/// static initialization, does so before any theme applies).
[[nodiscard]] const TypeScale& baseTypeScale();

/// Makes `scale` the type scale in use (a copy). The theme sets its design's, between frames.
void useTypeScale(const TypeScale& scale);
/// The type scale in use.
[[nodiscard]] const TypeScale& typeScale();

/// Name, size and weight of a text style in the type scale in use.
[[nodiscard]] const TextStyleInfo& textStyleInfo(TextStyle s);
/// The same in `scale`.
[[nodiscard]] const TextStyleInfo& textStyleInfo(TextStyle s, const TypeScale& scale);

/// The style named `name` ("bodyLarge", "titleSmall", ...).
std::optional<TextStyle> textStyleFromName(std::string_view name);

/// Clears the font atlas, points the font library at `resources` (see resetFontLibrary()) and loads the built-in faces
/// (setBuiltinFaces(): the default design's, Material's Roboto at `imlui:/fonts/Roboto-Regular.ttf` and `-Medium.ttf`;
/// ImGui's default font when there are none) as the faces in use. Fonts are
/// rasterized on demand at any size (ImGui 1.92), so one source per weight is enough. `resources` (its mounts) must
/// outlive the font atlas. Call before loadIcons() and before the first frame. A theme's FontSet replaces the faces
/// when the theme is applied.
void loadFonts(const Resources& resources);

/// The font of style `s`: the face override of the scope (FontFaceScope), else the theme's face for its weight;
/// ImGui's current font before loadFonts().
[[nodiscard]] ImFont* font(TextStyle s);
/// The largest text size in pixels: ImGui's own limit for a pushed font (IMGUI_FONT_SIZE_MAX), which fontPixels()
/// keeps to as well, so text measured or drawn with an explicit size never outgrows what PushFont() gives. Together
/// with checkFont()'s limit on a glyph's size it keeps a glyph's bitmap well inside ImGui's 8192-pixel font atlas:
/// the size is the theme's fontScale times the zoom times the monitor scale times the style's size, which reaches
/// thousands of pixels at the extremes (57dp displayLarge x 4 x 3 x a 2x monitor), and a glyph larger than the atlas
/// trips ImGui's "Out of texture memory" assert.
inline constexpr float maxTextPixels = 512.0f;

/// Size to pass to ImGui::PushFont (dp, before global scale factors): the style's, or the TextSizeScope's.
[[nodiscard]] float fontSize(TextStyle s);

/// For the lifetime of the scope, every text style is `sizeDp` large (a `Text`'s `size`): fontSize(), fontPixels(),
/// linePixels(), pushFont() and lineAdvance() (a ramp's line height in proportion) take it; the face and weight stay
/// the style's. Fonts are rasterized at the size they are drawn at, so it is as crisp as a type-scale size, up to
/// maxTextPixels. A size that isn't positive and finite changes nothing. Scopes nest.
class TextSizeScope {
public:
    explicit TextSizeScope(float sizeDp);
    ~TextSizeScope();
    TextSizeScope(const TextSizeScope&) = delete;
    TextSizeScope& operator=(const TextSizeScope&) = delete;

private:
    float m_previous = 0.0f;
    bool m_active = false;
};
/// `sizeDp` in pixels, at most maxTextPixels.
[[nodiscard]] float fontPixels(float sizeDp);
/// Final pixel size, for ImDrawList::AddText with an explicit font: in 1..maxTextPixels (ImGui rounds a size to bake
/// its glyphs at, and asserts on 0).
[[nodiscard]] float fontPixels(TextStyle s);
/// ImGui::GetFontSize() inside pushFont(s), without pushing it: fontPixels(s) rounded to a whole pixel and kept in
/// 1..maxTextPixels, as ImGui does (UpdateCurrentFontSize). The height of a line of `s` text in an ImGui item.
[[nodiscard]] float linePixels(TextStyle s);
void pushFont(TextStyle s);
/// The pixels from one line's top to the next one's in multi-line `s` text: the type scale's lineHeight, in proportion
/// to linePixels() (so it follows fontScale, the zoom and the monitor), else linePixels(s). Whole pixels.
[[nodiscard]] float lineAdvance(TextStyle s);

/// How far a line's letters reach above and below it, at most: a line is as high as its font size, and an accented
/// capital's accent and a descender's end lie outside it (up to 0.2 of the size in Latin, Greek and Cyrillic). What
/// clips a line (an input, a cut text) leaves this much around it. Whole pixels.
[[nodiscard]] float lineOverhang(TextStyle s);

/// Like pushFont(s), but ImGui's lines are lineAdvance(s) high, for a multi-line input: ImGui spaces its lines by the
/// font size and has no line height of its own. ImGui::PopFont() after. The same letters as pushFont(s)'s, each
/// centered in its line.
void pushMultilineFont(TextStyle s);
/// ImGui::GetFontSize() inside pushMultilineFont(s), without pushing it: lineAdvance(s), at most maxTextPixels;
/// linePixels(s) when the type scale gives no line height or the face isn't the font library's.
[[nodiscard]] float multilinePixels(TextStyle s);

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// The design-neutral scale (baseTypeScale()): each style's Lua name, at ImGui's 16dp base size, Regular.
constexpr TypeScale textStyles = {{
    {"displayLarge", 16, Weight::Regular},
    {"displayMedium", 16, Weight::Regular},
    {"displaySmall", 16, Weight::Regular},
    {"headlineLarge", 16, Weight::Regular},
    {"headlineMedium", 16, Weight::Regular},
    {"headlineSmall", 16, Weight::Regular},
    {"titleLarge", 16, Weight::Regular},
    {"titleMedium", 16, Weight::Regular},
    {"titleSmall", 16, Weight::Regular},
    {"bodyLarge", 16, Weight::Regular},
    {"bodyMedium", 16, Weight::Regular},
    {"bodySmall", 16, Weight::Regular},
    {"labelLarge", 16, Weight::Regular},
    {"labelMedium", 16, Weight::Regular},
    {"labelSmall", 16, Weight::Regular},
}};

/// The type scale text measures and draws with: a function-local static, as theme.cppm's currentTheme(), because
/// registerDesign() sets it during static initialization, possibly before this module's globals are initialized.
TypeScale& currentScale() {
    static TypeScale scale = textStyles;
    return scale;
}
float sizeOverride = 0.0f; ///< TextSizeScope's size (dp); 0: none (main thread only, like all ImGui code)

} // namespace

const TypeScale& baseTypeScale() { return textStyles; }

void useTypeScale(const TypeScale& scale) { currentScale() = scale; }
const TypeScale& typeScale() { return currentScale(); }

const TextStyleInfo& textStyleInfo(TextStyle s) { return textStyleInfo(s, currentScale()); }
const TextStyleInfo& textStyleInfo(TextStyle s, const TypeScale& scale) { return scale[static_cast<std::size_t>(s)]; }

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
float fontSize(TextStyle s) { return sizeOverride > 0.0f ? sizeOverride : textStyleInfo(s).size; }

TextSizeScope::TextSizeScope(float sizeDp) {
    if (!(sizeDp > 0.0f) || !std::isfinite(sizeDp)) return;
    m_previous = std::exchange(sizeOverride, sizeDp);
    m_active = true;
}

TextSizeScope::~TextSizeScope() {
    if (m_active) sizeOverride = m_previous;
}
float fontPixels(float sizeDp) {
    const ImGuiStyle& st = ImGui::GetStyle();
    // The same products in the same order as ImGui's (FontSizeBase * FontScaleMain * FontScaleDpi), so linePixels()
    // matches GetFontSize() to the bit.
    return std::min(sizeDp * st.FontScaleMain * st.FontScaleDpi, maxTextPixels);
}
float fontPixels(TextStyle s) { return std::max(fontPixels(fontSize(s)), 1.0f); }
float lineAdvance(TextStyle s) {
    // The ramp's line height in proportion to the size: also to a TextSizeScope's, through linePixels().
    const TextStyleInfo& info = textStyleInfo(s);
    const float line = linePixels(s);
    if (!(info.lineHeight > info.size) || !(info.size > 0)) return line;
    return std::max(line, std::round(line * info.lineHeight / info.size));
}

namespace {

/// The face of `s` on its type scale's lines; nullptr without a line height.
ImFont* multilineFace(TextStyle s) {
    const TextStyleInfo& info = textStyleInfo(s);
    return info.size > 0 ? faceOnLines(font(s), info.lineHeight / info.size) : nullptr;
}

} // namespace

float lineOverhang(TextStyle s) { return std::ceil(linePixels(s) * 0.2f); }

float multilinePixels(TextStyle s) {
    return multilineFace(s) ? std::min(lineAdvance(s), maxTextPixels) : linePixels(s);
}

void pushMultilineFont(TextStyle s) {
    ImFont* face = multilineFace(s);
    if (!face) return pushFont(s);
    const ImGuiStyle& st = ImGui::GetStyle();
    ImGui::PushFont(face, multilinePixels(s) / (st.FontScaleMain * st.FontScaleDpi));
}

float linePixels(TextStyle s) {
    // IM_ROUND, then ImGui's clamp: (float)(int)(v + 0.5f) is floor(v + 0.5f) for the positive sizes here.
    return std::clamp(std::floor(fontPixels(s) + 0.5f), 1.0f, maxTextPixels);
}
void pushFont(TextStyle s) { ImGui::PushFont(font(s), fontSize(s)); }

} // namespace imlui
