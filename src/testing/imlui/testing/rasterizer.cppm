// rasterize(): Dear ImGui's draw data drawn on the CPU into an RGBA8 image, as a GPU backend draws it, for the UI
// tests' screenshots (t:snapshot, imlui.testing.snapshots). Part of imlui_testing: an app never links it.
//
// What it does, like imgui_impl_opengl3: every draw list's commands in order, each a list of indexed triangles
// (ImDrawCmd::VtxOffset and IdxOffset honored) clipped to its ClipRect (a scissor, rounded as the OpenGL backend
// rounds it); a vertex's color interpolated across the triangle (Gouraud), multiplied by the texture's texel (sampled
// bilinearly, clamped to the edge, as the backends' default linear sampler), blended over the image with
// `src * a + dst * (1 - a)` for the color and `a + dst_a * (1 - a)` for the alpha. User callbacks (the reset of the
// render state, an Image's nearest-neighbour sampler) change nothing here and are skipped. The image starts opaque
// black.
//
// Deterministic: the same draw data gives the same pixels on every platform, compiler and optimization level.
// - Coverage is decided in integers: the vertices are snapped to 1/256 pixel (an exact float -> double product,
//   rounded half away from zero), and a pixel's center is in a triangle by 64-bit edge functions with the top-left
//   fill rule, so an edge shared by two triangles draws each pixel once.
// - Colors and texture coordinates are interpolated in integers too: the edge functions give the barycentric weights
//   as 16-bit fractions, the texture coordinates are 1/256 texel fixed point, the bilinear weights 8-bit, the blend
//   integer arithmetic with rounding.
// - The few float operations (the scissor, the vertices' offset by DisplayPos) are single IEEE operations, with
//   contraction into fused multiply-adds turned off for this file (`#pragma clang fp contract(off)`), which ARM
//   targets would otherwise do.
// Triangles with a vertex more than 2^20 pixels from the origin are skipped (they would overflow the edge functions;
// ImGui keeps its geometry far inside that).
//
// Textures: a command's ImTextureRef names an ImTextureData (the font atlas, the image cache's textures) whose CPU
// pixels are read (RGBA32 or Alpha8, which samples as white with that alpha), or a raw ImTextureID, or an
// ImTextureData whose pixels are gone (uploaded by a backend): those are asked of `textures` (HeadlessFrame keeps a
// copy with Options::keepTextures). A texture neither has is drawn opaque magenta, so it shows.
export module imlui.testing.rasterizer;

import std;

import imgui;

export namespace imlui::testing {

/// An image: `width` x `height` pixels, 4 bytes each (R, G, B, A, straight alpha), rows top to bottom.
struct RasterImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

/// A texture's CPU pixels for rasterize(): `width` x `height`, 4 bytes per pixel (RGBA) or 1 (`alphaOnly`: alpha, the
/// color white). `pixels` null: unknown.
struct RasterTexture {
    int width = 0;
    int height = 0;
    bool alphaOnly = false;
    const std::uint8_t* pixels = nullptr;
};

/// Finds the pixels of a texture known only by its id (or whose ImTextureData no longer holds its pixels).
using TextureLookup = std::function<RasterTexture(ImTextureID)>;

/// Draws `data` into a new image of the display's size in framebuffer pixels (DisplaySize x FramebufferScale).
[[nodiscard]] RasterImage rasterize(const ImDrawData& data, const TextureLookup& textures = {});

/// The part of `image` in the rect (x, y, width, height), clipped to the image (empty when they don't overlap).
[[nodiscard]] RasterImage cropImage(const RasterImage& image, int x, int y, int width, int height);

} // namespace imlui::testing

module :private;

#pragma clang fp contract(off)

namespace imlui::testing {

namespace {

/// Subpixel bits of the snapped vertex positions, and of the texture coordinates in texels.
constexpr int subBits = 8;
constexpr std::int64_t sub = std::int64_t{1} << subBits;
constexpr std::int64_t half = sub / 2;
/// Bits of the barycentric weights.
constexpr int weightBits = 16;
constexpr std::int64_t weightOne = std::int64_t{1} << weightBits;
/// The farthest a vertex may be from the origin, in snapped units (2^20 pixels).
constexpr std::int64_t maxCoordinate = std::int64_t{1} << (20 + subBits);

/// floor(a / b) for b > 0.
constexpr std::int64_t floorDiv(std::int64_t a, std::int64_t b) {
    const std::int64_t q = a / b;
    return (a % b != 0 && a < 0) ? q - 1 : q;
}

/// x * y / 255, rounded (x, y in 0..255).
constexpr std::uint32_t mul255(std::uint32_t x, std::uint32_t y) {
    const std::uint32_t t = x * y + 128;
    return (t + (t >> 8)) >> 8;
}

struct Vertex {
    std::int64_t x = 0; ///< snapped position, 1/256 px
    std::int64_t y = 0;
    std::int64_t u = 0; ///< texture coordinates, 1/256 texel
    std::int64_t v = 0;
    std::array<std::uint32_t, 4> color{}; ///< R, G, B, A
};

/// The edge function of a -> b at p: twice the signed area of (a, b, p); positive on the inside of a triangle whose
/// area (edge(v0, v1, v2)) is positive.
constexpr std::int64_t edge(std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by, std::int64_t px,
                            std::int64_t py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

/// The top-left rule for edge a -> b of a triangle of positive area (clockwise on screen, y down): a top edge is
/// horizontal with the inside below it (going right), a left edge goes up. A pixel center exactly on an edge belongs
/// to the triangle only when the edge is top or left.
constexpr bool topLeft(std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by) {
    const std::int64_t dx = bx - ax;
    const std::int64_t dy = by - ay;
    return (dy == 0 && dx > 0) || dy < 0;
}

struct Scissor {
    int x0 = 0;
    int y0 = 0;
    int x1 = 0; ///< exclusive
    int y1 = 0;
};

class Rasterizer {
public:
    explicit Rasterizer(RasterImage& image) : m_image{image} {}

    void setScissor(Scissor s) { m_scissor = s; }
    void setTexture(RasterTexture texture) { m_texture = texture; }

    void triangle(Vertex a, Vertex b, Vertex c) {
        for (const Vertex* v : {&a, &b, &c})
            if (std::abs(v->x) > maxCoordinate || std::abs(v->y) > maxCoordinate) return;
        std::int64_t area = edge(a.x, a.y, b.x, b.y, c.x, c.y);
        if (area == 0) return;
        if (area < 0) {
            std::swap(b, c); // no culling: both windings draw
            area = -area;
        }
        // The pixels whose centers (px * 256 + 128) can be inside, within the scissor.
        const std::int64_t minX = std::min({a.x, b.x, c.x});
        const std::int64_t maxX = std::max({a.x, b.x, c.x});
        const std::int64_t minY = std::min({a.y, b.y, c.y});
        const std::int64_t maxY = std::max({a.y, b.y, c.y});
        const std::int64_t x0 = std::max<std::int64_t>(floorDiv(minX - half + sub - 1, sub), m_scissor.x0);
        const std::int64_t x1 = std::min<std::int64_t>(floorDiv(maxX - half, sub), m_scissor.x1 - 1);
        const std::int64_t y0 = std::max<std::int64_t>(floorDiv(minY - half + sub - 1, sub), m_scissor.y0);
        const std::int64_t y1 = std::min<std::int64_t>(floorDiv(maxY - half, sub), m_scissor.y1 - 1);
        if (x0 > x1 || y0 > y1) return;

        // A pixel center on an edge that isn't top or left is outside: its edge function must be > 0, i.e. >= 1.
        const std::int64_t bias0 = topLeft(b.x, b.y, c.x, c.y) ? 0 : 1;
        const std::int64_t bias1 = topLeft(c.x, c.y, a.x, a.y) ? 0 : 1;
        const std::int64_t bias2 = topLeft(a.x, a.y, b.x, b.y) ? 0 : 1;
        // Stepping one pixel right changes each edge function by this much.
        const std::int64_t step0 = -(c.y - b.y) * sub;
        const std::int64_t step1 = -(a.y - c.y) * sub;
        const std::int64_t step2 = -(b.y - a.y) * sub;
        // The weights as 16-bit fractions: w / area, both shifted so w << 16 fits in 63 bits (w <= area).
        int shift = 0;
        while ((area >> shift) >= (std::int64_t{1} << 46))
            ++shift;
        const std::int64_t denominator = area >> shift;
        // Most of ImGui's triangles are a solid color on the atlas's white pixel: the same color and texture coordinates
        // at every vertex, so every pixel's color is the same (the weights sum to 1: interpolating equal values gives
        // them back exactly), computed once.
        const bool sameColor = a.color == b.color && a.color == c.color;
        const bool sameUv = a.u == b.u && a.u == c.u && a.v == b.v && a.v == c.v;
        std::optional<std::array<std::uint32_t, 4>> solid;
        if (sameColor && sameUv) solid = modulate(a.color, sample(a.u, a.v));

        for (std::int64_t py = y0; py <= y1; ++py) {
            const std::int64_t cy = py * sub + half;
            const std::int64_t cx = x0 * sub + half;
            std::int64_t w0 = edge(b.x, b.y, c.x, c.y, cx, cy);
            std::int64_t w1 = edge(c.x, c.y, a.x, a.y, cx, cy);
            std::int64_t w2 = edge(a.x, a.y, b.x, b.y, cx, cy);
            for (std::int64_t px = x0; px <= x1; ++px, w0 += step0, w1 += step1, w2 += step2) {
                if (w0 < bias0 || w1 < bias1 || w2 < bias2) continue;
                if (solid) {
                    blend(static_cast<int>(px), static_cast<int>(py), *solid);
                    continue;
                }
                const std::int64_t b0 = ((w0 >> shift) << weightBits) / denominator;
                const std::int64_t b1 = ((w1 >> shift) << weightBits) / denominator;
                const std::int64_t b2 = weightOne - b0 - b1;
                shade(static_cast<int>(px), static_cast<int>(py), a, b, c, b0, b1, b2);
            }
        }
    }

private:
    void shade(int px, int py, const Vertex& a, const Vertex& b, const Vertex& c, std::int64_t b0, std::int64_t b1,
               std::int64_t b2) {
        const auto lerp = [&](std::int64_t va, std::int64_t vb, std::int64_t vc) {
            return (b0 * va + b1 * vb + b2 * vc + weightOne / 2) >> weightBits;
        };
        std::array<std::uint32_t, 4> color{};
        for (std::size_t i = 0; i < 4; ++i)
            color[i] = static_cast<std::uint32_t>(std::clamp<std::int64_t>(
                lerp(a.color[i], b.color[i], c.color[i]), 0, 255));
        blend(px, py, modulate(color, sample(lerp(a.u, b.u, c.u), lerp(a.v, b.v, c.v))));
    }

    /// The vertex color times the texel.
    static std::array<std::uint32_t, 4> modulate(const std::array<std::uint32_t, 4>& color,
                                                 const std::array<std::uint32_t, 4>& texel) {
        std::array<std::uint32_t, 4> out{};
        for (std::size_t i = 0; i < 4; ++i)
            out[i] = mul255(color[i], texel[i]);
        return out;
    }

    /// `src` (straight alpha) blended over the pixel (px, py).
    void blend(int px, int py, const std::array<std::uint32_t, 4>& src) {
        const std::uint32_t alpha = src[3];
        if (alpha == 0) return;
        std::uint8_t* dst = m_image.rgba.data() + (static_cast<std::size_t>(py) * static_cast<std::size_t>(m_image.width) +
                                                   static_cast<std::size_t>(px)) *
                                                      4;
        for (std::size_t i = 0; i < 3; ++i)
            dst[i] = static_cast<std::uint8_t>(mul255(src[i], alpha) + mul255(dst[i], 255 - alpha));
        dst[3] = static_cast<std::uint8_t>(alpha + mul255(dst[3], 255 - alpha));
    }

    /// The texel at (u, v) in 1/256 texels: bilinear between the four texels around it, clamped to the edge.
    [[nodiscard]] std::array<std::uint32_t, 4> sample(std::int64_t u, std::int64_t v) const {
        const RasterTexture& t = m_texture;
        if (!t.pixels || t.width <= 0 || t.height <= 0) return {255, 0, 255, 255};
        const std::int64_t su = u - half; // texel centers are at +0.5
        const std::int64_t sv = v - half;
        const std::int64_t tx = floorDiv(su, sub);
        const std::int64_t ty = floorDiv(sv, sub);
        const auto fx = static_cast<std::uint32_t>(su - tx * sub);
        const auto fy = static_cast<std::uint32_t>(sv - ty * sub);
        const auto clampX = [&](std::int64_t x) { return static_cast<std::size_t>(std::clamp<std::int64_t>(x, 0, t.width - 1)); };
        const auto clampY = [&](std::int64_t y) { return static_cast<std::size_t>(std::clamp<std::int64_t>(y, 0, t.height - 1)); };
        const std::size_t xa = clampX(tx);
        const std::size_t xb = clampX(tx + 1);
        const std::size_t ya = clampY(ty);
        const std::size_t yb = clampY(ty + 1);
        const auto texel = [&](std::size_t x, std::size_t y) -> std::array<std::uint32_t, 4> {
            const std::size_t i = y * static_cast<std::size_t>(t.width) + x;
            if (t.alphaOnly) return {255, 255, 255, t.pixels[i]};
            const std::uint8_t* p = t.pixels + i * 4;
            return {p[0], p[1], p[2], p[3]};
        };
        const auto t00 = texel(xa, ya);
        const auto t10 = texel(xb, ya);
        const auto t01 = texel(xa, yb);
        const auto t11 = texel(xb, yb);
        std::array<std::uint32_t, 4> out{};
        for (std::size_t i = 0; i < 4; ++i) {
            const std::uint32_t top = t00[i] * (256 - fx) + t10[i] * fx;
            const std::uint32_t bottom = t01[i] * (256 - fx) + t11[i] * fx;
            out[i] = (top * (256 - fy) + bottom * fy + 32768) >> 16;
        }
        return out;
    }

    RasterImage& m_image;
    Scissor m_scissor;
    RasterTexture m_texture;
};

/// `value` (float pixels, relative to the display's origin) snapped to 1/256 of a pixel.
std::int64_t snap(float value, float origin, float scale) {
    const double pixels = (static_cast<double>(value) - static_cast<double>(origin)) * static_cast<double>(scale);
    return std::llround(pixels * static_cast<double>(sub));
}

/// A texture coordinate (0..1) in 1/256 texels of a texture `size` texels across.
std::int64_t texelCoordinate(float uv, int size) {
    return std::llround(static_cast<double>(uv) * static_cast<double>(size) * static_cast<double>(sub));
}

RasterTexture textureOf(const ImTextureRef& ref, const TextureLookup& textures) {
    if (const ImTextureData* data = ref._TexData) {
        if (data->Pixels && data->Width > 0 && data->Height > 0)
            return {.width = data->Width,
                    .height = data->Height,
                    .alphaOnly = data->Format != ImTextureFormat_RGBA32,
                    .pixels = data->Pixels};
        return textures ? textures(data->TexID) : RasterTexture{};
    }
    return textures ? textures(ref._TexID) : RasterTexture{};
}

} // namespace

RasterImage rasterize(const ImDrawData& data, const TextureLookup& textures) {
    RasterImage image;
    const float scaleX = data.FramebufferScale.x;
    const float scaleY = data.FramebufferScale.y;
    image.width = std::max(0, static_cast<int>(data.DisplaySize.x * scaleX));
    image.height = std::max(0, static_cast<int>(data.DisplaySize.y * scaleY));
    image.rgba.assign(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4, 0);
    for (std::size_t i = 3; i < image.rgba.size(); i += 4)
        image.rgba[i] = 255;
    if (image.width == 0 || image.height == 0) return image;

    Rasterizer raster{image};
    const ImVec2 origin = data.DisplayPos;
    for (const ImDrawList* list : data.CmdLists) {
        const auto& vertices = list->VtxBuffer;
        const auto& indices = list->IdxBuffer;
        for (const ImDrawCmd& cmd : list->CmdBuffer) {
            if (cmd.UserCallback) continue; // a backend's state change (the reset, a sampler): nothing to do here
            // The scissor as imgui_impl_opengl3 sets it: the clip rect in framebuffer pixels, truncated (its glScissor
            // takes the bottom edge and the height, turned top-down here).
            const float minX = (cmd.ClipRect.x - origin.x) * scaleX;
            const float minY = (cmd.ClipRect.y - origin.y) * scaleY;
            const float maxX = (cmd.ClipRect.z - origin.x) * scaleX;
            const float maxY = (cmd.ClipRect.w - origin.y) * scaleY;
            if (maxX <= minX || maxY <= minY) continue;
            const auto fbHeight = static_cast<float>(image.height);
            const int left = static_cast<int>(minX);
            const int width = static_cast<int>(maxX - minX);
            const int bottom = static_cast<int>(fbHeight - maxY); // from the framebuffer's bottom
            const int height = static_cast<int>(maxY - minY);
            Scissor scissor{.x0 = std::max(left, 0),
                            .y0 = std::max(image.height - (bottom + height), 0),
                            .x1 = std::min(left + width, image.width),
                            .y1 = std::min(image.height - bottom, image.height)};
            if (scissor.x0 >= scissor.x1 || scissor.y0 >= scissor.y1) continue;
            raster.setScissor(scissor);
            const RasterTexture texture = textureOf(cmd.TexRef, textures);
            raster.setTexture(texture);

            const auto vertex = [&](unsigned int index) {
                const ImDrawVert& v = vertices[static_cast<int>(index + cmd.VtxOffset)];
                Vertex out;
                out.x = snap(v.pos.x, origin.x, scaleX);
                out.y = snap(v.pos.y, origin.y, scaleY);
                out.u = texelCoordinate(v.uv.x, texture.width);
                out.v = texelCoordinate(v.uv.y, texture.height);
                for (std::size_t i = 0; i < 4; ++i)
                    out.color[i] = (v.col >> (8 * i)) & 0xffU; // IM_COL32: R in the low byte, A in the high one
                return out;
            };
            for (unsigned int i = 0; i + 2 < cmd.ElemCount; i += 3) {
                const unsigned int at = cmd.IdxOffset + i;
                raster.triangle(vertex(indices[static_cast<int>(at)]), vertex(indices[static_cast<int>(at + 1)]),
                                vertex(indices[static_cast<int>(at + 2)]));
            }
        }
    }
    return image;
}

RasterImage cropImage(const RasterImage& image, int x, int y, int width, int height) {
    const int x0 = std::clamp(x, 0, image.width);
    const int y0 = std::clamp(y, 0, image.height);
    const int x1 = std::clamp(x + std::max(width, 0), x0, image.width);
    const int y1 = std::clamp(y + std::max(height, 0), y0, image.height);
    RasterImage out;
    out.width = x1 - x0;
    out.height = y1 - y0;
    out.rgba.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
    const auto rowBytes = static_cast<std::size_t>(out.width) * 4;
    for (int row = 0; row < out.height; ++row) {
        const auto from = (static_cast<std::size_t>(y0 + row) * static_cast<std::size_t>(image.width) +
                           static_cast<std::size_t>(x0)) *
                          4;
        std::copy_n(image.rgba.begin() + static_cast<std::ptrdiff_t>(from), rowBytes,
                    out.rgba.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(row) * rowBytes));
    }
    return out;
}

} // namespace imlui::testing
