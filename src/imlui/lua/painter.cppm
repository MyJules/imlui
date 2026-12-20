// The painter object handed to Canvas.onPaint: immediate drawing into the
// canvas' ImGui draw list, in dp relative to the canvas origin. Lines, rects and
// circles use the Material shape helpers (imlui.widgets.common): true radii, smooth
// arcs and pixel-snapped strokes. Polygons, gradients, curves and paths use
// imlui.draw.gradient and imlui.draw.curves, flattened in pixels.
//
// In a terminal's cells (beginPaint() with a DotGrid: imlui.draw.dots) every stroke (a line, a polyline, an arc, a
// curve, a path's stroke, a rect's or a circle's outline) is a line of braille dots, one dot wide whatever its
// thickness, its curves flattened at the dots' resolution; the dots are written out as characters when the painting
// ends, over the canvas's fills, and a cell that text or an icon of the canvas lies in shows that instead. Fills and
// text draw as in a window.
export module imlui.lua.painter;

import std;

import lua;
import imgui;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.font_face_scope;
import imlui.theme.typography;
import imlui.theme.color_spec;
import imlui.theme.theme;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.value;
import imlui.types.lua_convert;
import imlui.ui.enum_names;
import imlui.widgets.common;
import imlui.draw.curves;
import imlui.text.shaping;
import imlui.draw.dots;
import imlui.draw.gradient;
import imlui.diag.cache_registry;
import imlui.theme.icons;

export namespace imlui::luaui {

/// Registers the painter metatable (registry "imlui.painter"). Call once per state.
void registerPainter(lua::State* state);

/// Directs painter calls to `drawList`, with (0, 0) at `origin` and no transform, until endPaint(). With `dots` (a
/// terminal's cells), strokes are dots of it over the cells of the draw list's clip rect (see above).
void beginPaint(ImDrawList* drawList, ImVec2 origin, draw::DotGrid* dots = nullptr);
/// Ends painting and resets the transform; writes out the dots of beginPaint()'s grid. When onPaint `finished` (it
/// didn't raise), a p:save() left without its p:restore() is reported (luaui::reportError).
void endPaint(bool finished = true);

/// For tests: `fault` runs with a method's name ("rect") inside the guard that turns a C++ exception into a Lua error,
/// before each painter method, so a test can throw there (no painter method throws on demand). Empty by default.
void setPainterFaultForTesting(std::function<void(std::string_view method)> fault);

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

ImDrawList* target = nullptr;
ImVec2 paintOrigin{};
draw::DotGrid* dots = nullptr; ///< in a terminal's cells: where the strokes go
/// How far (pixels) a flattened curve may stray: a quarter of a dot in cells, else draw::curveTolerance.
float tolerance() { return dots ? draw::dotWidth * 0.25f : draw::curveTolerance; }
std::function<void(std::string_view)> painterFault; ///< setPainterFaultForTesting()

// ---------------------------------------------------------------- the transform

/// An affine map of the plane: (x, y) -> (a x + c y + e, b x + d y + f), as a canvas 2D context's setTransform takes
/// it. The painter's maps a point in local pixels (a script's dp times the DPI scale) to pixels from the canvas's
/// top-left corner; its linear part is the same in dp and in pixels (the DPI scale is uniform).
struct Affine {
    float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;

    [[nodiscard]] ImVec2 apply(ImVec2 p) const { return {a * p.x + c * p.y + e, b * p.x + d * p.y + f}; }
    /// The linear part alone (a direction, an offset).
    [[nodiscard]] ImVec2 linear(ImVec2 v) const { return {a * v.x + c * v.y, b * v.x + d * v.y}; }
    [[nodiscard]] float det() const { return a * d - b * c; }
    /// This map after `m`: a point goes through `m` first (what translate, rotate and scale build, as a canvas 2D
    /// context's do: they apply to what is drawn after them, inside what was set before).
    [[nodiscard]] Affine then(const Affine& m) const {
        Affine r;
        r.a = a * m.a + c * m.b;
        r.b = b * m.a + d * m.b;
        r.c = a * m.c + c * m.d;
        r.d = b * m.c + d * m.d;
        r.e = a * m.e + c * m.f + e;
        r.f = b * m.e + d * m.f + f;
        return r;
    }
};

/// The most transforms p:save() keeps at once.
constexpr std::size_t maxSaves = 1024;

Affine xf;                 ///< the current transform (main thread only, like all painting)
std::vector<Affine> saves; ///< p:save()'s stack

/// The transform's linear part is the identity: only moved, so shapes draw exactly as without one.
bool translateOnly() { return xf.a == 1.0f && xf.b == 0.0f && xf.c == 0.0f && xf.d == 1.0f; }
/// The x and y axes stay along x and y (scaled, flipped): rects stay rects.
bool axisAligned() { return xf.b == 0.0f && xf.c == 0.0f; }
/// The geometric mean of the scales: the factor a stroke's width and a shape's area root take.
float meanScale() { return std::sqrt(std::fabs(xf.det())); }
/// The largest factor the transform stretches a length by (its largest singular value).
float maxScale() {
    const float s = (xf.a * xf.a + xf.b * xf.b + xf.c * xf.c + xf.d * xf.d) * 0.5f;
    const float det = xf.det();
    return std::sqrt(s + std::sqrt(std::max(0.0f, s * s - det * det)));
}
/// A rotation and a uniform scale, maybe mirrored: circles stay circles, angles stay angles.
bool conformal() {
    const float eps = 1e-5f * maxScale();
    return (std::fabs(xf.a - xf.d) <= eps && std::fabs(xf.b + xf.c) <= eps) ||
           (std::fabs(xf.a + xf.d) <= eps && std::fabs(xf.b - xf.c) <= eps);
}
/// A uniform scale by a positive factor, no rotation or mirroring: rects, circles and text keep their own drawing.
bool uniformUpright() { return axisAligned() && xf.a > 0.0f && std::fabs(xf.a - xf.d) <= 1e-5f * xf.a; }
/// The transform squashes the plane to a line or a point (a zero scale): nothing it maps shows.
bool collapsed() {
    const float det = xf.det();
    return !std::isfinite(det) || std::fabs(det) < 1e-12f || !std::isfinite(xf.e) || !std::isfinite(xf.f);
}

/// The point at local pixels `p`, in pixels on screen.
ImVec2 map(ImVec2 p) {
    const ImVec2 q = xf.apply(p);
    return {paintOrigin.x + q.x, paintOrigin.y + q.y};
}

/// The local pixels of the screen point `p` (the transform's inverse; the transform isn't collapsed()).
ImVec2 unmap(ImVec2 p) {
    const float det = xf.det();
    const float x = p.x - paintOrigin.x - xf.e, y = p.y - paintOrigin.y - xf.f;
    return {(xf.d * x - xf.c * y) / det, (-xf.b * x + xf.a * y) / det};
}

/// Moves the vertices `target` got from vertex `from` on by the linear map `m` (a, b, c, d as Affine's) around
/// `anchor`: what was drawn upright at a scale (text, an icon, a disc) turned, mirrored or stretched as the transform
/// says.
void mapVertices(int from, ImVec2 anchor, std::array<float, 4> m) {
    for (int i = from; i < target->VtxBuffer.Size; ++i) {
        ImVec2& p = target->VtxBuffer[i].pos;
        const float x = p.x - anchor.x, y = p.y - anchor.y;
        p = {anchor.x + m[0] * x + m[2] * y, anchor.y + m[1] * x + m[3] * y};
    }
}

/// The transform's linear part divided by `k`.
std::array<float, 4> linearOver(float k) { return {xf.a / k, xf.b / k, xf.c / k, xf.d / k}; }

/// A color spec's text as a key that unordered_map looks up by string_view (no std::string made for a lookup).
struct SpecHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
};

/// Role specs ("primary", "onSurface/0.6") resolved under the theme of `generation` (themeGeneration()): a painter
/// call looks its color up by the spec's text instead of searching the scheme's roles on every primitive. Emptied
/// when the theme changes, and when it holds maxCachedSpecs (specs a script makes on the fly, "primary/" .. alpha).
/// Hex specs ("#rrggbb") aren't kept: they parse as fast as a lookup.
struct SpecCache {
    std::uint64_t generation = 0;
    std::unordered_map<std::string, std::optional<Color>, SpecHash, std::equal_to<>> colors;
};
SpecCache specCache; // main thread only, like all painting
constexpr std::size_t maxCachedSpecs = 256;

std::optional<Color> specColor(std::string_view spec) {
    if (spec.empty() || spec.front() == '#') return resolveColor(spec);
    if (specCache.generation != themeGeneration()) {
        specCache.colors.clear();
        specCache.generation = themeGeneration();
    }
    if (const auto it = specCache.colors.find(spec); it != specCache.colors.end()) return it->second;
    if (specCache.colors.size() >= maxCachedSpecs) specCache.colors.clear();
    const std::optional<Color> c = resolveColor(spec);
    specCache.colors.emplace(spec, c);
    return c;
}

Color colorArg(lua::State* state, int idx, Color def) {
    if (lua::type(state, idx) == lua::Type::String)
        if (auto c = specColor(lua::tostring(state, idx))) return *c;
    if (lua::istable(state, idx))
        if (auto c = Node::colorFromTable(state, idx)) return *c;
    return def;
}

ImU32 u32(Color c) { return ImGui::ColorConvertFloat4ToU32(c.vec4()); }

float num(lua::State* state, int idx, float def = 0.0f) {
    return lua::isnumber(state, idx) ? luaui::toFloat(lua::tonumber(state, idx)) : def;
}

/// The point (x, y) in dp at `idx`, `idx + 1` (lenient: what isn't a number is 0), in local pixels.
ImVec2 localPt(lua::State* state, int idx) { return {dp(num(state, idx)), dp(num(state, idx + 1))}; }

/// Raises `what` as an error of `method` ("painter:arc", "path:fill") at the line that called it.
[[noreturn]] void fail(lua::State* state, std::string_view method, std::string_view what) {
    lua::error(state, std::format("{}{}: {}", lua::where(state, 1), method, what));
}

void ready(lua::State* state) {
    if (!target) lua::error(state, lua::where(state, 1) + "painter used outside of Canvas.onPaint");
}

/// The points of the list `{x1, y1, x2, y2, ...}` at `idx`, in pixels on screen (transformed). To the largest index,
/// not the border `#t` picks: a point after a hole is kept, the pair with a hole (or a value that isn't a number) left
/// out.
std::vector<ImVec2> readPoints(lua::State* state, int idx) {
    std::vector<ImVec2> pts;
    const lua::Integer n = lua::lastIndex(state, idx);
    pts.reserve(static_cast<std::size_t>(std::max<lua::Integer>(0, n / 2)));
    for (lua::Integer i = 1; i + 1 <= n; i += 2) {
        lua::rawgeti(state, idx, i);
        lua::rawgeti(state, idx, i + 1);
        if (lua::isnumber(state, -2) && lua::isnumber(state, -1))
            pts.push_back(map({dp(num(state, -2)), dp(num(state, -1))}));
        lua::pop(state, 2);
    }
    return pts;
}

int polyline(lua::State* state) {
    ready(state);
    std::vector<ImVec2> pts;
    if (lua::istable(state, 2)) pts = readPoints(state, 2);
    const Color c = colorArg(state, 3, theme().scheme.primary);
    if (dots && pts.size() >= 2 && !collapsed()) {
        if (c.a > 0.0f && num(state, 4, 1.0f) > 0.0f) dots->polyline(pts, lua::toboolean(state, 5), u32(c));
        return 0;
    }
    if (pts.size() >= 2 && !collapsed())
        target->AddPolyline(pts.data(), static_cast<int>(pts.size()), u32(c), dp(num(state, 4, 1.0f)) * meanScale(),
                            lua::toboolean(state, 5) ? ImDrawFlags_Closed : ImDrawFlags_None);
    return 0;
}

// ---------------------------------------------------------------- checked arguments (polygons, gradients, curves)

/// The number at `idx`; raises when it isn't one (`name` says which argument).
float need(lua::State* state, int idx, std::string_view method, std::string_view name) {
    if (!lua::isnumber(state, idx))
        fail(state, method, std::format("{} must be a number, got {}", name, lua::typeName(state, idx)));
    return luaui::toFloat(lua::tonumber(state, idx));
}

/// The number at `idx`, `def` when it is nil or absent; raises when it is something else.
float optNumber(lua::State* state, int idx, float def, std::string_view method, std::string_view name) {
    return lua::isnoneornil(state, idx) ? def : need(state, idx, method, name);
}

/// The point (x, y) in dp, in pixels on screen (transformed).
ImVec2 toPixels(float x, float y) { return map({dp(x), dp(y)}); }

constexpr float degrees = std::numbers::pi_v<float> / 180.0f;

/// The color at `idx` (a color spec or an `{r, g, b, a}` table), or none.
std::optional<Color> colorAt(lua::State* state, int idx) {
    if (lua::type(state, idx) == lua::Type::String) return specColor(lua::tostring(state, idx));
    if (lua::istable(state, idx)) return Node::colorFromTable(state, idx);
    return std::nullopt;
}

/// The most stops a gradient takes.
constexpr lua::Integer maxStops = 256;

/// The gradient stops at `idx`: `{c1, c2, ...}` evenly spaced, `{{pos, c}, ...}` placed, or both mixed (a bare color
/// sits where it would evenly). Positions keep their order: one before the last is moved up to it.
std::vector<draw::GradientStop> readStops(lua::State* state, int idx, std::string_view method) {
    idx = lua::absindex(state, idx);
    if (!lua::istable(state, idx))
        fail(state, method, std::format("stops must be a list of colors, got {}", lua::typeName(state, idx)));
    const lua::Integer n = lua::lastIndex(state, idx);
    if (n < 1) fail(state, method, "stops must hold at least one color");
    if (n > maxStops) fail(state, method, std::format("at most {} stops, got {}", maxStops, n));
    std::vector<draw::GradientStop> stops;
    stops.reserve(static_cast<std::size_t>(n));
    for (lua::Integer i = 1; i <= n; ++i) {
        lua::rawgeti(state, idx, i);
        const int entry = lua::gettop(state);
        float pos = n == 1 ? 0.0f : static_cast<float>(i - 1) / static_cast<float>(n - 1);
        std::optional<Color> c;
        if (lua::istable(state, entry)) {
            const lua::Type second = lua::rawgeti(state, entry, 2);
            if (second == lua::Type::String || second == lua::Type::Table) { // {pos, color}
                lua::rawgeti(state, entry, 1);
                if (!lua::isnumber(state, -1) || !std::isfinite(lua::tonumber(state, -1)))
                    fail(state, method, std::format("stop {}: the position must be a finite number", i));
                pos = luaui::toFloat(lua::tonumber(state, -1));
                lua::pop(state);
                c = colorAt(state, -1);
            } else {
                c = Node::colorFromTable(state, entry);
            }
            lua::pop(state);
        } else {
            c = colorAt(state, entry);
        }
        if (!c) {
            const std::string problem = lua::type(state, entry) == lua::Type::String
                                            ? colorSpecProblem(lua::tostring(state, entry))
                                            : std::string{};
            fail(state, method,
                 std::format("stop {} is not a color (a color spec, an {{r, g, b, a}} table or {{pos, color}}){}{}", i,
                             problem.empty() ? "" : ": ", problem));
        }
        lua::pop(state);
        if (!stops.empty()) pos = std::max(pos, stops.back().pos);
        stops.push_back({pos, *c});
    }
    return stops;
}

/// The point `{x, y}` (dp) in field `name` of the table at `idx`, in local pixels; none when the field is nil.
std::optional<ImVec2> pointField(lua::State* state, int idx, const char* name, std::string_view method) {
    lua::rawgetfield(state, idx, name);
    std::optional<ImVec2> p;
    if (!lua::isnil(state, -1)) {
        bool ok = lua::istable(state, -1);
        float xy[2] = {0, 0};
        for (int k = 0; ok && k < 2; ++k) {
            lua::rawgeti(state, -1 - k, k + 1);
            ok = lua::isnumber(state, -1);
            if (ok) xy[k] = luaui::toFloat(lua::tonumber(state, -1));
        }
        if (!ok) fail(state, method, std::format("the gradient's {} must be {{x, y}}", name));
        lua::pop(state, 2);
        p = ImVec2{dp(xy[0]), dp(xy[1])};
    }
    lua::pop(state);
    return p;
}

/// The gradient `g`, in local pixels, on screen: under the transform. A linear one stays linear (an affine map keeps
/// parallel lines parallel): its start is mapped, and its direction is the one along which the mapped positions grow,
/// the inverse transpose of the transform's (a skew or an uneven scale turns it off the mapped from-to line). A radial
/// one is mapped by its center and, unless the transform keeps circles, warped by the inverse (its circles show as
/// ellipses); its radius stays in local pixels.
draw::Gradient screenGradient(draw::Gradient g) {
    if (g.kind == draw::Gradient::Kind::Radial) {
        g.center = map(g.center);
        if (!translateOnly()) {
            const float det = xf.det();
            g.warp = {xf.d / det, -xf.c / det, -xf.b / det, xf.a / det};
        }
        return g;
    }
    const ImVec2 v{g.to.x - g.from.x, g.to.y - g.from.y};
    g.from = map(g.from);
    const float len2 = v.x * v.x + v.y * v.y;
    if (!(len2 > 0.0f)) {
        g.to = g.from;
        return g;
    }
    // The position of q: t(q) = (M^-1 (q - from')) . v / |v|^2 = (q - from') . w, with w = M^-T v / |v|^2, so
    // to' = from' + w / |w|^2.
    const float det = xf.det();
    const ImVec2 w{(xf.d * v.x - xf.b * v.y) / det / len2, (-xf.c * v.x + xf.a * v.y) / det / len2};
    const float w2 = w.x * w.x + w.y * w.y;
    g.to = {g.from.x + w.x / w2, g.from.y + w.y / w2};
    return g;
}

/// The gradient at `idx` when it is a gradient table (`{linear = stops, from = {x, y}, to = {x, y}}` or
/// `{radial = stops, center = {x, y}, radius = r}`), on screen (screenGradient()), none otherwise. What it leaves out
/// follows the shape's bounds [lo, hi] (local pixels): from its top to its bottom, around its center to half its
/// larger side.
std::optional<draw::Gradient> gradientArg(lua::State* state, int idx, std::string_view method, ImVec2 lo, ImVec2 hi) {
    if (!lua::istable(state, idx)) return std::nullopt;
    idx = lua::absindex(state, idx);
    const bool linear = lua::rawgetfield(state, idx, "linear") != lua::Type::Nil;
    const bool radial = lua::rawgetfield(state, idx, "radial") != lua::Type::Nil;
    if (!linear && !radial) {
        lua::pop(state, 2);
        return std::nullopt;
    }
    if (linear && radial) fail(state, method, "a gradient is either linear or radial, not both");
    draw::Gradient g;
    g.stops = readStops(state, linear ? -2 : -1, method);
    lua::pop(state, 2);
    const ImVec2 middle{(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f};
    if (linear) {
        g.kind = draw::Gradient::Kind::Linear;
        g.from = pointField(state, idx, "from", method).value_or(ImVec2{middle.x, lo.y});
        g.to = pointField(state, idx, "to", method).value_or(ImVec2{middle.x, hi.y});
    } else {
        g.kind = draw::Gradient::Kind::Radial;
        g.center = pointField(state, idx, "center", method).value_or(middle);
        lua::rawgetfield(state, idx, "radius");
        g.radius = lua::isnil(state, -1) ? std::max(hi.x - lo.x, hi.y - lo.y) * 0.5f
                                         : dp(need(state, -1, method, "the gradient's radius"));
        lua::pop(state);
    }
    return screenGradient(std::move(g));
}

/// Fills each of `shapes` (pixels on screen) with the fill at `idx`: a gradient table (one gradient over all of
/// them), else a color (`primary` when it is none). A gradient's defaults follow the shapes' bounds in local pixels.
void fillShapes(lua::State* state, int idx, std::string_view method, std::span<const std::span<const ImVec2>> shapes) {
    ImVec2 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    ImVec2 hi{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    if (collapsed()) return;
    for (const auto shape : shapes)
        for (const ImVec2 q : shape) {
            const ImVec2 p = unmap(q);
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
        }
    if (lo.x > hi.x) return; // no points
    if (const std::optional<draw::Gradient> g = gradientArg(state, idx, method, lo, hi)) {
        for (const auto shape : shapes)
            draw::fillPolygon(target, shape, *g);
        return;
    }
    const Color c = colorArg(state, idx, theme().scheme.primary);
    for (const auto shape : shapes)
        draw::fillPolygon(target, shape, c);
}

/// Strokes the polyline `points` (pixels), centered on it, with anti-aliased ends. Repeated points are dropped;
/// nothing when a point isn't finite or it is out of view.
void strokePoints(std::span<const ImVec2> points, bool closed, Color c, float thickness) {
    if (c.a <= 0.0f || !(thickness > 0.0f) || points.size() < 2) return;
    static std::vector<ImVec2> pts; // main thread only, like all painting
    pts.clear();
    ImVec2 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    ImVec2 hi{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    for (const ImVec2 p : points) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return;
        if (!pts.empty() && std::fabs(pts.back().x - p.x) < 0.01f && std::fabs(pts.back().y - p.y) < 0.01f) continue;
        pts.push_back(p);
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
    }
    if (pts.size() < 2) return;
    if (dots) {
        dots->polyline(pts, closed, u32(c));
        return;
    }
    const float half = thickness * 0.5f + 1.0f;
    if (!draw::rectVisible(target, {lo.x - half, lo.y - half}, {hi.x + half, hi.y + half})) return;
    target->AddPolyline(pts.data(), static_cast<int>(pts.size()), u32(c), thickness,
                        (closed ? ImDrawFlags_Closed : ImDrawFlags_None) | ImDrawFlags_AALineEnds);
}

/// The points of a curve or an outline, reused (main thread only, like all painting).
std::vector<ImVec2> curve;

/// Appends the arc around `c` at `r` (local pixels) from `a0` to `a1` degrees, at most a full turn, on screen:
/// flattened at the size it shows at (its radius times the transform's largest scale), each point mapped, so an arc
/// under an uneven scale is an elliptical one. The transform isn't collapsed().
void appendArcDegrees(std::vector<ImVec2>& out, ImVec2 c, float r, float a0, float a1) {
    const float span = std::clamp(a1 - a0, -360.0f, 360.0f);
    if (translateOnly()) {
        draw::appendArc(out, map(c), r, a0 * degrees, (a0 + span) * degrees, tolerance());
        return;
    }
    const float k = maxScale();
    const std::size_t first = out.size();
    draw::appendArc(out, {0.0f, 0.0f}, r * k, a0 * degrees, (a0 + span) * degrees, tolerance());
    for (std::size_t i = first; i < out.size(); ++i)
        out[i] = map({c.x + out[i].x / k, c.y + out[i].y / k});
}

/// Appends the outline of the rect [a, b] (local pixels) with corners of radius `r` (at most half its shorter side),
/// clockwise on screen before the transform, on screen.
void appendRoundRect(std::vector<ImVec2>& out, ImVec2 a, ImVec2 b, float r) {
    r = std::clamp(r, 0.0f, std::min(b.x - a.x, b.y - a.y) * 0.5f);
    if (!(r > 0.0f)) {
        for (const ImVec2 p : {a, ImVec2{b.x, a.y}, b, ImVec2{a.x, b.y}})
            out.push_back(map(p));
        return;
    }
    appendArcDegrees(out, {b.x - r, a.y + r}, r, -90.0f, 0.0f);
    appendArcDegrees(out, {b.x - r, b.y - r}, r, 0.0f, 90.0f);
    appendArcDegrees(out, {a.x + r, b.y - r}, r, 90.0f, 180.0f);
    appendArcDegrees(out, {a.x + r, a.y + r}, r, 180.0f, 270.0f);
}

/// The transform keeps rects with corners of radius `r` (local pixels) rects of round corners: it is axis-aligned,
/// and scales x and y alike unless there are no corners to round.
bool keepsRoundRect(float r) {
    return axisAligned() && (!(r > 0.0f) || std::fabs(std::fabs(xf.a) - std::fabs(xf.d)) <= 1e-5f * maxScale());
}

/// The rect [a, b] (local pixels) on screen, for keepsRoundRect() transforms: its corners mapped, a mirrored axis
/// swapped back, so a rect of a negative size stays one (it draws nothing) and a mirrored one doesn't become one.
std::pair<ImVec2, ImVec2> screenRect(ImVec2 a, ImVec2 b) {
    ImVec2 sa = map(a), sb = map(b);
    if (xf.a < 0.0f) std::swap(sa.x, sb.x);
    if (xf.d < 0.0f) std::swap(sa.y, sb.y);
    return {sa, sb};
}

// All methods are called as p:method(...), so argument 1 is the painter.
int line(lua::State* state) {
    ready(state);
    const ImVec2 la = localPt(state, 2), lb = localPt(state, 4);
    const Color c = colorArg(state, 6, theme().scheme.onSurface);
    float thickness = dp(num(state, 7, 1.0f));
    if (collapsed()) return 0;
    const ImVec2 a = map(la), b = map(lb);
    if (!translateOnly()) {
        // A band along u keeps its area: |det| times its width and length, over its length on screen.
        const ImVec2 u{lb.x - la.x, lb.y - la.y};
        const ImVec2 mu = xf.linear(u);
        const float len = std::hypot(mu.x, mu.y);
        thickness *= len > 0.0f ? std::fabs(xf.det()) * std::hypot(u.x, u.y) / len : meanScale();
    }
    if (dots) { // the dots of the pixels at its ends, and those between
        if (c.a > 0.0f && thickness > 0.0f) dots->line({a.x + 0.5f, a.y + 0.5f}, {b.x + 0.5f, b.y + 0.5f}, u32(c));
        return 0;
    }
    // A line runs through the middle of the pixels at its ends: (x + 0.5, y + 0.5) for the pixel at (x, y), what
    // ImGui's AddLine did before 1.93 (it added the half pixel itself; since 1.93 its coordinates are the stroke's
    // center line). Scripts keep drawing where they did.
    if (a.y != b.y && a.x != b.x) {
        target->AddLine({a.x + 0.5f, a.y + 0.5f}, {b.x + 0.5f, b.y + 0.5f}, u32(c), thickness);
        return 0;
    }
    // Axis-aligned: a pixel-snapped band, centered on the same line, `px` whole pixels wide.
    const float px = std::max(1.0f, std::floor(thickness + 0.5f));
    const float offset = 0.5f - px * 0.5f;
    if (a.y == b.y)
        draw::hLine(target, std::min(a.x, b.x), std::max(a.x, b.x), a.y + offset, c, px);
    else
        draw::vLine(target, a.x + offset, std::min(a.y, b.y), std::max(a.y, b.y), c, px);
    return 0;
}

int rect(lua::State* state) {
    ready(state);
    const ImVec2 la = localPt(state, 2);
    const ImVec2 lb{la.x + dp(num(state, 4)), la.y + dp(num(state, 5))};
    const Color c = colorArg(state, 6, theme().scheme.primary);
    const float r = dp(num(state, 7));
    const bool outline = lua::toboolean(state, 8);
    const float thickness = dp(num(state, 9, 1.0f));
    if (collapsed()) return 0;
    if (dots && outline) { // the dots of its outermost pixels
        if (!(lb.x > la.x) || !(lb.y > la.y) || c.a <= 0.0f || !(thickness > 0.0f)) return 0;
        curve.clear();
        appendRoundRect(curve, {la.x + 0.5f, la.y + 0.5f}, {lb.x - 0.5f, lb.y - 0.5f}, r - 0.5f);
        dots->polyline(curve, true, u32(c));
        return 0;
    }
    if (keepsRoundRect(r)) {
        // Still a rect on screen: the Material helpers draw it, snapped to whole pixels.
        const auto [a, b] = screenRect(la, lb);
        if (outline)
            draw::strokeRoundRect(target, a, b, r * std::fabs(xf.a), c, thickness * meanScale());
        else
            draw::fillRoundRect(target, a, b, r * std::fabs(xf.a), c);
        return 0;
    }
    // Turned or skewed: its outline as a polygon. A stroke lies inside the rect, as strokeRoundRect()'s does.
    if (!(lb.x > la.x) || !(lb.y > la.y)) return 0;
    curve.clear();
    const float inset = thickness * 0.5f;
    if (outline && lb.x - la.x > thickness && lb.y - la.y > thickness) {
        appendRoundRect(curve, {la.x + inset, la.y + inset}, {lb.x - inset, lb.y - inset}, r - inset);
        strokePoints(curve, true, c, thickness * meanScale());
        return 0;
    }
    appendRoundRect(curve, la, lb, r);
    draw::fillPolygon(target, curve, c);
    return 0;
}

int circle(lua::State* state) {
    ready(state);
    const ImVec2 lc = localPt(state, 2);
    const float r = dp(num(state, 4));
    const Color col = colorArg(state, 5, theme().scheme.primary);
    const bool outline = lua::toboolean(state, 6);
    const float thickness = dp(num(state, 7, 1.0f));
    if (collapsed()) return 0;
    if (dots && outline) { // through the middle of its outermost pixels
        if (!(r > 0.0f) || col.a <= 0.0f || !(thickness > 0.0f)) return 0;
        curve.clear();
        appendArcDegrees(curve, lc, std::max(0.0f, r - 0.5f), 0.0f, 360.0f);
        curve.pop_back(); // the full turn's last point is its first
        dots->polyline(curve, true, u32(col));
        return 0;
    }
    if (conformal()) { // still a circle
        const float s = meanScale();
        if (outline)
            draw::strokeCircle(target, map(lc), r * s, col, thickness * s);
        else
            draw::fillCircle(target, map(lc), r * s, col);
        return 0;
    }
    // An ellipse: its outline as a polygon; a stroke inside it, as strokeCircle()'s.
    if (!(r > 0.0f)) return 0;
    curve.clear();
    if (outline && r > thickness) {
        appendArcDegrees(curve, lc, r - thickness * 0.5f, 0.0f, 360.0f);
        curve.pop_back(); // the full turn's last point is its first
        strokePoints(curve, true, col, thickness * meanScale());
        return 0;
    }
    appendArcDegrees(curve, lc, r, 0.0f, 360.0f);
    draw::fillPolygon(target, curve, col);
    return 0;
}

int text(lua::State* state) {
    ready(state);
    const ImVec2 lp = localPt(state, 2);
    // Checked like textSize: a non-string has no text, and AddText would take a null range as a C string.
    if (!lua::isstring(state, 4)) lua::error(state, lua::where(state, 1) + "painter:text expects a string");
    std::string_view s = lua::tostring(state, 4);
    Color c = colorArg(state, 5, theme().scheme.onSurface);
    TextStyle st = TextStyle::BodyMedium;
    if (!lua::isnoneornil(state, 6)) {
        if (!LuaConvert<TextStyle>::check(state, 6))
            fail(state, "painter:text", "style: " + LuaConvert<TextStyle>::mismatch(state, 6));
        st = LuaConvert<TextStyle>::get(state, 6);
    }
    const FontFaceScope face{lua::type(state, 7) == lua::Type::String ? lua::tostring(state, 7) : ""};
    if (collapsed() || s.empty()) return 0;
    ImFont* f = font(st);
    const float base = fontPixels(st);
    const ImVec2 p = map(lp);
    const int glyphsFrom = target->VtxBuffer.Size;
    const auto keepText = [&] {
        if (dots) dots->keepTextOf(*target, glyphsFrom);
    };
    if (translateOnly()) {
        text::addText(target, f, base, p, u32(c), s);
        keepText();
        return 0;
    }
    // Rasterized at the size it shows at (ImGui bakes glyphs at any size), so a scaled text is as crisp as a style
    // of that size: whole pixels (a zoom animating the scale bakes a size per pixel, not one per frame), at most
    // ImGui's largest; past it, the glyphs are stretched.
    const bool upright = uniformUpright();
    const float px = std::clamp(std::round(base * (upright ? xf.a : maxScale())), 1.0f, maxTextPixels);
    if (upright) {
        text::addText(target, f, px, p, u32(c), s);
        keepText();
        return 0;
    }
    // Turned, mirrored or stretched: drawn upright at `px`, then its vertices mapped around its top-left corner. ImGui
    // culls the lines of text it draws by the clip rect; this text is culled by its mapped box instead, and drawn
    // with none.
    if ((u32(c) >> 24) == 0) return 0; // as AddText: nothing to see
    const std::array<float, 4> m = linearOver(px / base);
    const ImVec2 size = text::textExtent(f, px, s);
    ImVec2 lo{p}, hi{p};
    for (const ImVec2 corner : {ImVec2{size.x, 0.0f}, ImVec2{0.0f, size.y}, size}) {
        const ImVec2 q{p.x + m[0] * corner.x + m[2] * corner.y, p.y + m[1] * corner.x + m[3] * corner.y};
        lo = {std::min(lo.x, q.x), std::min(lo.y, q.y)};
        hi = {std::max(hi.x, q.x), std::max(hi.y, q.y)};
    }
    if (!draw::rectVisible(target, lo, hi)) return 0;
    const int from = target->VtxBuffer.Size;
    if (text::shaper() && text::shaper()->takes(f, s)) {
        text::addText(target, f, px, p, u32(c), s); // the shaper culls nothing
    } else {
        constexpr float far = 1e30f;
        f->RenderText(target, px, p, u32(c), ImVec4{-far, -far, far, far}, s.data(), s.data() + s.size());
    }
    mapVertices(from, p, m);
    keepText();
    return 0;
}

/// p:icon(cx, cy, name, size = 24, color) — centered at (cx, cy). draw::drawIcon: nothing below a pixel, at most
/// draw::maxIconPixels. Under a transform, drawn at the size it shows at, then turned or stretched like text.
int icon(lua::State* state) {
    ready(state);
    const ImVec2 lc = localPt(state, 2);
    // An app's name: through the theme's `icons` map.
    const std::string_view name = appIcon(lua::type(state, 4) == lua::Type::String ? lua::tostring(state, 4) : "");
    const float size = num(state, 5, 24.0f);
    const Color col = colorArg(state, 6, theme().scheme.onSurfaceVariant);
    if (collapsed()) return 0;
    const ImVec2 c = map(lc);
    const int glyphsFrom = target->VtxBuffer.Size;
    if (translateOnly()) {
        draw::drawIcon(target, name, c, size, col);
        if (dots) dots->keepTextOf(*target, glyphsFrom);
        return 0;
    }
    const bool upright = uniformUpright();
    const float k = upright ? xf.a : maxScale();
    const int from = target->VtxBuffer.Size;
    draw::drawIcon(target, name, c, size * k, col);
    const float base = dp(size), px = std::min(dp(size * k), draw::maxIconPixels);
    if (!upright && base > 0.0f && px > 0.0f) mapVertices(from, c, linearOver(px / base));
    if (dots) dots->keepTextOf(*target, glyphsFrom);
    return 0;
}

/// p:polygon(points, fill)
int polygon(lua::State* state) {
    ready(state);
    if (!lua::istable(state, 2))
        fail(state, "painter:polygon",
             std::format("points must be a list {{x1, y1, x2, y2, ...}}, got {}", lua::typeName(state, 2)));
    const std::vector<ImVec2> pts = readPoints(state, 2);
    if (pts.size() < 3) return 0;
    const std::span<const ImVec2> shape{pts};
    fillShapes(state, 3, "painter:polygon", {&shape, 1});
    return 0;
}

/// p:gradientRect(x, y, w, h, stops, opts)
int gradientRect(lua::State* state) {
    constexpr std::string_view m = "painter:gradientRect";
    ready(state);
    const float x = need(state, 2, m, "x"), y = need(state, 3, m, "y");
    const float w = need(state, 4, m, "w"), h = need(state, 5, m, "h");
    draw::Gradient g;
    g.stops = readStops(state, 6, m);
    float angle = 90.0f, rounding = 0.0f;
    if (!lua::isnoneornil(state, 7)) {
        if (!lua::istable(state, 7))
            fail(state, m, std::format("opts must be a table, got {}", lua::typeName(state, 7)));
        if (lua::rawgetfield(state, 7, "direction") != lua::Type::Nil) {
            const std::string_view d = lua::type(state, -1) == lua::Type::String ? lua::tostring(state, -1) : "";
            if (d == "horizontal")
                angle = 0.0f;
            else if (d != "vertical")
                fail(state, m, "opts.direction must be \"vertical\" or \"horizontal\"");
        }
        lua::pop(state);
        lua::rawgetfield(state, 7, "angle");
        angle = optNumber(state, -1, angle, m, "opts.angle");
        lua::rawgetfield(state, 7, "rounding");
        rounding = optNumber(state, -1, rounding, m, "opts.rounding");
        lua::pop(state, 2);
    }
    const ImVec2 a{dp(x), dp(y)}, b{dp(x + w), dp(y + h)}; // local pixels
    // The gradient runs along `angle` through the rect's center, as long as the rect is across that direction: the
    // corners it reaches first and last are at its stops 0 and 1 (CSS's linear-gradient, angles as the painter's).
    // Under a transform, it turns and stretches with the rect.
    const ImVec2 dir{std::cos(angle * degrees), std::sin(angle * degrees)};
    const float half = (std::fabs((b.x - a.x) * dir.x) + std::fabs((b.y - a.y) * dir.y)) * 0.5f;
    const ImVec2 middle{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
    g.from = {middle.x - dir.x * half, middle.y - dir.y * half};
    g.to = {middle.x + dir.x * half, middle.y + dir.y * half};
    if (collapsed()) return 0;
    const draw::Gradient sg = screenGradient(std::move(g));
    const float r = dp(rounding);
    if (keepsRoundRect(r)) {
        const auto [sa, sb] = screenRect(a, b);
        draw::fillGradientRect(target, sa, sb, r * std::fabs(xf.a), sg);
        return 0;
    }
    if (!(b.x > a.x) || !(b.y > a.y)) return 0;
    curve.clear();
    appendRoundRect(curve, a, b, r);
    draw::fillPolygon(target, curve, sg);
    return 0;
}

/// p:radialGradient(cx, cy, r, stops)
int radialGradient(lua::State* state) {
    constexpr std::string_view m = "painter:radialGradient";
    ready(state);
    draw::Gradient g;
    g.kind = draw::Gradient::Kind::Radial;
    const ImVec2 c{dp(need(state, 2, m, "cx")), dp(need(state, 3, m, "cy"))}; // local pixels
    const float r = dp(need(state, 4, m, "r"));
    g.stops = readStops(state, 5, m);
    if (collapsed()) return 0;
    g.center = map(c);
    if (conformal()) { // still a disc
        g.radius = r * meanScale();
        draw::fillRadialGradient(target, g);
        return 0;
    }
    // An ellipse: the disc drawn at the transform's largest scale (it covers the ellipse, so culling it culls only
    // what is out of view), its vertices then squeezed around its center: its rings become the ellipse's.
    const float k = maxScale();
    g.radius = r * k;
    const int from = target->VtxBuffer.Size;
    draw::fillRadialGradient(target, g);
    mapVertices(from, g.center, linearOver(k));
    return 0;
}

/// p:arc(cx, cy, r, a0, a1, color, thickness)
int arc(lua::State* state) {
    constexpr std::string_view m = "painter:arc";
    ready(state);
    const ImVec2 lc{dp(need(state, 2, m, "cx")), dp(need(state, 3, m, "cy"))};
    const float r = dp(need(state, 4, m, "r"));
    const float a0 = need(state, 5, m, "a0"), a1 = need(state, 6, m, "a1");
    const Color col = colorArg(state, 7, theme().scheme.primary);
    const float thickness = dp(optNumber(state, 8, 1.0f, m, "thickness")) * meanScale();
    if (!(r > 0.0f) || a0 == a1 || collapsed()) return 0;
    const ImVec2 c = map(lc);
    const float reach = r * maxScale() + thickness * 0.5f + 1.0f;
    if (!draw::rectVisible(target, {c.x - reach, c.y - reach}, {c.x + reach, c.y + reach})) return 0;
    curve.clear();
    appendArcDegrees(curve, lc, r, a0, a1);
    strokePoints(curve, false, col, thickness);
    return 0;
}

/// p:bezier(x1, y1, cx1, cy1, cx2, cy2, x2, y2, color, thickness)
int bezier(lua::State* state) {
    constexpr std::string_view m = "painter:bezier";
    ready(state);
    const ImVec2 p0 = toPixels(need(state, 2, m, "x1"), need(state, 3, m, "y1"));
    const ImVec2 c0 = toPixels(need(state, 4, m, "cx1"), need(state, 5, m, "cy1"));
    const ImVec2 c1 = toPixels(need(state, 6, m, "cx2"), need(state, 7, m, "cy2"));
    const ImVec2 p1 = toPixels(need(state, 8, m, "x2"), need(state, 9, m, "y2"));
    const Color col = colorArg(state, 10, theme().scheme.primary);
    const float thickness = dp(optNumber(state, 11, 1.0f, m, "thickness")) * meanScale();
    if (collapsed()) return 0;
    // The curve lies inside its control points' hull.
    const float reach = thickness * 0.5f + 1.0f;
    const ImVec2 lo{std::min({p0.x, c0.x, c1.x, p1.x}) - reach, std::min({p0.y, c0.y, c1.y, p1.y}) - reach};
    const ImVec2 hi{std::max({p0.x, c0.x, c1.x, p1.x}) + reach, std::max({p0.y, c0.y, c1.y, p1.y}) + reach};
    if (!draw::rectVisible(target, lo, hi)) return 0;
    curve.assign(1, p0);
    draw::appendCubic(curve, p0, c0, c1, p1, tolerance());
    strokePoints(curve, false, col, thickness);
    return 0;
}

/// p:quadBezier(x1, y1, cx, cy, x2, y2, color, thickness)
int quadBezier(lua::State* state) {
    constexpr std::string_view m = "painter:quadBezier";
    ready(state);
    const ImVec2 p0 = toPixels(need(state, 2, m, "x1"), need(state, 3, m, "y1"));
    const ImVec2 c = toPixels(need(state, 4, m, "cx"), need(state, 5, m, "cy"));
    const ImVec2 p1 = toPixels(need(state, 6, m, "x2"), need(state, 7, m, "y2"));
    const Color col = colorArg(state, 8, theme().scheme.primary);
    const float thickness = dp(optNumber(state, 9, 1.0f, m, "thickness")) * meanScale();
    if (collapsed()) return 0;
    const float reach = thickness * 0.5f + 1.0f;
    const ImVec2 lo{std::min({p0.x, c.x, p1.x}) - reach, std::min({p0.y, c.y, p1.y}) - reach};
    const ImVec2 hi{std::max({p0.x, c.x, p1.x}) + reach, std::max({p0.y, c.y, p1.y}) + reach};
    if (!draw::rectVisible(target, lo, hi)) return 0;
    curve.assign(1, p0);
    draw::appendQuadratic(curve, p0, c, p1, tolerance());
    strokePoints(curve, false, col, thickness);
    return 0;
}

// ---------------------------------------------------------------- paths

/// A path's commands, in dp from the canvas's top-left corner: flattened when it is filled or stroked, at the scale
/// then (a path can be kept and drawn again on later frames).
struct PathData {
    enum class Op : std::uint8_t { Move, Line, Quad, Cubic, Arc, Close };
    struct Command {
        Op op;
        std::array<float, 6> v; ///< Move, Line: x, y; Quad: cx, cy, x, y; Cubic: c1, c2, end; Arc: cx, cy, r, a0, a1
    };
    std::vector<Command> commands;
};

/// The most commands a path takes, and the most points it flattens to: its memory is outside Lua's allocator.
constexpr std::size_t maxPathCommands = 65536;
constexpr std::size_t maxPathPoints = std::size_t{1} << 20;

/// Registry key of the paths' metatable.
constexpr const char* pathMetaKey = "imlui.painter.path";

// A path's userdata holds this tag's address in its first bytes, then its PathData. It is recognized by its size and
// tag, like the registry's boxes, not by its metatable: a script can reach the metatable's __gc (debug.getmetatable)
// and call it on anything, but no Lua code can write this address into a userdata's bytes.
constexpr char pathTag = 0;
constexpr std::size_t pathOffset = std::max(sizeof(const void*), alignof(PathData));
constexpr std::size_t pathSize = pathOffset + sizeof(PathData);
static_assert(alignof(PathData) <= 8); // Lua aligns a userdata's memory for LUAI_MAXALIGN: 8 bytes

PathData* pathAt(lua::State* state, int idx) {
    if (lua::type(state, idx) != lua::Type::UserData || lua::rawlen(state, idx) != static_cast<lua::Integer>(pathSize))
        return nullptr;
    auto* p = static_cast<std::byte*>(lua::touserdata(state, idx));
    const void* address = nullptr;
    std::memcpy(&address, p, sizeof address); // a foreign userdata of this size holds anything: read it as bytes
    return address == &pathTag ? std::launder(static_cast<PathData*>(static_cast<void*>(p + pathOffset))) : nullptr;
}

/// __gc: destroys the commands and clears the tag, so the userdata is no path any more: a second call (a script may
/// call the __gc itself) and the methods find none. Nothing is constructed in its place: an empty vector of the debug
/// STL allocates (its iterators' proxy), which Lua, freeing the userdata, wouldn't destroy.
int pathGc(lua::State* state) {
    if (PathData* path = pathAt(state, 1)) {
        std::destroy_at(path);
        const void* none = nullptr;
        std::memcpy(lua::touserdata(state, 1), &none, sizeof none);
    }
    return 0;
}

/// p:path() — a new empty path.
int newPath(lua::State* state) {
    ready(state);
    auto* p = static_cast<std::byte*>(lua::newuserdata(state, pathSize));
    const void* address = &pathTag;
    std::memcpy(p, &address, sizeof address);
    std::construct_at(static_cast<PathData*>(static_cast<void*>(p + pathOffset)));
    lua::getfield(state, lua::registryIndex, pathMetaKey);
    lua::setmetatable(state, -2);
    return 1;
}

PathData& self(lua::State* state, std::string_view method) {
    PathData* path = pathAt(state, 1);
    if (!path)
        fail(state, method,
             std::format("call it on a path (path:{}), got {}", method.substr(method.find(':') + 1),
                         lua::typeName(state, 1)));
    return *path;
}

/// Adds a command with `count` numbers read from argument 2 on (`names` for the errors); returns the path.
int addCommand(lua::State* state, std::string_view method, PathData::Op op,
               std::initializer_list<std::string_view> names) {
    PathData& path = self(state, method);
    PathData::Command c{op, {}};
    int i = 0;
    for (const std::string_view name : names) {
        c.v[static_cast<std::size_t>(i)] = need(state, 2 + i, method, name);
        ++i;
    }
    if (path.commands.size() >= maxPathCommands)
        fail(state, method, std::format("a path holds at most {} commands", maxPathCommands));
    path.commands.push_back(c);
    lua::settop(state, 1);
    return 1;
}

int pathMoveTo(lua::State* state) { return addCommand(state, "path:moveTo", PathData::Op::Move, {"x", "y"}); }
int pathLineTo(lua::State* state) { return addCommand(state, "path:lineTo", PathData::Op::Line, {"x", "y"}); }
int pathQuadTo(lua::State* state) {
    return addCommand(state, "path:quadTo", PathData::Op::Quad, {"cx", "cy", "x", "y"});
}
int pathCubicTo(lua::State* state) {
    return addCommand(state, "path:cubicTo", PathData::Op::Cubic, {"c1x", "c1y", "c2x", "c2y", "x", "y"});
}
int pathArcTo(lua::State* state) {
    return addCommand(state, "path:arcTo", PathData::Op::Arc, {"cx", "cy", "r", "a0", "a1"});
}
int pathClose(lua::State* state) { return addCommand(state, "path:close", PathData::Op::Close, {}); }

/// A path flattened to pixels: its subpaths' points, one after another.
struct Flattened {
    struct Subpath {
        std::size_t begin, end;
        bool closed;
    };
    std::vector<ImVec2> points;
    std::vector<Subpath> subpaths;
};

/// Flattens `path` at the current scale, under the transform (not collapsed()), as a canvas 2D context builds a path: a
/// moveTo starts a subpath; a lineTo, quadTo or cubicTo with no subpath starts one at the current point (after close(),
/// the closed subpath's start; at first, its own first point); an arc is joined to the current point by a line.
Flattened flatten(const PathData& path) {
    Flattened f;
    bool open = false, hasCurrent = false;
    ImVec2 start{}, current{};
    const auto finish = [&](bool closed) {
        if (!open) return;
        f.subpaths.back().end = f.points.size();
        f.subpaths.back().closed = closed;
        open = false;
    };
    const auto begin = [&](ImVec2 p) {
        finish(false);
        f.subpaths.push_back({f.points.size(), f.points.size(), false});
        f.points.push_back(p);
        open = true;
        start = current = p;
        hasCurrent = true;
    };
    const auto ensure = [&](ImVec2 first) {
        if (!open) begin(hasCurrent ? current : first);
    };
    for (const PathData::Command& c : path.commands) {
        if (f.points.size() >= maxPathPoints) break;
        const auto& v = c.v;
        switch (c.op) {
        case PathData::Op::Move: begin(toPixels(v[0], v[1])); break;
        case PathData::Op::Line: {
            const ImVec2 p = toPixels(v[0], v[1]);
            ensure(p);
            f.points.push_back(p);
            current = p;
            break;
        }
        case PathData::Op::Quad: {
            const ImVec2 cp = toPixels(v[0], v[1]), p = toPixels(v[2], v[3]);
            ensure(cp);
            draw::appendQuadratic(f.points, current, cp, p, tolerance());
            current = p;
            break;
        }
        case PathData::Op::Cubic: {
            const ImVec2 c0 = toPixels(v[0], v[1]), c1 = toPixels(v[2], v[3]), p = toPixels(v[4], v[5]);
            ensure(c0);
            draw::appendCubic(f.points, current, c0, c1, p, tolerance());
            current = p;
            break;
        }
        case PathData::Op::Arc: {
            const ImVec2 center{dp(v[0]), dp(v[1])}; // local pixels
            const float r = std::max(0.0f, dp(v[2]));
            const float a0 = v[3] * degrees;
            const ImVec2 first = map({center.x + std::cos(a0) * r, center.y + std::sin(a0) * r});
            ensure(first); // joined to the current point by the arc's first point
            appendArcDegrees(f.points, center, r, v[3], v[4]);
            current = f.points.back();
            break;
        }
        case PathData::Op::Close:
            if (open) {
                finish(true);
                current = start;
            }
            break;
        }
    }
    finish(false);
    return f;
}

/// path:fill(fill)
int pathFill(lua::State* state) {
    constexpr std::string_view m = "path:fill";
    const PathData& path = self(state, m);
    ready(state);
    if (collapsed()) return 0;
    const Flattened f = flatten(path);
    std::vector<std::span<const ImVec2>> shapes;
    for (const Flattened::Subpath& s : f.subpaths)
        if (s.end - s.begin >= 3) shapes.emplace_back(f.points.data() + s.begin, s.end - s.begin);
    if (!shapes.empty()) fillShapes(state, 2, m, shapes);
    return 0;
}

/// path:stroke(color, thickness)
int pathStroke(lua::State* state) {
    constexpr std::string_view m = "path:stroke";
    const PathData& path = self(state, m);
    ready(state);
    const Color col = colorArg(state, 2, theme().scheme.primary);
    const float thickness = dp(optNumber(state, 3, 1.0f, m, "thickness")) * meanScale();
    if (collapsed()) return 0;
    const Flattened f = flatten(path);
    for (const Flattened::Subpath& s : f.subpaths)
        strokePoints(std::span{f.points}.subspan(s.begin, s.end - s.begin), s.closed, col, thickness);
    return 0;
}

// ---------------------------------------------------------------- transforms

/// The number at `idx`, finite; raises when it is something else.
float needFinite(lua::State* state, int idx, std::string_view method, std::string_view name) {
    const float v = need(state, idx, method, name);
    if (!std::isfinite(lua::tonumber(state, idx)) || !std::isfinite(v))
        fail(state, method, std::format("{} must be a finite number", name));
    return v;
}

Affine translation(float x, float y) { return {1.0f, 0.0f, 0.0f, 1.0f, x, y}; }

/// p:save() — keeps the transform, for p:restore().
int save(lua::State* state) {
    ready(state);
    if (saves.size() >= maxSaves)
        fail(state, "painter:save",
             std::format("at most {} saved transforms at once (a save() without its restore()?)", maxSaves));
    saves.push_back(xf);
    return 0;
}

/// p:restore() — the transform of the last p:save() not restored yet.
int restore(lua::State* state) {
    ready(state);
    if (saves.empty()) fail(state, "painter:restore", "no save() to restore");
    xf = saves.back();
    saves.pop_back();
    return 0;
}

/// p:translate(x, y)
int translate(lua::State* state) {
    constexpr std::string_view m = "painter:translate";
    ready(state);
    const float x = needFinite(state, 2, m, "x"), y = needFinite(state, 3, m, "y");
    xf = xf.then(translation(dp(x), dp(y)));
    return 0;
}

/// p:rotate(angle, cx, cy) — degrees, clockwise on screen; around (cx, cy) when given, else the origin.
int rotate(lua::State* state) {
    constexpr std::string_view m = "painter:rotate";
    ready(state);
    const float angle = needFinite(state, 2, m, "angle");
    const bool around = !lua::isnoneornil(state, 3) || !lua::isnoneornil(state, 4);
    const float cx = around ? needFinite(state, 3, m, "cx") : 0.0f;
    const float cy = around ? needFinite(state, 4, m, "cy") : 0.0f;
    // Quarter turns exactly: a rect turned by 90 degrees stays a pixel-snapped rect.
    float cs = 0.0f, sn = 0.0f;
    const float turn = std::fmod(angle, 360.0f);
    if (std::fmod(turn, 90.0f) == 0.0f) {
        const int q = (static_cast<int>(turn / 90.0f) % 4 + 4) % 4;
        cs = q == 0 ? 1.0f : q == 2 ? -1.0f : 0.0f;
        sn = q == 1 ? 1.0f : q == 3 ? -1.0f : 0.0f;
    } else {
        cs = std::cos(angle * degrees);
        sn = std::sin(angle * degrees);
    }
    const Affine r{cs, sn, -sn, cs, 0.0f, 0.0f};
    xf = around ? xf.then(translation(dp(cx), dp(cy))).then(r).then(translation(-dp(cx), -dp(cy))) : xf.then(r);
    return 0;
}

/// p:scale(sx, sy = sx)
int scale(lua::State* state) {
    constexpr std::string_view m = "painter:scale";
    ready(state);
    const float sx = needFinite(state, 2, m, "sx");
    const float sy = lua::isnoneornil(state, 3) ? sx : needFinite(state, 3, m, "sy");
    xf = xf.then({sx, 0.0f, 0.0f, sy, 0.0f, 0.0f});
    return 0;
}

/// p:toLocal(x, y) -> x, y: the canvas point (x, y) (dp, as p.mouseX and a pointer event's) in the current
/// transform's coordinates, for hit tests; nothing under a transform that collapses the plane.
int toLocal(lua::State* state) {
    constexpr std::string_view m = "painter:toLocal";
    ready(state);
    const float x = need(state, 2, m, "x"), y = need(state, 3, m, "y");
    if (collapsed()) return 0;
    const ImVec2 l = unmap({paintOrigin.x + dp(x), paintOrigin.y + dp(y)});
    const float s = dpiScale();
    lua::pushnumber(state, static_cast<double>(l.x / s));
    lua::pushnumber(state, static_cast<double>(l.y / s));
    return 2;
}

/// p:toCanvas(x, y) -> x, y: the point (x, y) of the current transform's coordinates on the canvas (dp).
int toCanvas(lua::State* state) {
    constexpr std::string_view m = "painter:toCanvas";
    ready(state);
    const ImVec2 q = toPixels(need(state, 2, m, "x"), need(state, 3, m, "y"));
    const float s = dpiScale();
    lua::pushnumber(state, static_cast<double>((q.x - paintOrigin.x) / s));
    lua::pushnumber(state, static_cast<double>((q.y - paintOrigin.y) / s));
    return 2;
}

struct PainterFn {
    const char* name;
    lua::CFunction fn;
};

constexpr PainterFn painterFns[] = {
    {"line", &line},
    {"rect", &rect},
    {"circle", &circle},
    {"text", &text},
    {"icon", &icon},
    {"polyline", &polyline},
    {"polygon", &polygon},
    {"gradientRect", &gradientRect},
    {"radialGradient", &radialGradient},
    {"arc", &arc},
    {"bezier", &bezier},
    {"quadBezier", &quadBezier},
    {"path", &newPath},
    {"save", &save},
    {"restore", &restore},
    {"translate", &translate},
    {"rotate", &rotate},
    {"scale", &scale},
    {"toLocal", &toLocal},
    {"toCanvas", &toCanvas},
};

/// A path's methods; the fault hook and the C++ exception's error name them "path.fill".
constexpr PainterFn pathFns[] = {
    {"path.moveTo", &pathMoveTo},   {"path.lineTo", &pathLineTo}, {"path.quadTo", &pathQuadTo},
    {"path.cubicTo", &pathCubicTo}, {"path.arcTo", &pathArcTo},   {"path.close", &pathClose},
    {"path.fill", &pathFill},       {"path.stroke", &pathStroke},
};

/// Runs `f` with a C++ exception turned into a Lua error that names the method ("imlui.painter.polyline: what"); a
/// Lua error passes through.
int callGuarded(lua::State* state, const PainterFn& f) {
    return catchCxx(
        state,
        [&] {
            if (painterFault) painterFault(f.name);
            return f.fn(state);
        },
        "imlui.painter.", f.name);
}

/// Upvalue 1: the index of the method in painterFns.
int callPainter(lua::State* state) {
    return callGuarded(state, painterFns[static_cast<std::size_t>(lua::tointeger(state, lua::upvalueindex(1)))]);
}

/// Upvalue 1: the index of the method in pathFns.
int callPath(lua::State* state) {
    return callGuarded(state, pathFns[static_cast<std::size_t>(lua::tointeger(state, lua::upvalueindex(1)))]);
}

} // namespace

void registerPainter(lua::State* state) {
    lua::createtable(state, 0, 2);                                       // metatable
    lua::createtable(state, 0, static_cast<int>(std::size(painterFns))); // methods
    for (std::size_t i = 0; i < std::size(painterFns); ++i) {
        lua::pushinteger(state, static_cast<lua::Integer>(i));
        lua::pushcclosure(state, &callPainter, 1);
        lua::setfield(state, -2, painterFns[i].name);
    }
    lua::setfield(state, -2, "__index");
    lua::setfield(state, lua::registryIndex, "imlui.painter");

    // The paths' metatable: their methods, the __gc that frees their commands, a name for tostring and errors, and
    // __metatable to hide it from getmetatable.
    lua::createtable(state, 0, 4);
    lua::createtable(state, 0, static_cast<int>(std::size(pathFns)));
    for (std::size_t i = 0; i < std::size(pathFns); ++i) {
        lua::pushinteger(state, static_cast<lua::Integer>(i));
        lua::pushcclosure(state, &callPath, 1);
        const std::string_view name = std::string_view{pathFns[i].name}.substr(5); // after "path."
        lua::setfield(state, -2, std::string{name}.c_str());
    }
    lua::setfield(state, -2, "__index");
    lua::pushcfunction(state, &pathGc);
    lua::setfield(state, -2, "__gc");
    lua::pushstring(state, "CanvasPath");
    lua::setfield(state, -2, "__name");
    lua::pushboolean(state, false);
    lua::setfield(state, -2, "__metatable");
    lua::setfield(state, lua::registryIndex, pathMetaKey);
}

void beginPaint(ImDrawList* drawList, ImVec2 origin, draw::DotGrid* grid) {
    target = drawList;
    paintOrigin = origin;
    dots = grid;
    // The cells count from the display's corner, as the cell renderer counts them.
    if (dots) dots->begin(ImGui::GetMainViewport()->Pos, drawList->GetClipRectMin(), drawList->GetClipRectMax());
    xf = {};
    saves.clear();
}

void endPaint(bool finished) {
    if (finished && !saves.empty())
        reportError(std::format("Canvas.onPaint: {} painter:save() without its restore() (the transform is reset after "
                                "each onPaint)",
                                saves.size()));
    if (dots && target) dots->emit(target, font(TextStyle::BodyMedium), fontPixels(TextStyle::BodyMedium));
    dots = nullptr;
    target = nullptr;
    xf = {};
    saves.clear();
}

void setPainterFaultForTesting(std::function<void(std::string_view)> fault) { painterFault = std::move(fault); }

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredSpecs =
    diag::registerCache("painter.colorSpecs", diag::Bound::cap(maxCachedSpecs),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = specCache.colors.size()}; });

} // namespace

} // namespace imlui::luaui
