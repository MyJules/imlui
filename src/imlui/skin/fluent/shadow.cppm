// Fluent 2's shadows (`shadow2` .. `shadow64`: an ambient and a key layer, each a CSS box shadow `0 <y> <blur>
// <color>`), drawn with ImGui primitives around a rounded rect: a card's, a menu's, a tooltip's, a dialog's.
//
// Both layers go into one mesh of rings around the element's outline. Ring k lies t_k outside it (the outline offset
// by t_k: the same corner centers, the radius plus t_k), the rings closer together near the edge, where a shadow
// changes fastest, out to where both layers have faded (3 sigma past the key layer's offset). Each vertex takes the
// layers' alpha where it lies: CSS blurs a layer's rounded rect with a Gaussian of sigma = blur / 2, approximated from
// the signed distance d to that rect as Phi(-d / sigma) (exact along a straight edge, close at a corner whose radius is
// small next to the blur); the ambient layer is composited over the key layer, as CSS paints its first shadow on top.
// Between the vertices the GPU interpolates. Nothing is drawn inside the element, which its opaque fill hides: drawn
// after the fill (a popup's window), the shadow doesn't darken it; drawn before (a card in its parent's draw list), it
// costs no fill under it.
//
// The mesh depends only on the rect's size, the radius and the shadow's layers, so it is built once and kept: a frame
// copies its vertices, translated, and the indices every mesh shares (shadowVertices and shadowIndices a call).
export module imlui.skin.fluent.shadow;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.colors;
import imlui.theme.dpi;
import imlui.draw.primitives;
import imlui.diag.cache_registry;

export namespace imlui::fluent {

/// One layer of a Fluent shadow, in pixels: the CSS box shadow `0 offsetY blur color`.
struct ShadowLayer {
    Color color;
    float offsetY = 0; ///< downward
    float blur = 0;    ///< CSS's blur radius: a Gaussian of sigma blur / 2
};
/// The layers a shadow draws, the ambient one first.
struct ShadowLayers {
    std::array<ShadowLayer, 2> layer{};
    int count = 0;
};
/// `shadow`'s layers in pixels (its dp through dp()), leaving out a layer that shows nothing: a transparent one, or
/// one without blur or offset (it lies under the element).
[[nodiscard]] ShadowLayers shadowLayers(const Shadow& shadow);

/// How far a shadow reaches past the element's edges, pixels: where its layers have faded to 3 sigma.
struct ShadowReach {
    float sides = 0, top = 0, bottom = 0;
};
[[nodiscard]] ShadowReach shadowReach(const Shadow& shadow);

/// Draws `shadow` around the rounded rect [a, b] (`radius` pixels) into `dl`, outside the rect and its outermost
/// pixel (under the element's anti-aliased edge): the element's opaque fill covers the rest, so draw it before the
/// fill or in a window under the element's. Nothing for a shadow without layers, an empty rect, or out of the clip
/// rect.
void drawShadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Shadow& shadow);
/// Draws `shadow` around the current window (a popup, a tooltip, a dialog: its rect, `radius` pixels) into the
/// window's own draw list, over its background: from the window's edge out, with the clip rect lifted to the whole
/// viewport while it draws, as the shadow lies outside the window.
void drawWindowShadow(const Shadow& shadow, float radius);

/// The mesh: shadowRings rings of 4 corners of shadowCornerSegments + 1 points.
inline constexpr int shadowRings = 10;
inline constexpr int shadowCornerSegments = 6;
/// The vertices and indices one shadow adds to a draw list.
inline constexpr int shadowVertices = shadowRings * 4 * (shadowCornerSegments + 1);
inline constexpr int shadowIndices = (shadowRings - 1) * 4 * (shadowCornerSegments + 1) * 6;
/// The meshes kept at most (one per size, radius and token); past it the cache starts over.
inline constexpr std::size_t shadowCacheLimit = 512;
/// A mesh not drawn for more than this many frames is dropped (looked for every shadowSweepFrames frames): the sizes
/// a width transition or a resize went through don't stay, and the cache gives their memory back once they're gone.
inline constexpr int shadowKeepFrames = 120;
inline constexpr int shadowSweepFrames = 60;
/// The meshes kept now (tests).
[[nodiscard]] std::size_t shadowCacheSize();

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr int perCorner = shadowCornerSegments + 1;
constexpr int perRing = 4 * perCorner;
constexpr float sigmas = 3.0f; ///< how far out a layer is drawn, in its sigma

/// The standard normal distribution's CDF.
float phi(float x) { return 0.5f * std::erfc(-x / std::numbers::sqrt2_v<float>); }

/// The signed distance from `p` to the rounded rect centered on `c`, half its size `h`, radius `r` (negative inside).
float roundedRectDistance(ImVec2 p, ImVec2 c, ImVec2 h, float r) {
    const float qx = std::fabs(p.x - c.x) - (h.x - r), qy = std::fabs(p.y - c.y) - (h.y - r);
    const float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

/// A layer's alpha at `p` around the element centered on `c` (half size `h`, radius `r`).
float layerAlpha(const ShadowLayer& l, ImVec2 p, ImVec2 c, ImVec2 h, float r) {
    const float d = roundedRectDistance(p, {c.x, c.y + l.offsetY}, h, r);
    const float sigma = l.blur * 0.5f;
    const float coverage = sigma > 0.0f ? phi(-d / sigma) : (d < 0.0f ? 1.0f : 0.0f);
    return l.color.a * coverage;
}

/// What a mesh is made for: the rect's size, the radius, where the rings start (pixels inside the edge) and the
/// layers, as floats.
using MeshKey = std::array<float, 16>;

struct MeshKeyHash {
    std::size_t operator()(const MeshKey& k) const noexcept {
        std::uint64_t h = 1469598103934665603ull; // FNV-1a over the floats' bits
        for (const float f : k) {
            h ^= std::bit_cast<std::uint32_t>(f);
            h *= 1099511628211ull;
        }
        return static_cast<std::size_t>(h);
    }
};

/// A shadow's vertices, relative to the rect's top-left corner.
struct Mesh {
    std::array<ImVec2, shadowVertices> pos;
    std::array<ImU32, shadowVertices> col;
};

/// A mesh and the frame it was last drawn on.
struct CachedMesh {
    Mesh mesh;
    int used = 0;
};

std::unordered_map<MeshKey, CachedMesh, MeshKeyHash> meshes; // main thread only, like all ImGui code
int sweptFrame = -1;                                         ///< the frame the last sweep ran on

/// Drops the meshes not drawn for more than shadowKeepFrames frames, every shadowSweepFrames frames (and those of a
/// context whose frames counted higher: another ImGui context's).
void sweepMeshes(int frame) {
    if (sweptFrame >= 0 && frame >= sweptFrame && frame - sweptFrame < shadowSweepFrames) return;
    sweptFrame = frame;
    std::erase_if(meshes,
                  [&](const auto& e) { return e.second.used > frame || frame - e.second.used > shadowKeepFrames; });
}

using DrawIndex = std::remove_pointer_t<decltype(ImDrawList::_IdxWritePtr)>;

/// The indices every mesh shares: a strip of quads between each ring and the next.
const std::array<DrawIndex, shadowIndices>& meshIndices() {
    static const std::array<DrawIndex, shadowIndices> indices = [] {
        std::array<DrawIndex, shadowIndices> out{};
        std::size_t n = 0;
        for (int ring = 0; ring + 1 < shadowRings; ++ring) {
            for (int i = 0; i < perRing; ++i) {
                const int j = (i + 1) % perRing;
                const int a = ring * perRing + i, b = ring * perRing + j;
                const int c = a + perRing, d = b + perRing;
                for (const int v : {a, b, d, a, d, c})
                    out[n++] = static_cast<DrawIndex>(v);
            }
        }
        return out;
    }();
    return indices;
}

Mesh buildMesh(float w, float h, float radius, float inner, const ShadowLayers& layers, float reach) {
    Mesh m;
    const ImVec2 center{w * 0.5f, h * 0.5f}, half{w * 0.5f, h * 0.5f};
    const float r = std::clamp(radius, 0.0f, std::min(half.x, half.y));
    constexpr float quarter = std::numbers::pi_v<float> * 0.5f;
    std::size_t v = 0;
    for (int ring = 0; ring < shadowRings; ++ring) {
        // Denser near the edge, where the layers change fastest (f^1.5: the steps grow from a fraction of the small
        // ambient blur near the edge to about two thirds of the key's sigma at the reach, so a large shadow shows no
        // bands where the slope changes from step to step).
        const float f = static_cast<float>(ring) / static_cast<float>(shadowRings - 1);
        const float t = -inner + (reach + inner) * f * std::sqrt(f);
        // The outline offset by t: the corner centers `inset` inside the rect's edges, the radius r + t (a negative
        // t past the radius makes a smaller rect with square corners).
        const float inset = std::min(std::max(r, -t), std::min(half.x, half.y));
        const float rr = std::max(0.0f, r + t);
        const std::array<ImVec2, 4> centers{ImVec2{inset, inset}, ImVec2{w - inset, inset},
                                            ImVec2{w - inset, h - inset}, ImVec2{inset, h - inset}};
        for (int corner = 0; corner < 4; ++corner) {
            // Clockwise from the left edge: top-left from pi, top-right from 3pi/2, bottom-right from 0, ...
            const float start = quarter * static_cast<float>((corner + 2) % 4);
            for (int s = 0; s < perCorner; ++s) {
                const float angle = start + quarter * static_cast<float>(s) / static_cast<float>(shadowCornerSegments);
                const ImVec2 p{centers[static_cast<std::size_t>(corner)].x + rr * std::cos(angle),
                               centers[static_cast<std::size_t>(corner)].y + rr * std::sin(angle)};
                // The ambient layer over the key layer.
                Color c{0, 0, 0, 0};
                for (int i = layers.count - 1; i >= 0; --i) {
                    const ShadowLayer& l = layers.layer[static_cast<std::size_t>(i)];
                    const float a = layerAlpha(l, p, center, half, r);
                    const float out = a + c.a * (1.0f - a);
                    if (out > 0.0f) {
                        const float k = c.a * (1.0f - a);
                        c = {(l.color.r * a + c.r * k) / out, (l.color.g * a + c.g * k) / out,
                             (l.color.b * a + c.b * k) / out, out};
                    }
                }
                m.pos[v] = p;
                m.col[v] = c.u32();
                ++v;
            }
        }
    }
    return m;
}

const Mesh& meshFor(float w, float h, float radius, float inner, const ShadowLayers& layers, float reach) {
    MeshKey key{w, h, radius, inner};
    for (int i = 0; i < layers.count; ++i) {
        const ShadowLayer& l = layers.layer[static_cast<std::size_t>(i)];
        const std::size_t at = 4 + static_cast<std::size_t>(i) * 6;
        key[at] = l.color.r;
        key[at + 1] = l.color.g;
        key[at + 2] = l.color.b;
        key[at + 3] = l.color.a;
        key[at + 4] = l.offsetY;
        key[at + 5] = l.blur;
    }
    const int frame = ImGui::GetFrameCount();
    sweepMeshes(frame);
    if (const auto it = meshes.find(key); it != meshes.end()) {
        it->second.used = frame;
        return it->second.mesh;
    }
    if (meshes.size() >= shadowCacheLimit) meshes.clear();
    return meshes.emplace(key, CachedMesh{.mesh = buildMesh(w, h, radius, inner, layers, reach), .used = frame})
        .first->second.mesh;
}

/// A shadow whose rings start `inner` pixels inside the rect's edge.
void draw(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Shadow& shadow, float inner) {
    const ShadowLayers layers = shadowLayers(shadow);
    if (layers.count == 0 || !(b.x - a.x > 0.0f) || !(b.y - a.y > 0.0f)) return;
    const ShadowReach reach = shadowReach(shadow);
    if (!draw::rectVisible(dl, {a.x - reach.sides, a.y - reach.top}, {b.x + reach.sides, b.y + reach.bottom})) return;
    const float ringReach = std::max({reach.sides, reach.top, reach.bottom});
    const Mesh& m = meshFor(b.x - a.x, b.y - a.y, radius, inner, layers, ringReach);
    const std::array<DrawIndex, shadowIndices>& indices = meshIndices();

    dl->PrimReserve(shadowIndices, shadowVertices);
    const unsigned base = dl->_VtxCurrentIdx;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    ImDrawVert* vtx = dl->_VtxWritePtr;
    for (std::size_t i = 0; i < m.pos.size(); ++i)
        vtx[i] = ImDrawVert{{a.x + m.pos[i].x, a.y + m.pos[i].y}, uv, m.col[i]};
    DrawIndex* idx = dl->_IdxWritePtr;
    for (std::size_t i = 0; i < indices.size(); ++i)
        idx[i] = static_cast<DrawIndex>(base + indices[i]);
    dl->_VtxWritePtr += shadowVertices;
    dl->_IdxWritePtr += shadowIndices;
    dl->_VtxCurrentIdx += shadowVertices;
}

} // namespace

ShadowLayers shadowLayers(const Shadow& shadow) {
    ShadowLayers out;
    const auto add = [&](Color color, float offsetY, float blur) {
        if (color.a <= 0.0f || (blur <= 0.0f && offsetY == 0.0f)) return;
        out.layer[static_cast<std::size_t>(out.count++)] = {color, dp(offsetY), dp(std::max(0.0f, blur))};
    };
    add(shadow.ambient, 0.0f, shadow.ambientBlur);
    add(shadow.key, shadow.keyY, shadow.keyBlur);
    return out;
}

ShadowReach shadowReach(const Shadow& shadow) {
    ShadowReach r;
    const ShadowLayers layers = shadowLayers(shadow);
    for (int i = 0; i < layers.count; ++i) {
        const ShadowLayer& l = layers.layer[static_cast<std::size_t>(i)];
        const float spread = sigmas * l.blur * 0.5f;
        r.sides = std::max(r.sides, spread);
        r.top = std::max(r.top, spread - l.offsetY);
        r.bottom = std::max(r.bottom, spread + l.offsetY);
    }
    return r;
}

void drawShadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Shadow& shadow) {
    draw(dl, a, b, radius, shadow, 1.0f);
}

void drawWindowShadow(const Shadow& shadow, float radius) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    dl->PushClipRectFullScreen();
    draw(dl, pos, {pos.x + size.x, pos.y + size.y}, radius, shadow, 0.0f);
    dl->PopClipRect();
}

std::size_t shadowCacheSize() { return meshes.size(); }

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound. Dropped by age (a mesh not drawn for
// shadowKeepFrames, looked for every shadowSweepFrames), and started over at shadowCacheLimit.
const bool registeredMeshes = diag::registerCache(
    "fluent.shadowMeshes", diag::Bound::lru(shadowCacheLimit, shadowKeepFrames + shadowSweepFrames),
    [](const diag::CacheContext&) {
        return diag::CacheSize{.entries = meshes.size(), .bytes = meshes.size() * sizeof(CachedMesh)};
    },
    // Low memory: the meshes not drawn on this frame or the last go (a shadow drawn again builds its mesh again).
    [] {
        const int frame = ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : 0;
        std::erase_if(meshes, [&](const auto& e) { return e.second.used > frame || frame - e.second.used > 1; });
    });

} // namespace

} // namespace imlui::fluent
