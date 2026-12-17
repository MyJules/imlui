// WindowObject: the app window as scripts see it, the `window` object (`ui.window`): its size in dp, the zoom,
// whether it is maximized, fullscreen or focused, its normal size, and minimize, restore and close. A singleton of
// imlui's own (TypeRegistry::registerOwnSingleton), which the host (the Engine, the test harness) owns and registers
// with the hooks its `imlui.native` has: the zoom and the window size go through NativeHooks, the rest through
// imlui.ui.window_controls, which TitleBar's caption buttons use too.
//
// A write takes effect after the current frame, as the host applies it; until then the property reads what was
// written (the pending value), so `window.maximized = not window.maximized` twice in a handler leaves the window as it
// was, and a two-way bind reads back what it wrote. Several writes in one frame are one change (`window.width = 800;
// window.height = 600` is one resize). The host calls frameBegan() at the start of every frame, which notifies
// (`on<Name>Changed`) each property whose value changed since the last frame: what a script wrote, once applied, and
// what the user or the OS did (Win+Up, an edge dragged, the focus). Nothing is polled between frames, and the
// changes ask for no frame: the one that begins shows them.
// Main thread only.
export module imlui.lua.window_object;

import std;

import imgui;
import imlui.lua.native;
import imlui.theme.dpi;
import imlui.types.script_object;
import imlui.types.type_builder;
import imlui.ui.window_controls;

export namespace imlui::luaui {

class WindowObject final : public ScriptObject {
public:
    /// `hooks` are the host's (its imlui.native's) and must outlive this object.
    explicit WindowObject(NativeHooks& hooks);

    static void declare(TypeBuilder<WindowObject>& type);

    /// The start of a frame, once the host has set the window's state (setWindowState), applied the zoom and begun
    /// ImGui's frame: notifies each property that changed since the last call. The first call only takes note.
    void frameBegan();

    [[nodiscard]] float width() const;  ///< dp, the layout's: pixels / dpiScale()
    void setWidth(float width);
    [[nodiscard]] float height() const; ///< dp, the layout's
    void setHeight(float height);
    [[nodiscard]] float zoom() const;
    void setZoom(float zoom);
    [[nodiscard]] bool maximized() const;
    void setMaximized(bool maximized);
    [[nodiscard]] bool fullscreen() const;
    void setFullscreen(bool fullscreen);
    [[nodiscard]] bool focused() const;
    [[nodiscard]] int normalWidth() const;  ///< dp at 100 % zoom (ApplicationWindow's width)
    [[nodiscard]] int normalHeight() const; ///< dp at 100 % zoom

    void close();
    void minimize();
    void restore();
    void zoomBy(int steps);

private:
    /// The properties' values as frameBegan() last saw them.
    struct Seen {
        float width = 0.0f;
        float height = 0.0f;
        float zoom = 1.0f;
        bool maximized = false;
        bool fullscreen = false;
        bool focused = true;
        int normalWidth = 0;
        int normalHeight = 0;
    };
    /// What was written since the host last took it (dp), 0 for what wasn't.
    [[nodiscard]] std::pair<float, float> pendingSize() const;
    /// The size the host is to give the window (dp): what was written, else the current one (0 before the window opens).
    [[nodiscard]] std::pair<float, float> size() const;
    void resize(float width, float height);
    /// The normal size (WindowState), or without a host the current size at 100 % zoom.
    [[nodiscard]] std::pair<int, int> normalSize() const;

    NativeHooks& m_hooks;
    std::optional<Seen> m_seen;
};

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

/// The largest window width or height, in dp: bigger than any screen and far from overflowing an int in pixels.
constexpr float maxWindowExtent = 100000.0f;

bool isExtent(float v) { return std::isfinite(v) && v > 0.0f; }

} // namespace

WindowObject::WindowObject(NativeHooks& hooks) : m_hooks{hooks} {}

void WindowObject::declare(TypeBuilder<WindowObject>& type) {
    type.doc("The app window: its size, zoom and state, and minimize, restore and close. A write takes effect after "
             "the current frame; until then the property reads what was written.")
        .property("width", &WindowObject::width, &WindowObject::setWidth, 0.0f)
        .doc("The window's width in dp, as the layout measures it (pixels / `dpiScale()`, so zooming in makes it "
             "smaller); 0 while the script first loads, before the window opens. Writing resizes the window after the frame (a value that isn't a finite positive number is "
             "ignored, one above 100000 is clamped to it).")
        .property("height", &WindowObject::height, &WindowObject::setHeight, 0.0f)
        .doc("The window's height in dp, like `width`.")
        .property("zoom", &WindowObject::zoom, &WindowObject::setZoom, 1.0f)
        .doc("The user zoom (1 = 100 %), clamped to 0.5..3. A write applies at the start of the next frame. Fixed at "
             "1 in a terminal.")
        .property("maximized", &WindowObject::maximized, &WindowObject::setMaximized, false)
        .doc("Whether the window is maximized. While fullscreen: whether it was before, which leaving fullscreen "
             "returns to. `true` maximizes it, `false` restores it, after the frame.")
        .property("fullscreen", &WindowObject::fullscreen, &WindowObject::setFullscreen, false)
        .doc("Whether the window fills its monitor (borderless, no mode change). `false` puts it back as it was, after "
             "the frame.")
        .property("focused", &WindowObject::focused)
        .doc("Whether the window has the keyboard focus (it is the active window).")
        .property("normalWidth", &WindowObject::normalWidth)
        .doc("The width a restore returns to: the window's on the last frame it was neither maximized, minimized nor "
             "fullscreen, in dp at 100 % zoom (ApplicationWindow's `width`).")
        .property("normalHeight", &WindowObject::normalHeight)
        .doc("The height a restore returns to, like `normalWidth`.")
        .method("close", &WindowObject::close)
        .doc("Closes the window as the OS's close button does: the app quits.")
        .method("minimize", &WindowObject::minimize)
        .doc("Minimizes the window, after the frame.")
        .method("restore", &WindowObject::restore)
        .doc("Restores the window from maximized or minimized to its normal size, after the frame.")
        .method("zoomBy", &WindowObject::zoomBy, {"steps"})
        .doc("Zooms `steps` presets in, or out when negative: 50, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200, 250 "
             "and 300 %.");
}

void WindowObject::frameBegan() {
    const Seen now{.width = width(),
                   .height = height(),
                   .zoom = zoom(),
                   .maximized = maximized(),
                   .fullscreen = fullscreen(),
                   .focused = focused(),
                   .normalWidth = normalWidth(),
                   .normalHeight = normalHeight()};
    const std::optional<Seen> before = std::exchange(m_seen, now);
    if (!before) return;
    if (now.width != before->width) notifyBeforeRender("width");
    if (now.height != before->height) notifyBeforeRender("height");
    if (now.zoom != before->zoom) notifyBeforeRender("zoom");
    if (now.maximized != before->maximized) notifyBeforeRender("maximized");
    if (now.fullscreen != before->fullscreen) notifyBeforeRender("fullscreen");
    if (now.focused != before->focused) notifyBeforeRender("focused");
    if (now.normalWidth != before->normalWidth) notifyBeforeRender("normalWidth");
    if (now.normalHeight != before->normalHeight) notifyBeforeRender("normalHeight");
}

std::pair<float, float> WindowObject::pendingSize() const {
    const std::optional<std::pair<float, float>> pending =
        m_hooks.pendingWindowSize ? m_hooks.pendingWindowSize() : std::nullopt;
    return pending.value_or(std::pair{0.0f, 0.0f});
}

std::pair<float, float> WindowObject::size() const {
    const auto [width, height] = pendingSize();
    const ImVec2 dp = windowSizeDp(); // negative before ImGui's first frame
    return {width > 0.0f ? width : std::max(dp.x, 0.0f), height > 0.0f ? height : std::max(dp.y, 0.0f)};
}

void WindowObject::resize(float width, float height) {
    if (m_hooks.setWindowSize)
        m_hooks.setWindowSize(std::min(width, maxWindowExtent), std::min(height, maxWindowExtent));
}

float WindowObject::width() const { return size().first; }
void WindowObject::setWidth(float width) {
    if (isExtent(width)) resize(width, pendingSize().second);
}
float WindowObject::height() const { return size().second; }
void WindowObject::setHeight(float height) {
    if (isExtent(height)) resize(pendingSize().first, height);
}

float WindowObject::zoom() const { return m_hooks.zoom ? m_hooks.zoom() : imlui::zoom(); }

void WindowObject::setZoom(float zoom) {
    if (m_hooks.setZoom)
        m_hooks.setZoom(zoom);
    else
        imlui::setZoom(zoom);
}

void WindowObject::zoomBy(int steps) { setZoom(zoomStep(zoom(), std::clamp(steps, -100, 100))); }

bool WindowObject::maximized() const { return requestedMaximized(); }
void WindowObject::setMaximized(bool maximized) {
    requestWindowAction(maximized ? WindowAction::Maximize : WindowAction::Restore);
}

bool WindowObject::fullscreen() const { return requestedFullscreen(); }
void WindowObject::setFullscreen(bool fullscreen) {
    requestWindowAction(fullscreen ? WindowAction::EnterFullscreen : WindowAction::ExitFullscreen);
}

bool WindowObject::focused() const { return windowState().focused; }

std::pair<int, int> WindowObject::normalSize() const {
    const WindowState& ws = windowState();
    if (ws.normalWidth > 0 && ws.normalHeight > 0) return {ws.normalWidth, ws.normalHeight};
    const ImVec2 dp = windowSizeDp();
    const float toUnzoomed = dpiScale() / contentScale();
    return {static_cast<int>(std::lround(dp.x * toUnzoomed)), static_cast<int>(std::lround(dp.y * toUnzoomed))};
}

int WindowObject::normalWidth() const { return normalSize().first; }
int WindowObject::normalHeight() const { return normalSize().second; }

void WindowObject::close() { requestWindowAction(WindowAction::Close); }
void WindowObject::minimize() { requestWindowAction(WindowAction::Minimize); }
void WindowObject::restore() { requestWindowAction(WindowAction::Restore); }

} // namespace imlui::luaui
