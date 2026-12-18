// Curves flattened to points in pixels: circular arcs and quadratic and cubic Bezier curves, as many points as keep the
// polyline within a tolerance of the curve. Flattening in pixels (after the dp scale and any zoom a script applies)
// keeps a curve smooth at any scale and cheap when small.
export module imlui.draw.curves;

import std;

import imgui;

export namespace imlui::draw {

/// How far (pixels) a flattened curve's polyline may stray from the curve.
inline constexpr float curveTolerance = 0.15f;
/// The most points one curve adds: a huge radius or control polygon draws coarser instead of without bound.
inline constexpr int maxCurvePoints = 4096;

/// Appends the points of the arc around `center` at `radius` (pixels) from angle `a0` to `a1` (radians, clockwise
/// from +x on screen, y down; `a1 < a0` runs the other way), its start point included. `tolerance`: how far (pixels)
/// the points may stray from the curve (a terminal's dots take a coarser one: imlui.draw.dots).
void appendArc(std::vector<ImVec2>& out, ImVec2 center, float radius, float a0, float a1,
               float tolerance = curveTolerance);
/// Appends the points of the quadratic Bezier curve from `p0` (not appended: the point before) through control point
/// `c` to `p1`.
void appendQuadratic(std::vector<ImVec2>& out, ImVec2 p0, ImVec2 c, ImVec2 p1, float tolerance = curveTolerance);
/// Appends the points of the cubic Bezier curve from `p0` (not appended) with control points `c0`, `c1` to `p1`.
void appendCubic(std::vector<ImVec2>& out, ImVec2 p0, ImVec2 c0, ImVec2 c1, ImVec2 p1,
                 float tolerance = curveTolerance);

} // namespace imlui::draw

module :private;

namespace imlui::draw {

namespace {

float length(ImVec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

/// Segments for a Bezier curve of degree `degree` whose largest second difference of control points is `m` (Wang's
/// formula): enough that the chords stay within `tolerance` of the curve.
int bezierSegments(float m, int degree, float tolerance) {
    const float d = static_cast<float>(degree);
    const float n = std::ceil(std::sqrt(d * (d - 1.0f) / 8.0f * m / tolerance));
    if (!(n >= 1.0f)) return 1; // also NaN
    return static_cast<int>(std::min(n, static_cast<float>(maxCurvePoints)));
}

} // namespace

void appendArc(std::vector<ImVec2>& out, ImVec2 center, float radius, float a0, float a1, float tolerance) {
    const float span = a1 - a0;
    // The angle a chord may span to stay within the tolerance of the arc: 2 acos(1 - tol / r).
    const float step = radius > tolerance ? 2.0f * std::acos(1.0f - tolerance / radius) : 1.0f;
    const float wanted = std::ceil(std::fabs(span) / std::max(step, 1e-6f));
    const int n = wanted >= 1.0f ? static_cast<int>(std::min(wanted, static_cast<float>(maxCurvePoints))) : 1;
    // Each point rotates the last by the step, in double (one sincos per arc, not per point).
    const double d = static_cast<double>(span) / n;
    const double cs = std::cos(d), sn = std::sin(d);
    double x = std::cos(static_cast<double>(a0)), y = std::sin(static_cast<double>(a0));
    const auto cx = static_cast<double>(center.x), cy = static_cast<double>(center.y);
    const auto r = static_cast<double>(radius);
    for (int i = 0; i <= n; ++i) {
        out.push_back({static_cast<float>(cx + x * r), static_cast<float>(cy + y * r)});
        const double nx = x * cs - y * sn;
        y = x * sn + y * cs;
        x = nx;
    }
}

void appendQuadratic(std::vector<ImVec2>& out, ImVec2 p0, ImVec2 c, ImVec2 p1, float tolerance) {
    const int n = bezierSegments(length({p0.x - 2.0f * c.x + p1.x, p0.y - 2.0f * c.y + p1.y}), 2, tolerance);
    for (int i = 1; i <= n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n), u = 1.0f - t;
        const float a = u * u, b = 2.0f * u * t, e = t * t;
        out.push_back({a * p0.x + b * c.x + e * p1.x, a * p0.y + b * c.y + e * p1.y});
    }
}

void appendCubic(std::vector<ImVec2>& out, ImVec2 p0, ImVec2 c0, ImVec2 c1, ImVec2 p1, float tolerance) {
    const float m = std::max(length({p0.x - 2.0f * c0.x + c1.x, p0.y - 2.0f * c0.y + c1.y}),
                             length({c0.x - 2.0f * c1.x + p1.x, c0.y - 2.0f * c1.y + p1.y}));
    const int n = bezierSegments(m, 3, tolerance);
    for (int i = 1; i <= n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n), u = 1.0f - t;
        const float a = u * u * u, b = 3.0f * u * u * t, e = 3.0f * u * t * t, f = t * t * t;
        out.push_back({a * p0.x + b * c0.x + e * c1.x + f * p1.x, a * p0.y + b * c0.y + e * c1.y + f * p1.y});
    }
}

} // namespace imlui::draw
