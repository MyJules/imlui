// Canvas: custom drawing from Lua, as a typed element. Every frame it calls the `onPaint`
// handler with the painter object (imlui.lua.painter, registry "imlui.painter"), which draws into the canvas
// area in dp relative to its top-left corner.
//
// Pointer events: onPointerPressed / onPointerMoved / onPointerReleased(self, e) follow a stroke of the mouse, the pen
// (every pen sample of the frame, with pressure, tilt and the other axes: imlui.input.pointer_input) or each finger on
// it, onPointerHovered / onPointerLeft(self, e) the mouse or the pen moving over it without pressing (the pen in range
// above the tablet, every hover sample), and onGesture(self, g) two or more fingers' pinch, rotation and pan (or the
// system's pinch). A canvas with any of those
// handlers keeps a finger that lands on it: a scroll view around it doesn't scroll with that finger
// (imlui.runtime.touch_scroll).
//
// In a terminal's cells (Frame::characters()) its strokes are braille dots (imlui.draw.dots, the painter's module
// comment); its fills and text are drawn as in a window.
export module imlui.ui.elements.canvas;

import std;

import lua;
import imgui;
import imlui.draw.dots;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.lua.element_scope;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.painter;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.lua_types;
import imlui.types.type_builder;
import imlui.runtime.clock;
import imlui.ui.enum_names;
import imlui.input.pointer_input;
import imlui.runtime.touch_scroll;

export namespace imlui {

/// Custom drawing from Lua: onPaint(self, p) draws with the painter (imlui.lua.painter) on every rendered frame.
///
/// Props:   animated = false (render continuously, for time-dependent painting)
/// Raw:     width (size, default fill), height (size, default 200dp)
/// Signals: onPaint(self, p), onClicked(self, x, y), onPointerPressed(self, e), onPointerMoved(self, e),
///          onPointerReleased(self, e) (e: a PointerEvent: mouse, pen or finger), onPointerHovered(self, e),
///          onPointerLeft(self, e) (the mouse or the pen over it, not pressing), onGesture(self, g) (two fingers'
///          pinch, rotation and pan)
class Canvas final : public Element {
public:
    static void declare(TypeBuilder<Canvas>& type);

    void render(Frame& frame) override;
    /// Its width (a fill of `maxWidth`, or fixed) and height (200dp unless set). None for a fill height.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] bool animated() const;
    void setAnimated(bool animated);

private:
    /// The pointer events of this frame: the mouse's, the pen's samples, the fingers' (see the module comment).
    void pointerEvents(Frame& frame, ImVec2 origin, ImVec2 size, bool hovered, bool active);
    /// onPointerHovered and onPointerLeft from the mouse.
    void mouseHover(const ImGuiIO& io, ImVec2 origin, bool hovered, bool active);
    /// onPointerHovered and onPointerLeft from a pen hover sample (null: the pen left its range).
    void penHover(const pointer::PenState* pen, ImVec2 origin, bool over);
    /// onGesture from the fingers on the canvas, and the system's pinch.
    void gestureEvents(Frame& frame, ImVec2 origin, bool hovered);

    bool m_animated = false;
    bool m_mouseStroke = false;   ///< the mouse is held down on the canvas
    bool m_penStroke = false;     ///< the pen's tip went down on the canvas and hasn't lifted
    std::uint64_t m_penPress = 0; ///< that contact (pointer::PenState::press)
    bool m_mouseHover = false;    ///< the mouse hovers the canvas, unpressed (onPointerHovered was called)
    bool m_penHover = false;      ///< the pen hovers the canvas in range, not touching
    /// A finger that went down on the canvas: its id, and which of the id's touches (pointer::Finger::press).
    struct Touching {
        std::uint64_t id = 0;
        std::uint64_t press = 0;
    };
    std::vector<Touching> m_fingers; ///< in the order they went down
    /// The last gesture frame: the fingers' centroid (ImGui coordinates), mean distance to it and the angle of the
    /// first two, for the changes since; `gestureFingers` 0 when there was none.
    ImVec2 m_gestureCenter{0.0f, 0.0f};
    float m_gestureSpan = 0.0f;
    float m_gestureAngle = 0.0f;
    std::size_t m_gestureFingers = 0;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Its address is the registry key of the painter table `p` that every Canvas hands onPaint, filled anew for each
/// paint: no table a frame per canvas. Not const: identical const objects may be folded into one address.
char painterKey = 0;

/// The dots of the canvas being painted in a terminal's cells: one for all of them (one paints at a time), its memory
/// kept from frame to frame.
draw::DotGrid canvasDots;

/// Pushes the painter table (made at the first paint), with the painter metatable (registry "imlui.painter").
void pushPainter(lua::State* state) {
    if (lua::rawgetp(state, lua::registryIndex, &painterKey) != lua::Type::Table) {
        lua::pop(state);
        lua::createtable(state, 0, 8);
        lua::pushvalue(state, -1);
        lua::rawsetp(state, lua::registryIndex, &painterKey);
    }
    // Set on every paint: a script may have replaced it on the shared table.
    lua::getfield(state, lua::registryIndex, "imlui.painter");
    lua::setmetatable(state, -2);
}

} // namespace

/// The painter `p` of `onPaint`, only to type the signal in the Lua definitions (it is built in render()).
struct CanvasPainter {};

/// What drives a pointer event.
enum class PointerKind { Mouse, Touch, Pen };

/// A pointer event of a Canvas (onPointerPressed, onPointerMoved, onPointerReleased).
struct PointerEvent {
    double x = 0.0, y = 0.0;
    PointerKind pointer = PointerKind::Mouse;
    lua::Integer id = 0;
    double pressure = 0.0;
    double tiltX = 0.0, tiltY = 0.0;
    double rotation = 0.0;
    double distance = 0.0;
    double slider = 0.0;
    double tangentialPressure = 0.0;
    bool eraser = false;
    bool barrel = false;
    bool operator==(const PointerEvent&) const = default;
};

/// A Canvas's onGesture: the change since the last one.
struct GestureEvent {
    double x = 0.0, y = 0.0;
    double scale = 1.0;
    double rotation = 0.0;
    double dx = 0.0, dy = 0.0;
    lua::Integer fingers = 0;
    bool operator==(const GestureEvent&) const = default;
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::PointerKind> {
    static constexpr std::string_view name = "PointerKind";
    static constexpr std::string_view doc = "What drives a pointer event: the mouse, a finger or the pen.";
    static constexpr std::pair<imlui::PointerKind, std::string_view> values[] = {
        {imlui::PointerKind::Mouse, "mouse"}, {imlui::PointerKind::Touch, "touch"}, {imlui::PointerKind::Pen, "pen"}};
};

template <>
struct imlui::LuaFields<imlui::PointerEvent> {
    static constexpr std::string_view name = "PointerEvent";
    static constexpr std::string_view doc = "A Canvas pointer event: where, what drives it, and the pen's state.";
    static constexpr bool outputOnly = true;
    static constexpr std::tuple fields{
        imlui::field("x", &imlui::PointerEvent::x).doc("Across, in dp from the canvas's left edge."),
        imlui::field("y", &imlui::PointerEvent::y).doc("Down, in dp from the canvas's top edge."),
        imlui::field("pointer", &imlui::PointerEvent::pointer).doc("`\"mouse\"`, `\"touch\"` or `\"pen\"`."),
        imlui::field("id", &imlui::PointerEvent::id)
            .doc("The finger (unique while it touches); 0 for the mouse and the pen."),
        imlui::field("pressure", &imlui::PointerEvent::pressure)
            .doc("0..1: the pen's pressure; 1 for a mouse button or a finger without pressure; 0 on release and "
                 "while hovering."),
        imlui::field("tiltX", &imlui::PointerEvent::tiltX)
            .doc("The pen's tilt left to right, -90..90 degrees (0 otherwise)."),
        imlui::field("tiltY", &imlui::PointerEvent::tiltY)
            .doc("The pen's tilt top to bottom, -90..90 degrees (0 otherwise)."),
        imlui::field("rotation", &imlui::PointerEvent::rotation)
            .doc("The pen's barrel rotation, degrees (0 otherwise)."),
        imlui::field("distance", &imlui::PointerEvent::distance)
            .doc("0..1: how far the pen is above the tablet, while it hovers (0 otherwise, and on a pen without it)."),
        imlui::field("slider", &imlui::PointerEvent::slider)
            .doc("0..1: the pen's finger slider or wheel (an airbrush's), 0 otherwise."),
        imlui::field("tangentialPressure", &imlui::PointerEvent::tangentialPressure)
            .doc("0..1: the pressure on the pen's barrel (tangential pressure), 0 otherwise."),
        imlui::field("eraser", &imlui::PointerEvent::eraser).doc("The pen's eraser end is in use."),
        imlui::field("barrel", &imlui::PointerEvent::barrel).doc("The pen's barrel button is held.")};
};

template <>
struct imlui::LuaFields<imlui::GestureEvent> {
    static constexpr std::string_view name = "GestureEvent";
    static constexpr std::string_view doc = "A Canvas's multi-touch gesture: what changed since the last onGesture.";
    static constexpr bool outputOnly = true;
    static constexpr std::tuple fields{
        imlui::field("x", &imlui::GestureEvent::x).doc("The fingers' center, in dp from the canvas's left edge."),
        imlui::field("y", &imlui::GestureEvent::y).doc("The fingers' center, in dp from the canvas's top edge."),
        imlui::field("scale", &imlui::GestureEvent::scale).doc("The change of the fingers' spread (> 1: apart)."),
        imlui::field("rotation", &imlui::GestureEvent::rotation)
            .doc("The change of the first two fingers' angle, degrees clockwise."),
        imlui::field("dx", &imlui::GestureEvent::dx).doc("The center's move across (dp)."),
        imlui::field("dy", &imlui::GestureEvent::dy).doc("The center's move down (dp)."),
        imlui::field("fingers", &imlui::GestureEvent::fingers)
            .doc("The fingers on the canvas (2 for a system pinch).")};
};

namespace imlui {

namespace {

/// The pen state's event at `at` (ImGui coordinates), relative to `origin`.
PointerEvent penEvent(const pointer::PenState& pen, ImVec2 origin) {
    const ImVec2 at = pointer::toImGui(pen.x, pen.y);
    const double s = static_cast<double>(dpiScale());
    return {.x = static_cast<double>(at.x - origin.x) / s,
            .y = static_cast<double>(at.y - origin.y) / s,
            .pointer = PointerKind::Pen,
            .id = 0,
            .pressure = static_cast<double>(pen.pressure),
            .tiltX = static_cast<double>(pen.tiltX),
            .tiltY = static_cast<double>(pen.tiltY),
            .rotation = static_cast<double>(pen.rotation),
            .distance = static_cast<double>(pen.distance),
            .slider = static_cast<double>(pen.slider),
            .tangentialPressure = static_cast<double>(pen.tangentialPressure),
            .eraser = pen.eraser,
            .barrel = (pen.buttons & 1u) != 0};
}

/// A mouse's or finger's event at `at` (ImGui coordinates), relative to `origin`.
PointerEvent plainEvent(PointerKind kind, lua::Integer id, ImVec2 at, ImVec2 origin, double pressure) {
    const double s = static_cast<double>(dpiScale());
    return {.x = static_cast<double>(at.x - origin.x) / s,
            .y = static_cast<double>(at.y - origin.y) / s,
            .pointer = kind,
            .id = id,
            .pressure = pressure};
}

/// An angle difference in degrees, in -180..180.
double angleDelta(float now, float before) {
    double d = static_cast<double>(now - before);
    while (d > 180.0)
        d -= 360.0;
    while (d < -180.0)
        d += 360.0;
    return d;
}

} // namespace

/// The `CanvasPainter` class of the Lua definitions: the fields render() sets and the methods of imlui.lua.painter.
template <>
struct LuaConvert<CanvasPainter> {
    static std::string luaType(LuaTypes& types) {
        constexpr std::string_view name = "CanvasPainter";
        if (types.claim(name)) {
            // The types its methods take (no other type declares them).
            for (const std::string_view other : {"GradientStops", "CanvasGradientRectOptions", "CanvasLinearGradient",
                                                 "CanvasRadialGradient", "CanvasFill", "CanvasPath"})
                types.claim(other);
            luaTypeOf<TextStyle>(types);   // declares the TextStyle alias, the type of p:text's style
            luaTypeOf<PointerKind>(types); // and PointerKind, p.pointer's
            types.define(
                name,
                "---The painter `p` of `Canvas.onPaint`: draws into the canvas, clipped to it, only while `onPaint` "
                "runs (else it raises).\n"
                "---Coordinates and sizes are in dp from the canvas's top-left corner, under the transform "
                "(`translate`, `rotate`, `scale`); a color is a color spec or an `{r, g, b, a}` table (anything else: "
                "the default).\n"
                "---@class CanvasPainter\n"
                "---@field width number The canvas's width (dp).\n"
                "---@field height number The canvas's height (dp).\n"
                "---@field mouseX number The mouse position relative to the canvas (dp).\n"
                "---@field mouseY number The mouse position relative to the canvas (dp).\n"
                "---@field hovered boolean The mouse is over the canvas.\n"
                "---@field pressed boolean The canvas is held down.\n"
                "---@field pointer PointerKind What drives the mouse position: `\"mouse\"`, `\"touch\"` or `\"pen\"`.\n"
                "---@field pressure number 0..1: the pen's pressure; 1 while the mouse or a finger holds the canvas.\n"
                "---@field tiltX number The pen's tilt left to right, -90..90 degrees.\n"
                "---@field tiltY number The pen's tilt top to bottom, -90..90 degrees.\n"
                "---@field rotation number The pen's barrel rotation, degrees.\n"
                "---@field distance number 0..1: how far the hovering pen is above the tablet.\n"
                "---@field slider number 0..1: the pen's finger slider.\n"
                "---@field tangentialPressure number 0..1: the pressure on the pen's barrel.\n"
                "---@field eraser boolean The pen's eraser end is in use.\n"
                "---@field barrel boolean The pen's barrel button is held.\n"
                "---@field time number Seconds since start (needs `animated = true` to keep moving).\n"
                "---@field line (fun(self: CanvasPainter, x1: number, y1: number, x2: number, y2: number, "
                "color?: Color, thickness?: number)) A line (`onSurface`, 1dp); a horizontal or vertical one is a "
                "pixel-snapped band.\n"
                "---@field rect (fun(self: CanvasPainter, x: number, y: number, w: number, h: number, color?: Color, "
                "rounding?: number, outline?: boolean, thickness?: number)) A rectangle, filled (`primary`) or with "
                "`outline` a `thickness` stroke.\n"
                "---@field circle (fun(self: CanvasPainter, cx: number, cy: number, r: number, color?: Color, "
                "outline?: boolean, thickness?: number)) A circle, filled (`primary`) or with `outline` a stroke.\n"
                "---@field text (fun(self: CanvasPainter, x: number, y: number, text: string, color?: Color, "
                "style?: TextStyle, font?: string)) Text with its top-left at (x, y): `onSurface`, `style` "
                "`\"bodyMedium\"`, `font` a named font (unset: the style's face).\n"
                "---@field icon (fun(self: CanvasPainter, cx: number, cy: number, name: string, size?: number, "
                "color?: Color)) An icon centered on (cx, cy): `size` 24, `onSurfaceVariant`.\n"
                "---@field polyline (fun(self: CanvasPainter, points: number[], color?: Color, thickness?: number, "
                "closed?: boolean)) An anti-aliased polyline through `{x1, y1, x2, y2, ...}` (`primary`, 1dp).\n"
                "---@field polygon (fun(self: CanvasPainter, points: number[], fill?: CanvasFill)) A filled polygon "
                "through `{x1, y1, x2, y2, ...}` (concave allowed, not self-intersecting), anti-aliased: a color "
                "(`primary`) or a gradient.\n"
                "---@field gradientRect (fun(self: CanvasPainter, x: number, y: number, w: number, h: number, "
                "stops: GradientStops, opts?: CanvasGradientRectOptions)) A rectangle filled with a linear gradient, "
                "top to bottom unless `opts` says otherwise.\n"
                "---@field radialGradient (fun(self: CanvasPainter, cx: number, cy: number, r: number, "
                "stops: GradientStops)) A disc filled with a radial gradient: stop 0 at the center, 1 at the edge.\n"
                "---@field arc (fun(self: CanvasPainter, cx: number, cy: number, r: number, a0: number, a1: number, "
                "color?: Color, thickness?: number)) A stroked arc from `a0` to `a1` degrees (0: +x, clockwise), "
                "`primary`, 1dp.\n"
                "---@field bezier (fun(self: CanvasPainter, x1: number, y1: number, cx1: number, cy1: number, "
                "cx2: number, cy2: number, x2: number, y2: number, color?: Color, thickness?: number)) A stroked "
                "cubic Bezier curve (`primary`, 1dp).\n"
                "---@field quadBezier (fun(self: CanvasPainter, x1: number, y1: number, cx: number, cy: number, "
                "x2: number, y2: number, color?: Color, thickness?: number)) A stroked quadratic Bezier curve "
                "(`primary`, 1dp).\n"
                "---@field path (fun(self: CanvasPainter): CanvasPath) A new empty path, to fill or stroke.\n"
                "---@field save (fun(self: CanvasPainter)) Keeps the transform for `restore` (they nest).\n"
                "---@field restore (fun(self: CanvasPainter)) Back to the transform of the last `save` not restored "
                "yet; raises without one.\n"
                "---@field translate (fun(self: CanvasPainter, x: number, y: number)) Moves what is drawn after it by "
                "(x, y) dp.\n"
                "---@field rotate (fun(self: CanvasPainter, angle: number, cx?: number, cy?: number)) Turns what is "
                "drawn after it by `angle` degrees clockwise, around (cx, cy) (unset: the current origin).\n"
                "---@field scale (fun(self: CanvasPainter, sx: number, sy?: number)) Scales what is drawn after it "
                "(`sy` unset: `sx`); strokes and text scale too.\n"
                "---@field toLocal (fun(self: CanvasPainter, x: number, y: number): number?, number?) The canvas point "
                "(x, y) (as `mouseX`, `mouseY`) in the current transform's coordinates, for hit tests.\n"
                "---@field toCanvas (fun(self: CanvasPainter, x: number, y: number): number, number) The point (x, y) "
                "of the current transform's coordinates on the canvas (dp).\n");
            types.define(
                "GradientStops",
                "---A gradient's colors: `{c1, c2, ...}` evenly spaced, or `{{pos, c}, ...}` at positions 0..1 (stop 0 "
                "at the start, 1 at the end), or both mixed.\n"
                "---@alias GradientStops (Color|[number, Color])[]\n");
            types.define("CanvasGradientRectOptions",
                         "---The options of `p:gradientRect`.\n"
                         "---@class CanvasGradientRectOptions\n"
                         "---@field direction? \"vertical\"|\"horizontal\" Top to bottom (the default) or left to "
                         "right.\n"
                         "---@field angle? number The gradient's direction in degrees (0: left to right, 90: top to "
                         "bottom, clockwise); wins over `direction`.\n"
                         "---@field rounding? number The corner radius (dp).\n");
            types.define("CanvasLinearGradient",
                         "---A linear gradient fill from `from` (stop 0) to `to` (stop 1), points in dp; unset: the "
                         "shape's top to its bottom.\n"
                         "---@class CanvasLinearGradient\n"
                         "---@field linear GradientStops\n"
                         "---@field from? number[] `{x, y}`\n"
                         "---@field to? number[] `{x, y}`\n");
            types.define("CanvasRadialGradient",
                         "---A radial gradient fill from `center` (stop 0) out to `radius` (stop 1), in dp; unset: the "
                         "shape's center and half its larger side.\n"
                         "---@class CanvasRadialGradient\n"
                         "---@field radial GradientStops\n"
                         "---@field center? number[] `{x, y}`\n"
                         "---@field radius? number\n");
            types.define("CanvasFill", "---What a polygon or a path is filled with: a color or a gradient.\n"
                                       "---@alias CanvasFill Color|CanvasLinearGradient|CanvasRadialGradient\n");
            types.define(
                "CanvasPath",
                "---A path from `p:path()`: subpaths of lines, curves and arcs (dp from the canvas's top-left corner, "
                "angles in degrees, 0: +x, clockwise), filled or stroked while `onPaint` runs (it can be kept and "
                "drawn again, under the transform of the moment). The building methods return the path.\n"
                "---@class CanvasPath\n"
                "---@field moveTo (fun(self: CanvasPath, x: number, y: number): CanvasPath) Starts a subpath at "
                "(x, y).\n"
                "---@field lineTo (fun(self: CanvasPath, x: number, y: number): CanvasPath) A line to (x, y).\n"
                "---@field quadTo (fun(self: CanvasPath, cx: number, cy: number, x: number, y: number): CanvasPath) "
                "A quadratic Bezier curve to (x, y).\n"
                "---@field cubicTo (fun(self: CanvasPath, c1x: number, c1y: number, c2x: number, c2y: number, "
                "x: number, y: number): CanvasPath) A cubic Bezier curve to (x, y).\n"
                "---@field arcTo (fun(self: CanvasPath, cx: number, cy: number, r: number, a0: number, a1: number): "
                "CanvasPath) An arc around (cx, cy) from `a0` to `a1` degrees, joined to the current point by a "
                "line.\n"
                "---@field close (fun(self: CanvasPath): CanvasPath) Closes the subpath back to its start.\n"
                "---@field fill (fun(self: CanvasPath, fill?: CanvasFill)) Fills each subpath (`primary`).\n"
                "---@field stroke (fun(self: CanvasPath, color?: Color, thickness?: number)) Strokes each subpath "
                "(`primary`, 1dp).\n");
        }
        return std::string{name};
    }
};

void Canvas::declare(TypeBuilder<Canvas>& type) {
    type.doc("Custom drawing from Lua: `onPaint(self, p)` draws with the painter `p` on every rendered frame, clipped "
             "to the canvas, which is an invisible button.\n"
             "Frames render on demand: drawing that changes over time (reads `p.time`) needs `animated = true`.\n"
             "Natural size: the available width (fills), 200dp high (`height = \"fill\"` fills the remaining height).");
    type.fillsWidth(); // an unset width fills
    type.property("animated", &Canvas::animated, &Canvas::setAnimated)
        .doc("Requests a frame every frame while the canvas is rendered, so time-based drawing keeps moving.")
        .signal<double, double>("onClicked", {"x", "y"})
        .doc("Called on a click, with the position in dp relative to the canvas's top-left corner.")
        .signal<CanvasPainter>("onPaint", {"p"})
        .doc("Draws the canvas with the painter `p`, on every rendered frame (only then can `p` be used).")
        .signal<PointerEvent>("onPointerPressed", {"e"})
        .doc("The mouse button, the pen's tip or a finger went down on the canvas.")
        .signal<PointerEvent>("onPointerMoved", {"e"})
        .doc("A pressed pointer moved (every pen sample, so a stroke keeps the pen's full rate).")
        .signal<PointerEvent>("onPointerReleased", {"e"})
        .doc("A pressed pointer lifted (or a finger was canceled).")
        .signal<PointerEvent>("onPointerHovered", {"e"})
        .doc("The mouse moved over the canvas without a button held, or the pen moved (or changed) in range above it "
             "without touching (every hover sample): for a brush preview.")
        .signal<PointerEvent>("onPointerLeft", {"e"})
        .doc("The hovering mouse or pen left the canvas, or the pen left the tablet's range (not when it presses).")
        .signal<GestureEvent>("onGesture", {"g"})
        .doc("Two or more fingers on the canvas moved: the change of their spread, angle and center (or the system's "
             "pinch).");
}

void Canvas::render(Frame& frame) {
    // Unset: the available width, 200dp high.
    const float w = frame.resolvedWidth();
    const float h = frame.resolvedHeight(frame.dp(200));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##canvas", {w, h});
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    const ImVec2 m = ImGui::GetMousePos();
    const float s = dpiScale();
    if (clicked) emit("onClicked", static_cast<double>((m.x - p.x) / s), static_cast<double>((m.y - p.y) / s));
    pointerEvents(frame, p, {w, h}, hovered, active);

    if (m_animated) frame.requestFrame();

    // onPaint gets a table, not values LuaConvert can build, so it is called through the element table.
    const luaui::Node& n = frame.node();
    lua::State* state = n.state();
    n.pushRaw("onPaint");
    if (!lua::isfunction(state, -1)) {
        lua::pop(state);
        return;
    }
    lua::pushvalue(state, n.index());
    pushPainter(state);
    lua::pushnumber(state, static_cast<double>(w / s));
    lua::setfield(state, -2, "width");
    lua::pushnumber(state, static_cast<double>(h / s));
    lua::setfield(state, -2, "height");
    lua::pushnumber(state, static_cast<double>((m.x - p.x) / s));
    lua::setfield(state, -2, "mouseX");
    lua::pushnumber(state, static_cast<double>((m.y - p.y) / s));
    lua::setfield(state, -2, "mouseY");
    lua::pushboolean(state, hovered);
    lua::setfield(state, -2, "hovered");
    lua::pushboolean(state, active);
    lua::setfield(state, -2, "pressed");
    const ImGuiIO& io = ImGui::GetIO();
    const bool pen = io.MouseSource == ImGuiMouseSource_Pen;
    const pointer::PenState& ps = pointer::pen();
    lua::pushstring(state, pen ? "pen" : io.MouseSource == ImGuiMouseSource_TouchScreen ? "touch" : "mouse");
    lua::setfield(state, -2, "pointer");
    lua::pushnumber(state, pen ? static_cast<double>(ps.pressure) : active && ImGui::IsMouseDown(0) ? 1.0 : 0.0);
    lua::setfield(state, -2, "pressure");
    lua::pushnumber(state, pen ? static_cast<double>(ps.tiltX) : 0.0);
    lua::setfield(state, -2, "tiltX");
    lua::pushnumber(state, pen ? static_cast<double>(ps.tiltY) : 0.0);
    lua::setfield(state, -2, "tiltY");
    lua::pushnumber(state, pen ? static_cast<double>(ps.rotation) : 0.0);
    lua::setfield(state, -2, "rotation");
    lua::pushnumber(state, pen ? static_cast<double>(ps.distance) : 0.0);
    lua::setfield(state, -2, "distance");
    lua::pushnumber(state, pen ? static_cast<double>(ps.slider) : 0.0);
    lua::setfield(state, -2, "slider");
    lua::pushnumber(state, pen ? static_cast<double>(ps.tangentialPressure) : 0.0);
    lua::setfield(state, -2, "tangentialPressure");
    lua::pushboolean(state, pen && ps.eraser);
    lua::setfield(state, -2, "eraser");
    lua::pushboolean(state, pen && (ps.buttons & 1u) != 0);
    lua::setfield(state, -2, "barrel");
    lua::pushnumber(state, clockTime());
    lua::setfield(state, -2, "time");
    ImDrawList* dl = frame.drawList();
    dl->PushClipRect(p, {p.x + w, p.y + h}, true);
    luaui::beginPaint(dl, p, frame.characters() ? &canvasDots : nullptr);
    bool painted = false;
    {
        const luaui::ElementScope scope{state, n.index(), 2};
        painted = luaui::safeCall(state, scope.nargs(), 0);
    }
    luaui::endPaint(painted);
    dl->PopClipRect();
}

void Canvas::pointerEvents(Frame& frame, ImVec2 origin, ImVec2 size, bool hovered, bool active) {
    const ImGuiIO& io = ImGui::GetIO();
    // Where a pen or a finger may land on it: the canvas as far as it is in view (its window's clip rect).
    const ImDrawList* dl = frame.drawList();
    const ImVec2 lo{std::max(origin.x, dl->GetClipRectMin().x), std::max(origin.y, dl->GetClipRectMin().y)};
    const ImVec2 hi{std::min(origin.x + size.x, dl->GetClipRectMax().x),
                    std::min(origin.y + size.y, dl->GetClipRectMax().y)};
    const auto onCanvas = [&](ImVec2 at) { return at.x >= lo.x && at.y >= lo.y && at.x < hi.x && at.y < hi.y; };

    // The mouse: the canvas's own press (a pen's or a finger's mouse is theirs, below).
    if (io.MouseSource == ImGuiMouseSource_Mouse) {
        if (ImGui::IsItemActivated() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_mouseStroke = true;
            emit("onPointerPressed", plainEvent(PointerKind::Mouse, 0, io.MousePos, origin, 1.0));
        } else if (m_mouseStroke && active && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
            emit("onPointerMoved", plainEvent(PointerKind::Mouse, 0, io.MousePos, origin, 1.0));
        }
    }
    if (m_mouseStroke && !active) {
        m_mouseStroke = false;
        emit("onPointerReleased", plainEvent(PointerKind::Mouse, 0, io.MousePos, origin, 0.0));
    }
    mouseHover(io, origin, hovered, active);

    // The pen: a stroke starts with a Down sample on the canvas while ImGui's mouse (which the pen moves) is over it;
    // then every sample until the Up.
    // Hovering (in range, not touching), each hover sample over the canvas is onPointerHovered, until one isn't.
    const auto penLifted = [&](pointer::PenState state) { // without an Up: where the pen is now
        m_penStroke = false;
        state.down = false;
        state.pressure = 0.0f;
        emit("onPointerReleased", penEvent(state, origin));
    };
    for (const pointer::PenSample& sample : pointer::penSamples()) {
        // Lifted and down again while the canvas was hidden: another stroke, begun elsewhere.
        if (m_penStroke && sample.state.press != m_penPress) penLifted(sample.state);
        const bool on = onCanvas(pointer::toImGui(sample.state.x, sample.state.y));
        if (!m_penStroke) {
            if (sample.phase == pointer::PenPhase::Hover) {
                penHover(&sample.state, origin, on && (hovered || active || m_penHover));
            } else if (sample.phase == pointer::PenPhase::Down) {
                m_penHover = false; // a press ends the hover (without onPointerLeft)
                if ((hovered || active) && on) {
                    m_penStroke = true;
                    m_penPress = sample.state.press;
                    emit("onPointerPressed", penEvent(sample.state, origin));
                }
            }
            continue;
        }
        switch (sample.phase) {
        case pointer::PenPhase::Down: emit("onPointerPressed", penEvent(sample.state, origin)); break;
        case pointer::PenPhase::Move: emit("onPointerMoved", penEvent(sample.state, origin)); break;
        case pointer::PenPhase::Up:
            m_penStroke = false;
            emit("onPointerReleased", penEvent(sample.state, origin));
            break;
        case pointer::PenPhase::Hover: break; // not while down
        }
    }
    // The Up came while the canvas was hidden (or the input was reset).
    if (m_penStroke && (!pointer::pen().down || pointer::pen().press != m_penPress)) penLifted(pointer::pen());
    if (m_penHover && !pointer::pen().inProximity) penHover(nullptr, origin, false);

    // The fingers: each one that lands on the canvas (the first one moves ImGui's mouse there; another one joins a
    // finger already on it) until it lifts.
    // First those that lifted while the canvas was hidden (or the input was reset), down again elsewhere or not:
    // neither down nor with an event on this frame.
    const std::span<const pointer::Finger> down = pointer::fingers();
    const std::span<const pointer::TouchSample> samples = pointer::touchSamples();
    for (std::size_t i = 0; i < m_fingers.size();) {
        const Touching finger = m_fingers[i];
        if (std::ranges::contains(down, finger.press, &pointer::Finger::press) ||
            std::ranges::contains(samples, finger.press, &pointer::TouchSample::press)) {
            ++i;
            continue;
        }
        m_fingers.erase(m_fingers.begin() + static_cast<std::ptrdiff_t>(i));
        emit("onPointerReleased",
             plainEvent(PointerKind::Touch, static_cast<lua::Integer>(finger.id), io.MousePos, origin, 0.0));
    }
    for (const pointer::TouchSample& t : samples) {
        const ImVec2 at = pointer::toImGui(t.x, t.y);
        const auto it = std::ranges::find(m_fingers, t.press, &Touching::press);
        const auto id = static_cast<lua::Integer>(t.id);
        if (t.phase == pointer::TouchPhase::Down) {
            if (it == m_fingers.end() && onCanvas(at) && (hovered || active || !m_fingers.empty())) {
                m_fingers.push_back({t.id, t.press});
                emit("onPointerPressed",
                     plainEvent(PointerKind::Touch, id, at, origin, static_cast<double>(t.pressure)));
            }
        } else if (it != m_fingers.end()) {
            if (t.phase == pointer::TouchPhase::Move) {
                emit("onPointerMoved", plainEvent(PointerKind::Touch, id, at, origin, static_cast<double>(t.pressure)));
            } else {
                m_fingers.erase(it);
                emit("onPointerReleased", plainEvent(PointerKind::Touch, id, at, origin, 0.0));
            }
        }
    }
    // Fingers drawing here aren't a scroll view's to take.
    const luaui::Node& n = frame.node();
    if (!m_fingers.empty() &&
        (n.has("onPointerPressed") || n.has("onPointerMoved") || n.has("onPointerReleased") || n.has("onGesture")))
        touch::claimPress();
    gestureEvents(frame, origin, hovered);
}

void Canvas::mouseHover(const ImGuiIO& io, ImVec2 origin, bool hovered, bool active) {
    // The mouse's own (a pen's or a finger's mouse is theirs), over the canvas with no button held.
    const bool over =
        io.MouseSource == ImGuiMouseSource_Mouse && hovered && !active && !m_mouseStroke && !ImGui::IsAnyMouseDown();
    if (over) {
        if (!m_mouseHover || io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
            m_mouseHover = true;
            emit("onPointerHovered", plainEvent(PointerKind::Mouse, 0, io.MousePos, origin, 0.0));
        }
        return;
    }
    if (!m_mouseHover) return;
    m_mouseHover = false;
    // Pressed on the canvas: the stroke follows, not a leave.
    if (!active) emit("onPointerLeft", plainEvent(PointerKind::Mouse, 0, io.MousePos, origin, 0.0));
}

void Canvas::penHover(const pointer::PenState* pen, ImVec2 origin, bool over) {
    if (pen && over) {
        m_penHover = true;
        emit("onPointerHovered", penEvent(*pen, origin));
        return;
    }
    if (!m_penHover) return;
    m_penHover = false;
    emit("onPointerLeft", penEvent(pen ? *pen : pointer::pen(), origin));
}

void Canvas::gestureEvents(Frame& frame, ImVec2 origin, bool hovered) {
    const double s = static_cast<double>(dpiScale());
    // The system's pinch (a trackpad), over the canvas: with onGesture it is the canvas's, not a zoomable view's
    // around it.
    if (const float pinch = pointer::pinchScale(); pinch != 1.0f && hovered) {
        if (frame.node().has("onGesture")) touch::claimPinch();
        const ImVec2 m = ImGui::GetMousePos();
        emit("onGesture", GestureEvent{.x = static_cast<double>(m.x - origin.x) / s,
                                       .y = static_cast<double>(m.y - origin.y) / s,
                                       .scale = static_cast<double>(pinch),
                                       .fingers = 2});
    }
    if (m_fingers.size() < 2) {
        m_gestureFingers = 0;
        return;
    }
    // The fingers on the canvas, where they are now.
    const std::span<const pointer::Finger> down = pointer::fingers();
    std::vector<ImVec2> at;
    at.reserve(m_fingers.size());
    for (const Touching& finger : m_fingers)
        if (const auto it = std::ranges::find(down, finger.press, &pointer::Finger::press); it != down.end())
            at.push_back(pointer::toImGui(it->x, it->y));
    if (at.size() < 2) {
        m_gestureFingers = 0;
        return;
    }
    ImVec2 center{0.0f, 0.0f};
    for (const ImVec2& a : at)
        center = {center.x + a.x, center.y + a.y};
    const float count = static_cast<float>(at.size());
    center = {center.x / count, center.y / count};
    float span = 0.0f;
    for (const ImVec2& a : at)
        span += std::hypot(a.x - center.x, a.y - center.y);
    span /= count;
    constexpr float degrees = 180.0f / std::numbers::pi_v<float>;
    const float angle = std::atan2(at[1].y - at[0].y, at[1].x - at[0].x) * degrees;
    // The same fingers as last frame: the change since. A finger more or less starts over from here.
    if (m_gestureFingers == at.size()) {
        const GestureEvent g{.x = static_cast<double>(center.x - origin.x) / s,
                             .y = static_cast<double>(center.y - origin.y) / s,
                             .scale = m_gestureSpan > 0.0f ? static_cast<double>(span / m_gestureSpan) : 1.0,
                             .rotation = angleDelta(angle, m_gestureAngle),
                             .dx = static_cast<double>(center.x - m_gestureCenter.x) / s,
                             .dy = static_cast<double>(center.y - m_gestureCenter.y) / s,
                             .fingers = static_cast<lua::Integer>(at.size())};
        if (g.scale != 1.0 || g.rotation != 0.0 || g.dx != 0.0 || g.dy != 0.0) emit("onGesture", g);
    }
    m_gestureCenter = center;
    m_gestureSpan = span;
    m_gestureAngle = angle;
    m_gestureFingers = at.size();
}

bool Canvas::animated() const { return m_animated; }
void Canvas::setAnimated(bool animated) { m_animated = animated; }

std::optional<ImVec2> Canvas::intrinsicSize(const Frame& frame, float maxWidth) {
    const float height = frame.size("height");
    if (height < 0) return std::nullopt; // fills a height known only where it renders
    return ImVec2{frame.widthIn(maxWidth), height > 0 ? height : frame.dp(200)};
}

} // namespace imlui
