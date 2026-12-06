// The painter object handed to Canvas.onPaint: immediate drawing into the
// canvas' ImGui draw list, in dp relative to the canvas origin. Lines, rects and
// circles use the Material shape helpers (imlui.widgets.common): true radii, smooth
// arcs and pixel-snapped strokes. Polygons, gradients, curves and paths use
// imlui.widgets.gradient and imlui.widgets.curves, flattened in pixels.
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
import imlui.widgets.curves;
import imlui.widgets.gradient;
import imlui.diag.cache_registry;

export namespace imlui::luaui {

/// Registers the painter metatable (registry "imlui.painter"). Call once per state.
void registerPainter(lua::State* state);

/// Directs painter calls to `drawList`, with (0, 0) at `origin`, until endPaint().
void beginPaint(ImDrawList* drawList, ImVec2 origin);
void endPaint();

/// For tests: `fault` runs with a method's name ("rect") inside the guard that turns a C++ exception into a Lua error,
/// before each painter method, so a test can throw there (no painter method throws on demand). Empty by default.
void setPainterFaultForTesting(std::function<void(std::string_view method)> fault);

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

ImDrawList* target = nullptr;
ImVec2 paintOrigin{};
std::function<void(std::string_view)> painterFault; ///< setPainterFaultForTesting()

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

ImVec2 pt(lua::State* state, int idx) {
    return {paintOrigin.x + dp(num(state, idx)), paintOrigin.y + dp(num(state, idx + 1))};
}

/// Raises `what` as an error of `method` ("painter:arc", "path:fill") at the line that called it.
[[noreturn]] void fail(lua::State* state, std::string_view method, std::string_view what) {
    lua::error(state, std::format("{}{}: {}", lua::where(state, 1), method, what));
}

void ready(lua::State* state) {
    if (!target) lua::error(state, lua::where(state, 1) + "painter used outside of Canvas.onPaint");
}

// All methods are called as p:method(...), so argument 1 is the painter.
int line(lua::State* state) {
    ready(state);
    const ImVec2 a = pt(state, 2), b = pt(state, 4);
    const Color c = colorArg(state, 6, theme().scheme.onSurface);
    const float thickness = dp(num(state, 7, 1.0f));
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
        md::hLine(target, std::min(a.x, b.x), std::max(a.x, b.x), a.y + offset, c, px);
    else
        md::vLine(target, a.x + offset, std::min(a.y, b.y), std::max(a.y, b.y), c, px);
    return 0;
}

int rect(lua::State* state) {
    ready(state);
    const ImVec2 a = pt(state, 2);
    const ImVec2 b{a.x + dp(num(state, 4)), a.y + dp(num(state, 5))};
    const Color c = colorArg(state, 6, theme().scheme.primary);
    const float r = dp(num(state, 7));
    if (lua::toboolean(state, 8))
        md::strokeRoundRect(target, a, b, r, c, dp(num(state, 9, 1.0f)));
    else
        md::fillRoundRect(target, a, b, r, c);
    return 0;
}

int circle(lua::State* state) {
    ready(state);
    const ImVec2 c = pt(state, 2);
    const float r = dp(num(state, 4));
    const Color col = colorArg(state, 5, theme().scheme.primary);
    if (lua::toboolean(state, 6))
        md::strokeCircle(target, c, r, col, dp(num(state, 7, 1.0f)));
    else
        md::fillCircle(target, c, r, col);
    return 0;
}

int text(lua::State* state) {
    ready(state);
    ImVec2 p = pt(state, 2);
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
    target->AddText(font(st), fontPixels(st), p, u32(c), s.data(), s.data() + s.size());
    return 0;
}

/// p:icon(cx, cy, name, size = 24, color) — centered at (cx, cy). md::drawIcon: nothing below a pixel, at most
/// md::maxIconPixels.
int icon(lua::State* state) {
    ready(state);
    const ImVec2 c = pt(state, 2);
    const std::string_view name = lua::type(state, 4) == lua::Type::String ? lua::tostring(state, 4) : "";
    const float size = num(state, 5, 24.0f);
    const Color col = colorArg(state, 6, theme().scheme.onSurfaceVariant);
    md::drawIcon(target, name, c, size, col);
    return 0;
}

/// The points of the list `{x1, y1, x2, y2, ...}` at `idx`, in pixels. To the largest index, not the border `#t`
/// picks: a point after a hole is kept, the pair with a hole (or a value that isn't a number) left out.
std::vector<ImVec2> readPoints(lua::State* state, int idx) {
    std::vector<ImVec2> pts;
    const lua::Integer n = lua::lastIndex(state, idx);
    pts.reserve(static_cast<std::size_t>(std::max<lua::Integer>(0, n / 2)));
    for (lua::Integer i = 1; i + 1 <= n; i += 2) {
        lua::rawgeti(state, idx, i);
        lua::rawgeti(state, idx, i + 1);
        if (lua::isnumber(state, -2) && lua::isnumber(state, -1))
            pts.push_back({paintOrigin.x + dp(num(state, -2)), paintOrigin.y + dp(num(state, -1))});
        lua::pop(state, 2);
    }
    return pts;
}

int polyline(lua::State* state) {
    ready(state);
    std::vector<ImVec2> pts;
    if (lua::istable(state, 2)) pts = readPoints(state, 2);
    if (pts.size() >= 2)
        target->AddPolyline(pts.data(), static_cast<int>(pts.size()), u32(colorArg(state, 3, theme().scheme.primary)),
                            dp(num(state, 4, 1.0f)), lua::toboolean(state, 5) ? ImDrawFlags_Closed : ImDrawFlags_None);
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

ImVec2 toPixels(float x, float y) { return {paintOrigin.x + dp(x), paintOrigin.y + dp(y)}; }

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
std::vector<md::GradientStop> readStops(lua::State* state, int idx, std::string_view method) {
    idx = lua::absindex(state, idx);
    if (!lua::istable(state, idx))
        fail(state, method, std::format("stops must be a list of colors, got {}", lua::typeName(state, idx)));
    const lua::Integer n = lua::lastIndex(state, idx);
    if (n < 1) fail(state, method, "stops must hold at least one color");
    if (n > maxStops) fail(state, method, std::format("at most {} stops, got {}", maxStops, n));
    std::vector<md::GradientStop> stops;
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

/// The point `{x, y}` (dp) in field `name` of the table at `idx`, in pixels; none when the field is nil.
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
        p = toPixels(xy[0], xy[1]);
    }
    lua::pop(state);
    return p;
}

/// The gradient at `idx` when it is a gradient table (`{linear = stops, from = {x, y}, to = {x, y}}` or
/// `{radial = stops, center = {x, y}, radius = r}`), none otherwise. What it leaves out follows the shape's bounds
/// [lo, hi] (pixels): from its top to its bottom, around its center to half its larger side.
std::optional<md::Gradient> gradientArg(lua::State* state, int idx, std::string_view method, ImVec2 lo, ImVec2 hi) {
    if (!lua::istable(state, idx)) return std::nullopt;
    idx = lua::absindex(state, idx);
    const bool linear = lua::rawgetfield(state, idx, "linear") != lua::Type::Nil;
    const bool radial = lua::rawgetfield(state, idx, "radial") != lua::Type::Nil;
    if (!linear && !radial) {
        lua::pop(state, 2);
        return std::nullopt;
    }
    if (linear && radial) fail(state, method, "a gradient is either linear or radial, not both");
    md::Gradient g;
    g.stops = readStops(state, linear ? -2 : -1, method);
    lua::pop(state, 2);
    const ImVec2 middle{(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f};
    if (linear) {
        g.kind = md::Gradient::Kind::Linear;
        g.from = pointField(state, idx, "from", method).value_or(ImVec2{middle.x, lo.y});
        g.to = pointField(state, idx, "to", method).value_or(ImVec2{middle.x, hi.y});
    } else {
        g.kind = md::Gradient::Kind::Radial;
        g.center = pointField(state, idx, "center", method).value_or(middle);
        lua::rawgetfield(state, idx, "radius");
        g.radius = lua::isnil(state, -1) ? std::max(hi.x - lo.x, hi.y - lo.y) * 0.5f
                                         : dp(need(state, -1, method, "the gradient's radius"));
        lua::pop(state);
    }
    return g;
}

/// Fills each of `shapes` (pixels) with the fill at `idx`: a gradient table (one gradient over all of them), else a
/// color (`primary` when it is none).
void fillShapes(lua::State* state, int idx, std::string_view method, std::span<const std::span<const ImVec2>> shapes) {
    ImVec2 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    ImVec2 hi{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    for (const auto shape : shapes)
        for (const ImVec2 p : shape) {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
        }
    if (lo.x > hi.x) return; // no points
    if (const std::optional<md::Gradient> g = gradientArg(state, idx, method, lo, hi)) {
        for (const auto shape : shapes)
            md::fillPolygon(target, shape, *g);
        return;
    }
    const Color c = colorArg(state, idx, theme().scheme.primary);
    for (const auto shape : shapes)
        md::fillPolygon(target, shape, c);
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
    const float half = thickness * 0.5f + 1.0f;
    if (!md::rectVisible(target, {lo.x - half, lo.y - half}, {hi.x + half, hi.y + half})) return;
    target->AddPolyline(pts.data(), static_cast<int>(pts.size()), u32(c), thickness,
                        (closed ? ImDrawFlags_Closed : ImDrawFlags_None) | ImDrawFlags_AALineEnds);
}

/// The points of a curve, reused (main thread only, like all painting).
std::vector<ImVec2> curve;

/// Appends the arc around `c` (pixels) at `r` (pixels) from `a0` to `a1` degrees, at most a full turn.
void appendArcDegrees(std::vector<ImVec2>& out, ImVec2 c, float r, float a0, float a1) {
    const float span = std::clamp(a1 - a0, -360.0f, 360.0f);
    md::appendArc(out, c, r, a0 * degrees, (a0 + span) * degrees);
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
    md::Gradient g;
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
    const ImVec2 a = toPixels(x, y), b = toPixels(x + w, y + h);
    // The gradient runs along `angle` through the rect's center, as long as the rect is across that direction: the
    // corners it reaches first and last are at its stops 0 and 1 (CSS's linear-gradient, angles as the painter's).
    const ImVec2 dir{std::cos(angle * degrees), std::sin(angle * degrees)};
    const float half = (std::fabs((b.x - a.x) * dir.x) + std::fabs((b.y - a.y) * dir.y)) * 0.5f;
    const ImVec2 middle{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
    g.from = {middle.x - dir.x * half, middle.y - dir.y * half};
    g.to = {middle.x + dir.x * half, middle.y + dir.y * half};
    md::fillGradientRect(target, a, b, dp(rounding), g);
    return 0;
}

/// p:radialGradient(cx, cy, r, stops)
int radialGradient(lua::State* state) {
    constexpr std::string_view m = "painter:radialGradient";
    ready(state);
    md::Gradient g;
    g.kind = md::Gradient::Kind::Radial;
    g.center = toPixels(need(state, 2, m, "cx"), need(state, 3, m, "cy"));
    g.radius = dp(need(state, 4, m, "r"));
    g.stops = readStops(state, 5, m);
    md::fillRadialGradient(target, g);
    return 0;
}

/// p:arc(cx, cy, r, a0, a1, color, thickness)
int arc(lua::State* state) {
    constexpr std::string_view m = "painter:arc";
    ready(state);
    const ImVec2 c = toPixels(need(state, 2, m, "cx"), need(state, 3, m, "cy"));
    const float r = dp(need(state, 4, m, "r"));
    const float a0 = need(state, 5, m, "a0"), a1 = need(state, 6, m, "a1");
    const Color col = colorArg(state, 7, theme().scheme.primary);
    const float thickness = dp(optNumber(state, 8, 1.0f, m, "thickness"));
    if (!(r > 0.0f) || a0 == a1) return 0;
    const float reach = r + thickness * 0.5f + 1.0f;
    if (!md::rectVisible(target, {c.x - reach, c.y - reach}, {c.x + reach, c.y + reach})) return 0;
    curve.clear();
    appendArcDegrees(curve, c, r, a0, a1);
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
    const float thickness = dp(optNumber(state, 11, 1.0f, m, "thickness"));
    // The curve lies inside its control points' hull.
    const float reach = thickness * 0.5f + 1.0f;
    const ImVec2 lo{std::min({p0.x, c0.x, c1.x, p1.x}) - reach, std::min({p0.y, c0.y, c1.y, p1.y}) - reach};
    const ImVec2 hi{std::max({p0.x, c0.x, c1.x, p1.x}) + reach, std::max({p0.y, c0.y, c1.y, p1.y}) + reach};
    if (!md::rectVisible(target, lo, hi)) return 0;
    curve.assign(1, p0);
    md::appendCubic(curve, p0, c0, c1, p1);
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
    const float thickness = dp(optNumber(state, 9, 1.0f, m, "thickness"));
    const float reach = thickness * 0.5f + 1.0f;
    const ImVec2 lo{std::min({p0.x, c.x, p1.x}) - reach, std::min({p0.y, c.y, p1.y}) - reach};
    const ImVec2 hi{std::max({p0.x, c.x, p1.x}) + reach, std::max({p0.y, c.y, p1.y}) + reach};
    if (!md::rectVisible(target, lo, hi)) return 0;
    curve.assign(1, p0);
    md::appendQuadratic(curve, p0, c, p1);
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

/// Flattens `path` at the current scale, as a canvas 2D context builds a path: a moveTo starts a subpath; a lineTo,
/// quadTo or cubicTo with no subpath starts one at the current point (after close(), the closed subpath's start; at
/// first, its own first point); an arc is joined to the current point by a line.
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
            md::appendQuadratic(f.points, current, cp, p);
            current = p;
            break;
        }
        case PathData::Op::Cubic: {
            const ImVec2 c0 = toPixels(v[0], v[1]), c1 = toPixels(v[2], v[3]), p = toPixels(v[4], v[5]);
            ensure(c0);
            md::appendCubic(f.points, current, c0, c1, p);
            current = p;
            break;
        }
        case PathData::Op::Arc: {
            const ImVec2 center = toPixels(v[0], v[1]);
            const float r = std::max(0.0f, dp(v[2]));
            const float a0 = v[3] * degrees;
            const ImVec2 first{center.x + std::cos(a0) * r, center.y + std::sin(a0) * r};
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
    const float thickness = dp(optNumber(state, 3, 1.0f, m, "thickness"));
    const Flattened f = flatten(path);
    for (const Flattened::Subpath& s : f.subpaths)
        strokePoints(std::span{f.points}.subspan(s.begin, s.end - s.begin), s.closed, col, thickness);
    return 0;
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

void beginPaint(ImDrawList* drawList, ImVec2 origin) {
    target = drawList;
    paintOrigin = origin;
}

void endPaint() { target = nullptr; }

void setPainterFaultForTesting(std::function<void(std::string_view)> fault) { painterFault = std::move(fault); }

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredSpecs =
    diag::registerCache("painter.colorSpecs", diag::Bound::cap(maxCachedSpecs),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = specCache.colors.size()}; });

} // namespace

} // namespace imlui::luaui
