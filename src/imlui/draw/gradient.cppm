// Gradient fills and filled polygons: linear and radial color gradients with any number of stops over a rectangle, a
// disc or any polygon (concave too), anti-aliased, culled to the clip rect like the other shape helpers.
//
// Colors between two stops are mixed premultiplied (as CSS does), so a stop that fades to transparent fades its
// neighbor's color, not black. The GPU mixes a vertex's colors straight (not premultiplied) and only linearly, so a
// shape gets vertices wherever that would show: a radial disc rings at its stops and between them, a polygon or a
// rectangle its triangles cut along a linear gradient's stop lines and split until the colors the GPU mixes stay within
// a 255th of the gradient's.
export module imlui.draw.gradient;

import std;

import imgui;
import imlui.color;
import imlui.draw.primitives;

export namespace imlui::draw {

/// A gradient's color at `pos` along it (0: its start, 1: its end), straight (not premultiplied).
struct GradientStop {
    float pos = 0.0f;
    Color color;
};

/// A linear gradient from `from` (position 0) to `to` (position 1), or a radial one from `center` (0) to `radius`
/// (1), in pixels. Before the first stop's position the gradient has the first stop's color, after the last the last's.
struct Gradient {
    enum class Kind : std::uint8_t { Linear, Radial };
    Kind kind = Kind::Linear;
    ImVec2 from{}, to{};
    ImVec2 center{};
    float radius = 0.0f;
    /// A radial gradient's warp: the linear map (row-major 2x2) applied to a point's offset from `center` before its
    /// distance is measured, so its circles show as ellipses (the inverse of a Canvas painter transform that isn't a
    /// rotation and uniform scale). The identity: circles. fillRadialGradient() draws circles whatever it is.
    std::array<float, 4> warp{1.0f, 0.0f, 0.0f, 1.0f};
    std::vector<GradientStop> stops; ///< ascending positions; empty draws nothing

    /// The position along the gradient of the point `p`.
    [[nodiscard]] float position(ImVec2 p) const;
    /// The color at position `t`, premultiplied (x, y, z: red, green and blue times alpha; w: alpha).
    [[nodiscard]] ImVec4 premultiplied(float t) const;
    /// The color at position `t`, straight, as a vertex gets it: a transparent one has the color of the nearest stop
    /// that isn't, so the GPU, mixing straight, fades that color out instead of mixing in black.
    [[nodiscard]] Color colorAt(float t) const;
};

/// Fills the polygon `points` (pixels; concave allowed, not self-intersecting, either winding) with `c`, anti-aliased.
/// Repeated points are dropped; fewer than three, a point that isn't finite or a zero area draws nothing.
void fillPolygon(ImDrawList* dl, std::span<const ImVec2> points, Color c);
/// fillPolygon() with the gradient `g`, evaluated at the vertices of the polygon's triangles, which are split where
/// the gradient isn't linear across them (shadeGradient()).
void fillPolygon(ImDrawList* dl, std::span<const ImVec2> points, const Gradient& g);
/// Fills the rect [a, b] with rounded corners, as fillRoundRect() (snapped to whole pixels), with the gradient `g`.
void fillGradientRect(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Gradient& g);
/// Fills the disc of the radial gradient `g` (its center and radius) with it: rings at its stops and between them
/// where the mix would show, an anti-aliased edge.
void fillRadialGradient(ImDrawList* dl, const Gradient& g);

} // namespace imlui::draw

module :private;

namespace imlui::draw {

/// Colors the vertices `dl` got from vertex `fromVertex` and index `fromIndex` on (a shape just filled, in any color)
/// with `g`, keeping each vertex's alpha as a factor (the anti-aliased fringe), and splits the triangles whose
/// vertices are all inside the shape (the highest alpha) until the gradient is linear enough across them: along a
/// linear gradient's stop lines, then at the middle of the longest side. Parts out of the clip rect aren't split.
void shadeGradient(ImDrawList* dl, int fromVertex, int fromIndex, const Gradient& g);

namespace {

/// The largest error, per channel (0..1), between the colors the GPU mixes and the gradient's.
constexpr float colorTolerance = 1.0f / 255.0f;
/// How deep shadeGradient() splits a triangle, and how many triangles it adds per shape at most.
constexpr int maxSplitDepth = 16;
constexpr std::size_t maxSplitTriangles = 16384;
/// The most rings a radial disc has, and the most vertices on one ring.
constexpr std::size_t maxRings = 64;
constexpr int maxRingSegments = 1024;
/// How far (pixels) a disc's edge may stray from the circle.
constexpr float edgeTolerance = 0.2f;

using DrawIdx = std::remove_pointer_t<decltype(ImDrawList::_IdxWritePtr)>;

ImVec4 premultiply(Color c) { return {c.r * c.a, c.g * c.a, c.b * c.a, c.a}; }

/// Premultiplied, the color the GPU shows for straight vertex colors mixed in equal parts.
ImVec4 shown(std::span<const Color> colors) {
    ImVec4 m{0, 0, 0, 0};
    for (const Color& c : colors) {
        m.x += c.r;
        m.y += c.g;
        m.z += c.b;
        m.w += c.a;
    }
    const float k = 1.0f / static_cast<float>(colors.size());
    m = {m.x * k, m.y * k, m.z * k, m.w * k};
    return {m.x * m.w, m.y * m.w, m.z * m.w, m.w};
}

float difference(ImVec4 a, ImVec4 b) {
    return std::max({std::fabs(a.x - b.x), std::fabs(a.y - b.y), std::fabs(a.z - b.z), std::fabs(a.w - b.w)});
}

ImVec2 mid(ImVec2 a, ImVec2 b) { return {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}; }
float distance2(ImVec2 a, ImVec2 b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }

ImU32 vertexColor(Color c, float alpha) { return clampColor(c.withAlpha(c.a * alpha)).u32(); }

/// A corner of a triangle shadeGradient() splits: its position and straight color.
struct Corner {
    ImVec2 pos;
    Color color;
};

Corner cornerAt(const Gradient& g, ImVec2 p) { return {p, g.colorAt(g.position(p))}; }

/// How far the GPU's mix of `corners`' colors is from the gradient at `p`.
float mixError(const Gradient& g, ImVec2 p, std::span<const Color> corners) {
    return difference(shown(corners), g.premultiplied(g.position(p)));
}

float triangleError(const Gradient& g, const Corner& a, const Corner& b, const Corner& c) {
    const ImVec2 centroid{(a.pos.x + b.pos.x + c.pos.x) / 3.0f, (a.pos.y + b.pos.y + c.pos.y) / 3.0f};
    return std::max({mixError(g, mid(a.pos, b.pos), std::array{a.color, b.color}),
                     mixError(g, mid(b.pos, c.pos), std::array{b.color, c.color}),
                     mixError(g, mid(c.pos, a.pos), std::array{c.color, a.color}),
                     mixError(g, centroid, std::array{a.color, b.color, c.color})});
}

/// shadeGradient()'s scratch: main thread only, like all ImGui code; reused so a shape allocates nothing.
std::vector<std::array<Corner, 3>> toSplit;
std::vector<Corner> splitOut;
std::vector<ImVec2> polygon;

/// Splits the triangle (a, b, c) at the middle of its longest side until the GPU's mix is within colorTolerance
/// of `g` (or maxSplitDepth, or maxSplitTriangles), appending the triangles to splitOut.
void split(ImDrawList* dl, const Gradient& g, const Corner& a, const Corner& b, const Corner& c, int depth) {
    // A part out of view would be clipped: dropped instead of split further.
    if (!rectVisible(dl, {std::min({a.pos.x, b.pos.x, c.pos.x}), std::min({a.pos.y, b.pos.y, c.pos.y})},
                     {std::max({a.pos.x, b.pos.x, c.pos.x}), std::max({a.pos.y, b.pos.y, c.pos.y})}))
        return;
    if (depth >= maxSplitDepth || splitOut.size() / 3 >= maxSplitTriangles ||
        triangleError(g, a, b, c) <= colorTolerance) {
        splitOut.insert(splitOut.end(), {a, b, c});
        return;
    }
    const float ab = distance2(a.pos, b.pos), bc = distance2(b.pos, c.pos), ca = distance2(c.pos, a.pos);
    if (ab >= bc && ab >= ca) {
        const Corner m = cornerAt(g, mid(a.pos, b.pos));
        split(dl, g, a, m, c, depth + 1);
        split(dl, g, m, b, c, depth + 1);
    } else if (bc >= ca) {
        const Corner m = cornerAt(g, mid(b.pos, c.pos));
        split(dl, g, a, b, m, depth + 1);
        split(dl, g, a, m, c, depth + 1);
    } else {
        const Corner m = cornerAt(g, mid(c.pos, a.pos));
        split(dl, g, a, b, m, depth + 1);
        split(dl, g, m, b, c, depth + 1);
    }
}

/// For a linear gradient: cuts the triangle (a, b, c) along the lines of the stops from `from` on that cross it, where
/// the colors' slope changes (halving would only close in on such a line), then split()s each piece, which is linear
/// in the premultiplied colors.
void cutAtStops(ImDrawList* dl, const Gradient& g, const Corner& a, const Corner& b, const Corner& c,
                std::size_t from) {
    const std::array<Corner, 3> k{a, b, c};
    const std::array<float, 3> t{g.position(a.pos), g.position(b.pos), g.position(c.pos)};
    const float lo = std::min({t[0], t[1], t[2]}), hi = std::max({t[0], t[1], t[2]});
    for (std::size_t i = from; i < g.stops.size(); ++i) {
        const float s = g.stops[i].pos;
        if (!(s > lo + 1e-6f && s < hi - 1e-6f)) continue;
        // The corner alone on its side of the line t = s, and where the line cuts its two sides.
        std::size_t lone = 0;
        for (std::size_t j = 0; j < 3; ++j)
            if ((t[j] < s) != (t[(j + 1) % 3] < s) && (t[j] < s) != (t[(j + 2) % 3] < s)) lone = j;
        const std::size_t q = (lone + 1) % 3, r = (lone + 2) % 3;
        const auto cut = [&](std::size_t other) {
            const float u = (s - t[lone]) / (t[other] - t[lone]);
            const ImVec2 p = k[lone].pos, o = k[other].pos;
            return Corner{{p.x + (o.x - p.x) * u, p.y + (o.y - p.y) * u}, g.colorAt(s)};
        };
        const Corner pq = cut(q), pr = cut(r);
        cutAtStops(dl, g, k[lone], pq, pr, i + 1);
        cutAtStops(dl, g, pq, k[q], k[r], i + 1);
        cutAtStops(dl, g, pq, k[r], pr, i + 1);
        return;
    }
    split(dl, g, a, b, c, 0);
}

bool samePoint(ImVec2 a, ImVec2 b) { return std::fabs(a.x - b.x) < 0.01f && std::fabs(a.y - b.y) < 0.01f; }

/// Copies `points` into `polygon` ready for AddConcavePolyFilled: no repeated points, clockwise on screen (the winding
/// whose anti-aliased fringe ImGui puts outside). False when there is nothing to fill or it is out of view.
bool preparePolygon(ImDrawList* dl, std::span<const ImVec2> points) {
    polygon.clear();
    ImVec2 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    ImVec2 hi{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    for (const ImVec2 p : points) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
        if (!polygon.empty() && samePoint(polygon.back(), p)) continue;
        polygon.push_back(p);
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
    }
    while (polygon.size() > 1 && samePoint(polygon.back(), polygon.front()))
        polygon.pop_back();
    if (polygon.size() < 3 || !rectVisible(dl, lo, hi)) return false;
    double area = 0.0; // twice the signed area, positive clockwise on screen (y down)
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++)
        area += static_cast<double>(polygon[j].x) * static_cast<double>(polygon[i].y) -
                static_cast<double>(polygon[i].x) * static_cast<double>(polygon[j].y);
    if (area == 0.0) return false;
    if (area < 0.0) std::ranges::reverse(polygon);
    return true;
}

} // namespace

float Gradient::position(ImVec2 p) const {
    if (kind == Kind::Radial) {
        if (!(radius > 0.0f)) return 1.0f;
        const ImVec2 d{p.x - center.x, p.y - center.y};
        const ImVec2 w{warp[0] * d.x + warp[1] * d.y, warp[2] * d.x + warp[3] * d.y};
        return std::sqrt(w.x * w.x + w.y * w.y) / radius;
    }
    const ImVec2 d{to.x - from.x, to.y - from.y};
    const float len2 = d.x * d.x + d.y * d.y;
    return len2 > 0.0f ? ((p.x - from.x) * d.x + (p.y - from.y) * d.y) / len2 : 0.0f;
}

ImVec4 Gradient::premultiplied(float t) const {
    if (stops.empty()) return {0, 0, 0, 0};
    if (std::isnan(t) || t <= stops.front().pos) return premultiply(stops.front().color);
    if (t >= stops.back().pos) return premultiply(stops.back().color);
    const auto next = std::ranges::upper_bound(stops, t, {}, &GradientStop::pos); // within (begin, end): see above
    const GradientStop& a = *std::prev(next);
    const GradientStop& b = *next;
    const float span = b.pos - a.pos;
    const float u = span > 0.0f ? (t - a.pos) / span : 1.0f;
    const ImVec4 pa = premultiply(a.color), pb = premultiply(b.color);
    return {pa.x + (pb.x - pa.x) * u, pa.y + (pb.y - pa.y) * u, pa.z + (pb.z - pa.z) * u, pa.w + (pb.w - pa.w) * u};
}

Color Gradient::colorAt(float t) const {
    const ImVec4 p = premultiplied(t);
    if (p.w > 1.0f / 4096.0f) return clampColor({p.x / p.w, p.y / p.w, p.z / p.w, p.w});
    // Transparent here: the color of the nearest stop that isn't, faded out.
    const GradientStop* nearest = nullptr;
    for (const GradientStop& s : stops)
        if (s.color.a > 0.0f && (!nearest || std::fabs(s.pos - t) < std::fabs(nearest->pos - t))) nearest = &s;
    if (!nearest) return stops.empty() ? Color{0, 0, 0, 0} : stops.front().color.withAlpha(0.0f);
    return nearest->color.withAlpha(std::max(0.0f, p.w));
}

void shadeGradient(ImDrawList* dl, int fromVertex, int fromIndex, const Gradient& g) {
    const int vertexEnd = dl->VtxBuffer.Size, indexEnd = dl->IdxBuffer.Size;
    if (fromVertex >= vertexEnd || g.stops.empty()) return;
    ImDrawVert* const v = dl->VtxBuffer.Data;
    ImU32 full = 0;
    for (int i = fromVertex; i < vertexEnd; ++i)
        full = std::max(full, v[i].col >> 24);
    if (full == 0) return;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();

    // The triangles inside the shape whose colors the GPU would mix too far from the gradient's: taken out (their
    // indices made a point, which draws nothing) and drawn split below. The fringe's are a pixel wide.
    toSplit.clear();
    const auto base = static_cast<int>(dl->_CmdHeader.VtxOffset); // the shape's indices count from it
    for (int i = fromIndex; i + 2 < indexEnd; i += 3) {
        DrawIdx* idx = dl->IdxBuffer.Data + i;
        std::array<Corner, 3> tri;
        bool inside = true;
        for (std::size_t k = 0; k < 3 && inside; ++k) {
            const int at = base + static_cast<int>(idx[k]);
            inside = at >= fromVertex && at < vertexEnd && (v[at].col >> 24) == full;
            if (inside) tri[k] = cornerAt(g, v[at].pos);
        }
        if (!inside || triangleError(g, tri[0], tri[1], tri[2]) <= colorTolerance) continue;
        toSplit.push_back(tri);
        idx[1] = idx[0];
        idx[2] = idx[0];
    }

    const float fullAlpha = static_cast<float>(full) / 255.0f;
    for (int i = fromVertex; i < vertexEnd; ++i) {
        const float alpha = static_cast<float>(v[i].col >> 24) / 255.0f;
        v[i].col = vertexColor(g.colorAt(g.position(v[i].pos)), alpha);
    }

    splitOut.clear();
    for (const auto& [a, b, c] : toSplit)
        if (g.kind == Gradient::Kind::Linear)
            cutAtStops(dl, g, a, b, c, 0);
        else
            split(dl, g, a, b, c, 0);
    // Written in batches that fit 16-bit indices: PrimReserve starts a new VtxOffset when the vertices would pass them.
    constexpr std::size_t batch = 3 * 4096;
    for (std::size_t at = 0; at < splitOut.size(); at += batch) {
        const std::size_t n = std::min(batch, splitOut.size() - at);
        dl->PrimReserve(static_cast<int>(n), static_cast<int>(n));
        for (std::size_t k = 0; k < n; ++k) {
            const Corner& c = splitOut[at + k];
            dl->PrimWriteIdx(static_cast<DrawIdx>(dl->_VtxCurrentIdx));
            dl->PrimWriteVtx(c.pos, uv, vertexColor(c.color, fullAlpha));
        }
    }
}

void fillPolygon(ImDrawList* dl, std::span<const ImVec2> points, Color c) {
    if (c.a <= 0.0f || !preparePolygon(dl, points)) return;
    dl->AddConcavePolyFilled(polygon.data(), static_cast<int>(polygon.size()), c.u32());
}

void fillPolygon(ImDrawList* dl, std::span<const ImVec2> points, const Gradient& g) {
    if (g.stops.empty() || !preparePolygon(dl, points)) return;
    const int fromVertex = dl->VtxBuffer.Size, fromIndex = dl->IdxBuffer.Size;
    dl->AddConcavePolyFilled(polygon.data(), static_cast<int>(polygon.size()), 0xFFFFFFFFu);
    shadeGradient(dl, fromVertex, fromIndex, g);
}

void fillGradientRect(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, const Gradient& g) {
    if (g.stops.empty()) return;
    const int fromVertex = dl->VtxBuffer.Size, fromIndex = dl->IdxBuffer.Size;
    fillRoundRect(dl, a, b, radius, Color{1, 1, 1, 1});
    shadeGradient(dl, fromVertex, fromIndex, g);
}

void fillRadialGradient(ImDrawList* dl, const Gradient& g) {
    const float r = g.radius;
    const ImVec2 c = g.center;
    if (g.stops.empty() || !(r >= 0.5f) || !std::isfinite(r) || !std::isfinite(c.x) || !std::isfinite(c.y)) return;
    if (std::ranges::none_of(g.stops, [](const GradientStop& s) { return s.color.a > 0.0f; })) return;
    if (!rectVisible(dl, {c.x - r, c.y - r}, {c.x + r, c.y + r})) return;

    // Ring positions (0..1 of the radius): the stops', then halves between two where the GPU's straight mix of the
    // two rings' colors would stray from the gradient (a stop that fades to transparent, say).
    std::vector<float> rings{0.0f, 1.0f};
    for (const GradientStop& s : g.stops)
        if (s.pos > 0.0f && s.pos < 1.0f) rings.push_back(s.pos);
    std::ranges::sort(rings);
    rings.erase(std::ranges::unique(rings).begin(), rings.end());
    const auto refine = [&](this const auto& self, float t0, float t1, int depth, std::vector<float>& out) -> void {
        const float tm = (t0 + t1) * 0.5f;
        if (depth < 8 && (t1 - t0) * r > 1.0f && out.size() < maxRings &&
            difference(shown(std::array{g.colorAt(t0), g.colorAt(t1)}), g.premultiplied(tm)) > colorTolerance) {
            self(t0, tm, depth + 1, out);
            out.push_back(tm);
            self(tm, t1, depth + 1, out);
        }
    };
    std::vector<float> ts{0.0f};
    for (std::size_t i = 0; i + 1 < rings.size(); ++i) {
        refine(rings[i], rings[i + 1], 0, ts);
        ts.push_back(rings[i + 1]);
    }

    const bool aa = (dl->Flags & ImDrawFlags_AAFill) != 0;
    const float fringe = aa ? dl->_FringeScale : 0.0f;
    const float edge = std::max(0.0f, r - fringe * 0.5f); // where position 1 lies; the fringe fades out past it
    const int ringCount = static_cast<int>(ts.size()) - 1 + (aa ? 1 : 0); // rings around the center vertex
    const float step = r > edgeTolerance ? 2.0f * std::acos(1.0f - edgeTolerance / r) : 1.0f;
    int n = std::clamp(static_cast<int>(std::ceil(2.0f * pi / step)), 12, maxRingSegments);
    n = std::min(n, (65535 - 1) / std::max(1, ringCount)); // one PrimReserve, within 16-bit indices
    if (ringCount < 1 || n < 3) return;

    dl->PrimReserve(n * 3 + (ringCount - 1) * n * 6, 1 + ringCount * n);
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const unsigned center = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(c, uv, vertexColor(g.colorAt(0.0f), 1.0f));
    const double turn = 2.0 * std::numbers::pi / n;
    for (int k = 1; k <= ringCount; ++k) {
        const bool fringeRing = aa && k == ringCount;
        const float t = fringeRing ? 1.0f : ts[static_cast<std::size_t>(k)];
        const float rho = fringeRing ? r + fringe * 0.5f : t * edge;
        const ImU32 col = vertexColor(g.colorAt(t), fringeRing ? 0.0f : 1.0f);
        for (int j = 0; j < n; ++j) {
            const double a = turn * j;
            dl->PrimWriteVtx({c.x + static_cast<float>(std::cos(a)) * rho, c.y + static_cast<float>(std::sin(a)) * rho},
                             uv, col);
        }
    }
    const auto at = [&](int ring, int j) {
        return static_cast<DrawIdx>(center + static_cast<unsigned>(1 + (ring - 1) * n + j % n));
    };
    for (int j = 0; j < n; ++j) {
        dl->PrimWriteIdx(static_cast<DrawIdx>(center));
        dl->PrimWriteIdx(at(1, j));
        dl->PrimWriteIdx(at(1, j + 1));
    }
    for (int k = 1; k < ringCount; ++k)
        for (int j = 0; j < n; ++j) {
            dl->PrimWriteIdx(at(k, j));
            dl->PrimWriteIdx(at(k + 1, j));
            dl->PrimWriteIdx(at(k + 1, j + 1));
            dl->PrimWriteIdx(at(k, j));
            dl->PrimWriteIdx(at(k + 1, j + 1));
            dl->PrimWriteIdx(at(k, j + 1));
        }
}

} // namespace imlui::draw
