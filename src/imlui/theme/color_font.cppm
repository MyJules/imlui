// Color glyphs: an ImGui font loader that draws a font's COLR version 0 glyphs (imlui.theme.color_tables) in color,
// and a font read only when a character it serves is first asked for (the system's emoji font).
//
// The loader stands in for ImGui's own stb_truetype loader on the font sources that need it, and hands that loader
// everything that isn't a color glyph, so ordinary glyphs look exactly as they do without it. A color glyph's layers
// are rasterized with imlui's copy of stb_truetype (module stb_truetype) and laid over each other into one RGBA bitmap,
// which ImGui draws untinted (ImFontGlyph::Colored) but with the text's alpha, so fading still applies (disabled text:
// imlui.runtime.draw_transform's fadeColorGlyphs(), which finds them by their texels: never pure white, as an ordinary
// glyph's always are). The font bytes were checked by checkFont(), layers included, which keeps a color glyph's layers
// together within a few areas of the font size; the bitmap is bounded here too, whatever the size: one larger than
// maxColorGlyphPixels a side, or whose layers together would cover more than maxColorLayerPixels, is drawn at a lower
// resolution and stretched to its size. No exception leaves the loader's callbacks, which ImGui calls.
//
// A deferred font (deferColorFont()) is a source whose file isn't read when it is added: the first time ImGui asks it
// for a character it serves (isEmoji()), it reads the font through the function it was made with, once for all the
// sources made of it. Until then it costs no file read and no memory but its own few bytes. It also draws the
// invisible characters (isInvisibleJoiner(): variation selectors, joiners) as nothing, with no width, whether or not
// it has a file, so that text with emoji sequences doesn't show missing-glyph boxes for them. It is the last source of
// a text face, and the fonts before it leave those characters to it (invisibleJoinerRanges()).
export module imlui.theme.color_font;

import std;

import imgui;
import imlui.resources.data;
import imlui.theme.color_tables;
import imlui.theme.font_check;
import stb_truetype;

export namespace imlui {

/// A font read on first need, shared by the sources made of it (addDeferredSource()). Made by deferColorFont().
class DeferredColorFont;

/// What reads a deferred font: its bytes, already checked (checkFont()) and kept alive by the handle; nullopt when
/// there is none.
using ColorFontReader = std::function<std::optional<ResourceData>()>;

/// A deferred font read by `read` the first time one of its sources is asked for a character isEmoji() accepts. `read`
/// is called at most once; null: a font that has no file and only draws the invisible characters.
[[nodiscard]] std::shared_ptr<DeferredColorFont> deferColorFont(ColorFontReader read);

/// Whether `font` was read yet (also when the read found nothing). For tests and measurements.
[[nodiscard]] bool wasRead(const DeferredColorFont& font);
/// `font` is never read from now on, if it wasn't yet: its sources draw only the invisible characters. For a font whose
/// reader would read through what is going away (the font library's resources) while sources in the atlas still have it.
void stopReading(DeferredColorFont& font);

/// The loader of color glyphs for the sources of `atlas`; nullptr when the atlas doesn't load fonts with ImGui's
/// stb_truetype loader (a terminal's cells: imlui.features.tui.cell_font), which the color loader can't stand in for.
[[nodiscard]] const ImFontLoader* colorFontLoader(const ImFontAtlas& atlas);

/// Whether font `bytes` has color glyphs the loader draws (a COLR table with version 0 records, and CPAL).
[[nodiscard]] bool hasColorGlyphs(std::span<const std::byte> bytes);

/// Makes `cfg` a source of deferred font `font`: no font data until it is read, loaded by colorFontLoader(`atlas`)
/// (false, and `cfg` unchanged, when there is none). `cfg`'s ExtraSizeScale must leave out the font's em scale
/// (FontMetrics::emScale), which isn't known until it is read: the loader applies it then. The source keeps `font`
/// alive once it is added; a source set up again after `font` is gone (ImGui does, when the atlas' loader changes)
/// draws only the invisible characters.
bool makeDeferredSource(ImFontConfig& cfg, DeferredColorFont& font, const ImFontAtlas& atlas);

/// The font file source `src` (of an atlas font) draws from: its FontData, or for a source of a deferred font the font
/// once it was read for that source (empty before, and when there is none). What the textshaping feature shapes with.
[[nodiscard]] std::span<const std::byte> sourceFontBytes(const ImFontConfig& src);
/// What a deferred source scales its font by besides its ExtraSizeScale once it is read: the font's em scale
/// (FontMetrics::emScale; see makeDeferredSource()). 1 for any other source, and before it is read.
[[nodiscard]] float deferredEmScale(const ImFontConfig& src);

/// The characters a deferred font is read for: emoji and the pictographs, arrows and dingbats that have an emoji form.
[[nodiscard]] bool isEmoji(char32_t c);

/// The characters a deferred source draws as nothing, with no width: variation selectors, zero width (non-)joiners
/// and spaces, the word joiner, the byte order mark and the tag characters of flag sequences.
[[nodiscard]] bool isInvisibleJoiner(char32_t c);
/// isInvisibleJoiner()'s characters as ImGui's glyph ranges (pairs of first and last, then 0), for the
/// ImFontConfig::GlyphExcludeRanges of the fonts before a deferred source: a text font may draw some of them (Roboto's
/// zero width joiner is a visible mark), and the deferred source must be the one that draws them.
[[nodiscard]] const ImWchar* invisibleJoinerRanges();

} // namespace imlui

module :private;

namespace imlui {

/// A font the loader reads color glyphs from. Not in the anonymous namespace: DeferredColorFont, an exported class, holds
/// one.
struct ColorFace {
    ResourceData bytes; ///< what `info` and `tables` point into
    stbtt::stbtt_fontinfo info{};
    ColorTables tables;
    float emScale = 1.0f; ///< FontMetrics::emScale
};

namespace {

/// `bytes` as a ColorFace; nullptr when stb_truetype can't read them (a font checkFont() accepted always can).
std::shared_ptr<const ColorFace> openColorFace(ResourceData bytes) {
    auto face = std::make_shared<ColorFace>();
    face->bytes = std::move(bytes);
    const auto* data = reinterpret_cast<const unsigned char*>(face->bytes.data());
    if (face->bytes.size() < 16) return nullptr;
    const bool collection = face->bytes.bytes()[0] == std::byte{'t'} && face->bytes.bytes()[1] == std::byte{'t'} &&
                            face->bytes.bytes()[2] == std::byte{'c'} && face->bytes.bytes()[3] == std::byte{'f'};
    const int offset = collection ? static_cast<int>(std::uint32_t{data[12]} << 24 | std::uint32_t{data[13]} << 16 |
                                                     std::uint32_t{data[14]} << 8 | std::uint32_t{data[15]})
                                  : 0;
    if (offset < 0 || stbtt::initFont(&face->info, data, offset) == 0) return nullptr;
    auto tables = ColorTables::read(face->bytes.bytes());
    if (tables) face->tables = *tables;
    face->emScale = fontMetrics(face->bytes.bytes()).emScale;
    return face;
}

/// The glyph index a deferred source gives the invisible characters: no font's (they are 0 and up), and not 0, which
/// ImGui takes for "not here".
constexpr int invisibleGlyph = -1;

/// The palette color drawn for a layer in the text's color (foregroundColor) in a glyph that also has palette colors:
/// ImGui draws a color glyph untinted, so the text color isn't known when it is rasterized. Neutral on light and
/// dark backgrounds alike. A glyph whose layers all take the text's color is drawn as ordinary text instead.
constexpr PaletteColor foregroundStandIn{.r = 128, .g = 128, .b = 128, .a = 255};

/// The largest bitmap side a color glyph gets, in pixels: larger (Segoe UI Emoji's at about 850 pixel text), it is
/// drawn at a lower resolution and stretched. Keeps the compositing buffer (4 floats a pixel) at 16 MB at most.
constexpr int maxColorGlyphPixels = 1024;
/// The most pixels a color glyph's layers may cover together (each layer's box), the work of rasterizing and
/// compositing them: more, it is drawn at a lower resolution. Segoe UI Emoji's busiest glyph covers about 5 of its
/// areas (em by em), so it reaches this at about 1800 pixel text; checkFont() allows a font 32.
constexpr std::int64_t maxColorLayerPixels = std::int64_t{16} << 20;

/// What a callback of the loader returns when an exception (an allocation that failed) would leave it: ImGui calls
/// them, and can't unwind.
template <class R, class F>
R noThrow(R failed, F f) {
    try {
        return f();
    } catch (...) {
        return failed;
    }
}

/// The deferred fonts there are, by their id (makeDeferredSource() puts it in a source's FontData): a source can
/// outlive its font, and find by its id that it is gone. A few at a time: the font library's emoji fonts (one per
/// setEmojiFonts() name), and those still kept by fonts loaded before a resetFontLibrary(). Main thread only, like the
/// atlas.
std::vector<std::pair<std::uintptr_t, DeferredColorFont*>>& deferredFonts() {
    static std::vector<std::pair<std::uintptr_t, DeferredColorFont*>> fonts;
    return fonts;
}
std::uintptr_t nextDeferredId = 1; // not 0: FontData isn't null

} // namespace

class DeferredColorFont : public std::enable_shared_from_this<DeferredColorFont> {
public:
    explicit DeferredColorFont(ColorFontReader read) : m_read{std::move(read)}, m_id{nextDeferredId++} {
        deferredFonts().emplace_back(m_id, this);
    }
    ~DeferredColorFont() {
        std::erase_if(deferredFonts(), [&](const auto& f) { return f.first == m_id; });
    }
    DeferredColorFont(const DeferredColorFont&) = delete;
    DeferredColorFont& operator=(const DeferredColorFont&) = delete;
    DeferredColorFont(DeferredColorFont&&) = delete;
    DeferredColorFont& operator=(DeferredColorFont&&) = delete;

    /// The font made with `id`, if it is still there.
    static std::shared_ptr<DeferredColorFont> find(std::uintptr_t id) {
        const auto it = std::ranges::find(deferredFonts(), id, &std::pair<std::uintptr_t, DeferredColorFont*>::first);
        return it != deferredFonts().end() ? it->second->weak_from_this().lock() : nullptr;
    }
    [[nodiscard]] std::uintptr_t id() const { return m_id; }

    void stopReading() {
        if (!m_tried) m_read = nullptr;
    }

    /// The font, read on the first call; nullptr when there is none.
    const ColorFace* face() {
        if (!m_tried) {
            m_tried = true;
            if (m_read)
                if (auto bytes = m_read()) m_face = openColorFace(std::move(*bytes));
            m_read = nullptr; // what it captured isn't needed any more
        }
        return m_face.get();
    }

    [[nodiscard]] bool tried() const { return m_tried; }

private:
    ColorFontReader m_read;
    std::uintptr_t m_id;
    bool m_tried = false;
    std::shared_ptr<const ColorFace> m_face;
};

namespace {

/// The loader's data of one source (ImFontConfig::FontLoaderData).
struct ColorSource {
    /// ImGui's stb_truetype loader's data of this source, for the glyphs handed to it; null for a deferred source.
    void* stbData = nullptr;
    std::shared_ptr<const ColorFace> face;          ///< a deferred source's once read
    std::shared_ptr<DeferredColorFont> deferred;    ///< set for a deferred source
    float scale = 0.0f; ///< font units to pixels at a baked size of 1 (the stb loader's ScaleFactor); 0: not known yet
};

ColorSource* colorSourceOf(ImFontConfig* src) { return static_cast<ColorSource*>(src->FontLoaderData); }

const ImFontLoader* stbFontLoader() { return ImFontAtlasGetFontLoaderForStbTruetype(); }

/// Calls `f` with the stb_truetype loader's data in `src` in place of the color loader's, as that loader's callbacks
/// expect, and puts the color loader's back.
template <class F>
auto asStb(ImFontConfig* src, F f) {
    ColorSource* data = colorSourceOf(src);
    src->FontLoaderData = data->stbData;
    auto result = f();
    data->stbData = src->FontLoaderData;
    src->FontLoaderData = data;
    return result;
}

/// The stb loader's ScaleFactor for `src` and a font `face`, times `extra` (a deferred font's em scale).
float colorScaleOf(const ImFontConfig* src, const ColorFace& face, float extra) {
    float scale = stbtt::scaleForPixelHeight(&face.info, 1.0f);
    const float reference = src->DstFont->Sources[0]->SizePixels;
    if (src->MergeMode && src->SizePixels != 0.0f && reference != 0.0f) scale *= src->SizePixels / reference;
    return scale * src->ExtraSizeScale * extra;
}

/// A deferred source's font, read on first need, and its scale; nullptr when it has none.
const ColorFace* deferredFace(ImFontConfig* src) {
    ColorSource* data = colorSourceOf(src);
    if (!data->face) {
        const ColorFace* face = data->deferred ? data->deferred->face() : nullptr;
        if (!face) return nullptr;
        // Shares the deferred font's: kept alive by it, which this source keeps alive.
        data->face = std::shared_ptr<const ColorFace>{data->deferred, face};
        data->scale = colorScaleOf(src, *face, face->emScale);
    }
    return data->face.get();
}

/// A layer's bitmap box, in pixels.
struct LayerBox {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    [[nodiscard]] bool empty() const { return x0 >= x1 || y0 >= y1; }
};

/// The boxes of `layers` at `raster` pixels a font unit, their union (nullopt: nothing to draw), and the pixels they
/// cover together.
struct LayerBoxes {
    std::vector<LayerBox> boxes;
    std::optional<LayerBox> all;
    std::int64_t pixels = 0;
};

LayerBoxes layerBoxes(const ColorFace& face, std::span<const ColorLayer> layers, float raster) {
    LayerBoxes r;
    r.boxes.resize(layers.size());
    for (std::size_t i = 0; i < layers.size(); ++i) {
        LayerBox& b = r.boxes[i];
        stbtt::getGlyphBitmapBox(&face.info, layers[i].glyph, raster, raster, &b.x0, &b.y0, &b.x1, &b.y1);
        if (b.empty()) continue;
        r.pixels += std::int64_t{b.x1 - b.x0} * std::int64_t{b.y1 - b.y0};
        if (!r.all) r.all = b;
        *r.all = {std::min(r.all->x0, b.x0), std::min(r.all->y0, b.y0), std::max(r.all->x1, b.x1),
                  std::max(r.all->y1, b.y1)};
    }
    return r;
}

/// How much more than the bounds (maxColorGlyphPixels, maxColorLayerPixels) the layers in `r` take: above 1, they
/// are drawn that much smaller.
float overBounds(const LayerBoxes& r) {
    const int w = r.all->x1 - r.all->x0, h = r.all->y1 - r.all->y0;
    const float side = static_cast<float>(std::max(w, h)) / static_cast<float>(maxColorGlyphPixels);
    const float area = std::sqrt(static_cast<float>(r.pixels) / static_cast<float>(maxColorLayerPixels));
    return std::max(side, area);
}

/// `layers` of `face`'s glyph `glyph` rasterized together into the atlas as the bitmap of `out` (or only its advance
/// into `advance`, which the full load then agrees with: it fails only when the atlas has no room). A bitmap in color,
/// drawn untinted, unless every layer takes the text's color: then the coverage alone, drawn in the text's color as an
/// ordinary glyph is.
bool loadLayeredGlyph(ImFontAtlas* atlas, ImFontConfig* src, ImFontBaked* baked, const ColorFace& face, float scale,
                      int glyph, std::span<const ColorLayer> layers, ImFontGlyph* out, float* advance) {
    int advanceUnits = 0, bearing = 0;
    stbtt::getGlyphHMetrics(&face.info, glyph, &advanceUnits, &bearing);
    const float layout = scale * baked->Size;
    if (advance) {
        *advance = static_cast<float>(advanceUnits) * layout;
        return true;
    }
    out->AdvanceX = static_cast<float>(advanceUnits) * layout;
    // Pixels of the bitmap a layout pixel: the density, less when the bitmap would be too large.
    float density = src->RasterizerDensity * baked->RasterizerDensity;
    LayerBoxes boxes = layerBoxes(face, layers, layout * density);
    if (!boxes.all) return true; // nothing to draw: a space
    // The boxes are rounded out to whole pixels, so smaller by the factor may still be a pixel over: again, a little
    // smaller each time.
    for (int tries = 0; tries < 8; ++tries) {
        const float over = overBounds(boxes);
        if (over <= 1.0f) break;
        density /= over * (1.0f + 0.01f * static_cast<float>(tries + 1));
        boxes = layerBoxes(face, layers, layout * density);
        if (!boxes.all) return true;
    }
    if (overBounds(boxes) > 1.0f) return true; // can't happen: drawn as nothing, at the advance measured
    const float raster = layout * density;
    const LayerBox all = *boxes.all;
    const int w = all.x1 - all.x0, h = all.y1 - all.y0;

    const bool colored = std::ranges::any_of(layers, [](const ColorLayer& l) { return l.palette != foregroundColor; });
    // Composited premultiplied, bottom layer first; then made straight alpha, as the atlas keeps text.
    const auto pixels = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    std::vector<float> premultiplied(4 * pixels, 0.0f);
    std::vector<unsigned char> coverage;
    for (std::size_t i = 0; i < layers.size(); ++i) {
        const LayerBox& b = boxes.boxes[i];
        if (b.empty()) continue;
        const int lw = b.x1 - b.x0, lh = b.y1 - b.y0;
        coverage.assign(static_cast<std::size_t>(lw) * static_cast<std::size_t>(lh), 0);
        stbtt::makeGlyphBitmap(&face.info, coverage.data(), lw, lh, lw, raster, raster, layers[i].glyph);
        const PaletteColor c = !colored ? PaletteColor{255, 255, 255, 255}
                                        : face.tables.color(layers[i].palette).value_or(foregroundStandIn);
        const std::array<float, 3> rgb{static_cast<float>(c.r) / 255.0f, static_cast<float>(c.g) / 255.0f,
                                       static_cast<float>(c.b) / 255.0f};
        const float alpha = static_cast<float>(c.a) / 255.0f;
        for (int y = 0; y < lh; ++y) {
            for (int x = 0; x < lw; ++x) {
                const float a = alpha * static_cast<float>(coverage[static_cast<std::size_t>(y * lw + x)]) / 255.0f;
                if (a <= 0.0f) continue;
                const auto at = 4 * (static_cast<std::size_t>(y + b.y0 - all.y0) * static_cast<std::size_t>(w) +
                                     static_cast<std::size_t>(x + b.x0 - all.x0));
                for (std::size_t k = 0; k < 3; ++k)
                    premultiplied[at + k] = rgb[k] * a + premultiplied[at + k] * (1.0f - a);
                premultiplied[at + 3] = a + premultiplied[at + 3] * (1.0f - a);
            }
        }
    }
    const auto byte = [](float v) { return static_cast<unsigned char>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f)); };
    std::vector<unsigned char> bitmap(colored ? 4 * pixels : pixels);
    for (std::size_t i = 0; i < pixels; ++i) {
        const float a = premultiplied[4 * i + 3];
        if (!colored) {
            bitmap[i] = byte(a);
            continue;
        }
        std::array<float, 3> straight{};
        if (a > 0.0f) {
            for (std::size_t k = 0; k < 3; ++k)
                straight[k] = premultiplied[4 * i + k] / a;
        } else {
            // A transparent pixel takes its neighbours' color: sampled between pixels (a fractional scale), its own
            // would darken the glyph's edge.
            const std::size_t px = i % static_cast<std::size_t>(w), py = i / static_cast<std::size_t>(w);
            float weight = 0.0f;
            for (std::size_t ny = py == 0 ? 0 : py - 1; ny <= std::min(py + 1, static_cast<std::size_t>(h - 1)); ++ny)
                for (std::size_t nx = px == 0 ? 0 : px - 1; nx <= std::min(px + 1, static_cast<std::size_t>(w - 1));
                     ++nx) {
                    const std::size_t n = 4 * (ny * static_cast<std::size_t>(w) + nx);
                    weight += premultiplied[n + 3];
                    for (std::size_t k = 0; k < 3; ++k)
                        straight[k] += premultiplied[n + k];
                }
            if (weight > 0.0f)
                for (float& v : straight)
                    v /= weight;
        }
        for (std::size_t k = 0; k < 3; ++k)
            bitmap[4 * i + k] = byte(straight[k]);
        // Never pure white, which an ordinary glyph's pixels are: fadeColorGlyphs() tells them apart by it.
        if (bitmap[4 * i] == 255 && bitmap[4 * i + 1] == 255 && bitmap[4 * i + 2] == 255) bitmap[4 * i + 2] = 254;
        bitmap[4 * i + 3] = byte(a);
    }

    const ImFontAtlasRectId place = ImFontAtlasPackAddRect(atlas, w, h);
    if (place == imgui::invalidAtlasRect) return false; // as the stb_truetype loader: the atlas is full
    ImTextureRect* r = ImFontAtlasPackGetRect(atlas, place);
    // Placed as the stb_truetype loader places a glyph: the source's offset scaled to the size, on the baseline.
    const float reference = baked->OwnerFont->Sources[0]->SizePixels;
    const float offsetScale = reference != 0.0f ? baked->Size / reference : 1.0f;
    const float offsetX = std::floor(src->GlyphOffset.x * offsetScale + 0.5f);
    const float offsetY = std::floor(src->GlyphOffset.y * offsetScale + 0.5f) + std::floor(baked->Ascent + 0.5f);
    const float perPixel = 1.0f / density;
    out->X0 = static_cast<float>(all.x0) * perPixel + offsetX;
    out->Y0 = static_cast<float>(all.y0) * perPixel + offsetY;
    out->X1 = static_cast<float>(all.x0 + static_cast<int>(r->w)) * perPixel + offsetX;
    out->Y1 = static_cast<float>(all.y0 + static_cast<int>(r->h)) * perPixel + offsetY;
    out->Visible = true;
    out->Colored = colored;
    out->PackId = place;
    ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, src, out, r, bitmap.data(),
                                       colored ? ImTextureFormat_RGBA32 : ImTextureFormat_Alpha8, colored ? 4 * w : w);
    return true;
}

// ---------------------------------------------------------------- the loader's callbacks

bool colorSourceInitUnsafe(ImFontAtlas* atlas, ImFontConfig* src) {
    auto data = std::make_unique<ColorSource>();
    if (src->FontDataSize == 0) { // deferred (makeDeferredSource()): FontData is the font's id
        if (src->MergeMode && src->SizePixels == 0.0f) src->SizePixels = src->DstFont->Sources[0]->SizePixels;
        // Gone (the source outlived it, and ImGui set its sources up again): only the invisible characters.
        data->deferred = DeferredColorFont::find(reinterpret_cast<std::uintptr_t>(src->FontData));
        src->FontLoaderData = data.release();
        return true;
    }
    // The bytes stay alive as long as the source (ImFontConfig::FontData): no owner needed. Opened before the stb
    // loader's data is made, which nothing would free if it threw.
    data->face = openColorFace(ResourceData{
        std::span{static_cast<const std::byte*>(src->FontData), static_cast<std::size_t>(src->FontDataSize)}});
    if (data->face) data->scale = colorScaleOf(src, *data->face, 1.0f);
    if (!stbFontLoader()->FontSrcInit(atlas, src)) return false;
    data->stbData = std::exchange(src->FontLoaderData, nullptr);
    src->FontLoaderData = data.release();
    return true;
}

bool colorSourceInit(ImFontAtlas* atlas, ImFontConfig* src) {
    return noThrow(false, [&] { return colorSourceInitUnsafe(atlas, src); });
}

void colorSourceDestroy(ImFontAtlas* atlas, ImFontConfig* src) {
    ColorSource* data = colorSourceOf(src);
    if (!data) return;
    if (data->stbData) asStb(src, [&] {
            stbFontLoader()->FontSrcDestroy(atlas, src);
            return true;
        });
    delete data;
    src->FontLoaderData = nullptr;
}

int colorGlyphIndexUnsafe(ImFontAtlas* atlas, ImFontConfig* src, ImWchar codepoint) {
    ColorSource* data = colorSourceOf(src);
    if (data->stbData)
        return asStb(src, [&] { return stbFontLoader()->FontSrcGetGlyphIndexFromCodepoint(atlas, src, codepoint); });
    const auto c = static_cast<char32_t>(codepoint);
    if (isInvisibleJoiner(c)) return invisibleGlyph;
    if (!isEmoji(c)) return 0; // never read for other characters, so whether one shows doesn't depend on an emoji
    const ColorFace* face = deferredFace(src);
    return face ? stbtt::findGlyphIndex(&face->info, static_cast<int>(codepoint)) : 0;
}

int colorGlyphIndex(ImFontAtlas* atlas, ImFontConfig* src, ImWchar codepoint) {
    return noThrow(0, [&] { return colorGlyphIndexUnsafe(atlas, src, codepoint); });
}

bool colorContainsGlyph(ImFontAtlas* atlas, ImFontConfig* src, int glyph) {
    ColorSource* data = colorSourceOf(src);
    if (data->stbData) return asStb(src, [&] { return stbFontLoader()->FontSrcContainsGlyph(atlas, src, glyph); });
    if (glyph == invisibleGlyph) return true;
    return data->face && glyph > 0 && glyph < data->face->info.numGlyphs;
}

bool colorBakedInit(ImFontAtlas* atlas, ImFontConfig* src, ImFontBaked* baked, void* loaderData) {
    if (!colorSourceOf(src)->stbData) return true; // a deferred source is merged: the face sets the line's metrics
    return asStb(src, [&] { return stbFontLoader()->FontBakedInit(atlas, src, baked, loaderData); });
}

bool colorLoadGlyphUnsafe(ImFontAtlas* atlas, ImFontConfig* src, ImFontBaked* baked, void* loaderData, int glyph,
                    ImFontGlyph* out, float* advance) {
    ColorSource* data = colorSourceOf(src);
    if (glyph == invisibleGlyph && !data->stbData) {
        if (advance)
            *advance = 0.0f;
        else
            out->AdvanceX = 0.0f;
        return true;
    }
    if (!data->face || data->scale == 0.0f) {
        if (!data->stbData) return false;
        return asStb(src,
                     [&] { return stbFontLoader()->FontBakedLoadGlyph(atlas, src, baked, loaderData, glyph, out, advance); });
    }
    std::vector<ColorLayer> layers = data->face->tables.layersOf(glyph);
    if (layers.empty()) {
        // An ordinary glyph: the stb loader's, as it would draw it; a deferred font's (Segoe UI Emoji's regional
        // indicators) drawn as a single layer in the text's color.
        if (data->stbData)
            return asStb(
                src, [&] { return stbFontLoader()->FontBakedLoadGlyph(atlas, src, baked, loaderData, glyph, out, advance); });
        layers.push_back({glyph, foregroundColor});
    }
    return loadLayeredGlyph(atlas, src, baked, *data->face, data->scale, glyph, layers, out, advance);
}

bool colorLoadGlyph(ImFontAtlas* atlas, ImFontConfig* src, ImFontBaked* baked, void* loaderData, int glyph,
                    ImFontGlyph* out, float* advance) {
    return noThrow(false, [&] { return colorLoadGlyphUnsafe(atlas, src, baked, loaderData, glyph, out, advance); });
}

struct EmojiRange {
    char32_t first, last;
};

/// The characters isEmoji() accepts: Unicode's Extended_Pictographic ranges with what lies between them merged,
/// the regional indicators and the combining keycap.
constexpr std::array emojiRanges = std::to_array<EmojiRange>({
    {0x00A9, 0x00A9},   {0x00AE, 0x00AE},   {0x203C, 0x203C}, {0x2049, 0x2049}, {0x20E3, 0x20E3}, {0x2122, 0x2122},
    {0x2139, 0x2139},   {0x2194, 0x2199},   {0x21A9, 0x21AA}, {0x231A, 0x231B}, {0x2328, 0x2328}, {0x2388, 0x2388},
    {0x23CF, 0x23CF},   {0x23E9, 0x23F3},   {0x23F8, 0x23FA}, {0x24C2, 0x24C2}, {0x25AA, 0x25AB}, {0x25B6, 0x25B6},
    {0x25C0, 0x25C0},   {0x25FB, 0x25FE},   {0x2600, 0x27BF}, {0x2934, 0x2935}, {0x2B05, 0x2B07}, {0x2B1B, 0x2B1C},
    {0x2B50, 0x2B50},   {0x2B55, 0x2B55},   {0x3030, 0x3030}, {0x303D, 0x303D}, {0x3297, 0x3297}, {0x3299, 0x3299},
    {0x1F000, 0x1FAFF},
});

constexpr std::array invisibleRanges = std::to_array<EmojiRange>({
    {0x200B, 0x200D},
    {0x2060, 0x2060},
    {0xFE00, 0xFE0F},
    {0xFEFF, 0xFEFF},
    {0xE0020, 0xE007F},
    {0xE0100, 0xE01EF},
});
static_assert(std::ranges::is_sorted(emojiRanges, {}, &EmojiRange::first));
static_assert(std::ranges::is_sorted(invisibleRanges, {}, &EmojiRange::first));

bool inEmojiRanges(std::span<const EmojiRange> ranges, char32_t c) {
    const auto it = std::ranges::upper_bound(ranges, c, {}, &EmojiRange::first);
    return it != ranges.begin() && c <= std::prev(it)->last;
}

} // namespace

std::shared_ptr<DeferredColorFont> deferColorFont(ColorFontReader read) {
    return std::make_shared<DeferredColorFont>(std::move(read));
}

bool wasRead(const DeferredColorFont& font) { return font.tried(); }

void stopReading(DeferredColorFont& font) { font.stopReading(); }

const ImFontLoader* colorFontLoader(const ImFontAtlas& atlas) {
    static const ImFontLoader loader = [] {
        ImFontLoader l;
        l.Name = "imlui color glyphs";
        l.FontSrcInit = colorSourceInit;
        l.FontSrcDestroy = colorSourceDestroy;
        l.FontSrcGetGlyphIndexFromCodepoint = colorGlyphIndex;
        l.FontSrcContainsGlyph = colorContainsGlyph;
        l.FontBakedInit = colorBakedInit;
        l.FontBakedLoadGlyph = colorLoadGlyph;
        return l;
    }();
    // None yet: the atlas takes the stb_truetype loader with its first font.
    return atlas.FontLoader == nullptr || atlas.FontLoader == stbFontLoader() ? &loader : nullptr;
}

bool hasColorGlyphs(std::span<const std::byte> bytes) {
    const auto tables = ColorTables::read(bytes);
    return tables && !tables->empty();
}

bool makeDeferredSource(ImFontConfig& cfg, DeferredColorFont& font, const ImFontAtlas& atlas) {
    const ImFontLoader* loader = colorFontLoader(atlas);
    if (!loader) return false;
    cfg.FontLoader = loader;
    cfg.FontData = reinterpret_cast<void*>(font.id()); // DeferredColorFont::find()
    cfg.FontDataSize = 0;
    cfg.FontDataOwnedByAtlas = false;
    return true;
}

std::span<const std::byte> sourceFontBytes(const ImFontConfig& src) {
    if (src.FontDataSize > 0)
        return {static_cast<const std::byte*>(src.FontData), static_cast<std::size_t>(src.FontDataSize)};
    if (src.FontLoader != colorFontLoader(*src.DstFont->OwnerAtlas) || !src.FontLoaderData) return {};
    const ColorSource* data = static_cast<const ColorSource*>(src.FontLoaderData);
    return data->face ? data->face->bytes.bytes() : std::span<const std::byte>{};
}

float deferredEmScale(const ImFontConfig& src) {
    if (src.FontDataSize > 0 || !src.FontLoaderData || src.FontLoader != colorFontLoader(*src.DstFont->OwnerAtlas))
        return 1.0f;
    const ColorSource* data = static_cast<const ColorSource*>(src.FontLoaderData);
    return data->face ? data->face->emScale : 1.0f;
}

bool isEmoji(char32_t c) { return inEmojiRanges(emojiRanges, c); }

bool isInvisibleJoiner(char32_t c) { return inEmojiRanges(invisibleRanges, c); }

const ImWchar* invisibleJoinerRanges() {
    static const auto ranges = [] {
        std::array<ImWchar, 2 * invisibleRanges.size() + 1> r{};
        for (std::size_t i = 0; i < invisibleRanges.size(); ++i) {
            r[2 * i] = static_cast<ImWchar>(invisibleRanges[i].first);
            r[2 * i + 1] = static_cast<ImWchar>(invisibleRanges[i].last);
        }
        return r;
    }();
    return ranges.data();
}

} // namespace imlui
