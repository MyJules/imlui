// What the Engine runs an app in: the interface of a backend's window, with no third-party code. A backend is an optional
// feature (cmake/ImluiFeatures.cmake, imlui_feature's BACKEND): `gui`, an OS window with a GPU renderer
// (imlui.platform.sdl_window), and `tui`, the terminal the program was started in (imlui.features.tui.window).
// A program links the ones its build names, and the core refers to neither: it gets them from linkedFeatures().
//
// The comments describe the OS window, which has every part; the parts a backend may leave out do nothing by default.
export module imlui.platform.window;

import std;

export import imlui.platform.graphics_api;
export import imlui.platform.window_hit;

export namespace imlui::platform {

class Window {
public:
    struct Config {
        std::string title = "imlui";
        /// Initial size in unscaled units (dp at 100 %); scaled to the monitor's content scale.
        int width = 1280;
        int height = 800;
        bool vsync = true;
        bool visible = true; ///< create hidden and call show() later
        /// Whether the window, and those opened after it, take the focus when they show, maximize or go fullscreen. Off:
        /// it stays with the program the user is in.
        bool activate = true;
        /// Whether a minimized window's frames go on, laid out at the size it has when it's back (one set meanwhile
        /// too). Off (apps): nothing shows, so only timers and onFrame run. On: the UI tests' watch mode, whose window
        /// someone may minimize while the tests run.
        bool drawMinimized = false;
    };

    Window() = default;
    virtual ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    /// Starts SDL and creates the ImGui context. The OS window and its renderer come with open(): until then the
    /// title, size and icon set are kept for it, and contentScale() is the primary monitor's. Returns false (and logs
    /// why) on failure.
    virtual bool create(const Config& cfg) = 0;
    /// Creates the OS window (shown or not as the Config said) with the renderer `requested` asks for (Auto:
    /// defaultGraphicsApi()), and the ImGui backends. When that renderer can't start (no SDL_GPU driver for the GPU,
    /// no OpenGL 3.3), the window falls back to the other one (OpenGL for SDL_GPU, SDL_GPU for OpenGL) and logs a
    /// warning. Returns false (and logs why) when neither starts. Once per create().
    virtual bool open(GraphicsApi requested) = 0;
    /// Starts making the graphics device open() will ask for (`requested`, as open() takes it) on another thread, so
    /// the program loads its UI or creates the OS window meanwhile. Call it only once the renderer is known: a device for
    /// another one would be made for nothing. Only where that's safe (GpuBackend::createInBackground: Direct3D 12);
    /// nothing otherwise, nor when one is being made already. After create(), before open().
    virtual void prepareRenderer(GraphicsApi) {}
    virtual void destroy() = 0;
    /// The renderer in use and its device, as logged (`SDL_GPU direct3d12 (NVIDIA ...)`); empty before open().
    [[nodiscard]] virtual std::string rendererDescription() const { return {}; }
    /// The renderer in use (its API, the device and driver version, what was asked for and whether it fell back);
    /// nullopt before open() and after destroy().
    [[nodiscard]] virtual std::optional<RendererInfo> rendererInfo() const { return std::nullopt; }

    [[nodiscard]] virtual bool shouldClose() const = 0;
    virtual void requestClose() = 0;

    /// Called to render one complete frame (beginFrame ... endFrame) while
    /// events are being processed, e.g. during a live resize. What it throws (or the content scale callback, called
    /// from the same place) can't pass through SDL's and the OS's C frames: it is held, no refresh runs for the rest
    /// of that poll, and pollEvents() or waitEvents() rethrows it when the poll is over.
    virtual void setRefreshCallback(std::function<void()>) {}

    /// Called when the monitor content scale of the window changes (moved to
    /// another monitor, or the OS scale setting changed). Gets the new scale.
    virtual void setContentScaleCallback(std::function<void(float)>) {}

    /// What a waitEvents() call received, for the frames the loop renders after it.
    enum class Received {
        Nothing, ///< no input or window event (a timeout, a wake(), what changes nothing shown)
        Hover,   ///< only pointer motion, with no button held
        Input,   ///< input or window events (and any motion with them)
    };

    /// Waits up to `seconds` for OS events and processes them (0 = don't wait,
    /// infinity = wait until an event arrives). May render frames through the
    /// refresh callback. Says whether input or window events arrived, and whether they were only hover.
    virtual Received waitEvents(double seconds) = 0;

    /// Wakes a waitEvents() call from anywhere (thread-safe).
    virtual void wake() = 0;

    /// The app's lifecycle, as a phone's OS tells it (SDL's app events, which a desktop doesn't send).
    enum class Lifecycle {
        Background,  ///< the app left the screen; the OS may kill it from now on without another word
        Foreground,  ///< back on the screen, its surface there again
        LowMemory,   ///< the OS is short of memory: free what can be rebuilt
        Terminating, ///< the OS is ending the app (Android: the activity is destroyed); the loop's quit follows
    };
    /// Called for each lifecycle event, on the window's thread, while SDL sends it: from inside the event poll, before
    /// the poll returns. It must finish its work before it returns: on Android, SDL blocks the loop in the poll once
    /// the background event was handled, until the app is back (SDL_HINT_ANDROID_BLOCK_ON_PAUSE, on by default).
    /// What it throws is held and rethrown when the poll ends, as the refresh callback's is.
    virtual void setLifecycleCallback(std::function<void(Lifecycle)>) {}
    /// Called when the OS's light or dark mode changed (SDL_EVENT_SYSTEM_THEME_CHANGED: Windows' app mode, macOS's
    /// appearance, Android's dark theme), on the window's thread, from the event poll: the app reads the system
    /// appearance again (imlui.platform.system_appearance).
    virtual void setSystemThemeCallback(std::function<void()>) {}
    /// Called when the OS's language or regional formats changed (SDL_EVENT_LOCALE_CHANGED), on the window's thread,
    /// from the event poll: the app reads them again (imlui.platform.date_preferences).
    virtual void setLocaleCallback(std::function<void()>) {}
    /// The app is in the background: from SDL's will-enter-background event until its did-enter-foreground event (the
    /// GL context and the surface are back then); or its graphics device was lost and isn't back yet (below). Nothing is
    /// drawn or presented meanwhile (draw() and present() skip the renderer, and no refresh runs); a frame loop should
    /// render nothing.
    [[nodiscard]] virtual bool background() const { return false; }

    /// Called after the graphics device or context was lost (a driver update, a GPU reset; a GL context Android or the
    /// browser took away), between frames, before any frame on the new one: what owns textures whose pixels are only
    /// on the GPU drops them. ImGui's font textures are uploaded again by themselves. The window starts its renderer
    /// again at once, then after longer and longer pauses (recoveryPause()); after maxRecoveries tries without a lasting
    /// one, it logs an error and asks to close (shouldClose()).
    virtual void setRendererResetCallback(std::function<void()>) {}
    /// Loses the graphics device, as far as the window is concerned, and has the first `failures` tries to start it
    /// again fail. For tests and tools (native.injectDeviceLoss): between frames, after open().
    virtual void simulateDeviceLoss(int) {}
    /// The longest side in pixels of a texture the renderer can draw; 0 (not known) before open().
    [[nodiscard]] virtual int maxTextureSize() const { return 0; }
    /// Sends `event` as a phone's OS would have SDL send it: SDL's app events (will and did enter the background, or
    /// the foreground; low memory; terminating) pushed on this thread, so the event watch handles them at once
    /// (lifecycle callback, background()), then rethrows what the callback threw. For tests and tools
    /// (native.injectLifecycle): between frames, after open().
    virtual void simulateLifecycle(Lifecycle) {}

    [[nodiscard]] virtual bool minimized() const { return false; }
    [[nodiscard]] virtual bool maximized() const { return false; }
    /// The window fills its monitor (setFullscreen).
    [[nodiscard]] virtual bool fullscreen() const { return false; }
    /// The window has the keyboard focus (it is the active window).
    [[nodiscard]] virtual bool focused() const { return true; }
    /// Minimizes, maximizes or restores the window (from minimized or maximized). Nothing before open().
    virtual void minimize() {}
    virtual void maximize() {}
    virtual void restore() {}
    /// Puts the window in fullscreen (borderless, the monitor's desktop mode: no mode change) or back to how it was
    /// before (its size, maximized or not). Nothing before open().
    virtual void setFullscreen(bool) {}
    /// The window's size in window coordinates (pixels on Windows, points on macOS); {0, 0} before open().
    [[nodiscard]] virtual std::pair<int, int> size() const = 0;

    /// Whether the OS window has the system title bar and frame (the default). Off, it opens borderless, still
    /// resizable (SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE): the app draws its own title bar, and the hit test
    /// (setHitTest) tells the OS where its edges and drag areas are, so the window moves, snaps, maximizes and resizes
    /// as one with a frame. On Windows 11 it keeps the frame's shadow and rounded corners (DWM). Taken by open(): set
    /// it before; a later change applies to the next open().
    virtual void setTitleBar(bool) {}
    /// What open() made the window with: true before open().
    [[nodiscard]] virtual bool titleBar() const { return true; }
    /// What the OS asks of each point of a window without a title bar (see setTitleBar): `fn(x, y)`, in window
    /// coordinates. Called from inside the event pump (also inside the OS's modal move and size loops), so it may
    /// only read what the last frame left; an exception it throws counts as WindowHit::Normal. Without one, the
    /// whole window is the app's: it can't be moved or resized by the user. Set before open() or after.
    virtual void setHitTest(std::function<WindowHit(float x, float y)>) {}
    /// Without the title bar: a left press at (`x`, `y`) (window coordinates) that the hit test left to the app goes on
    /// as a press on a title bar there: the OS moves the window from that point, and snaps it, until the button is
    /// released. Nothing when it is up already, with the system title bar, fullscreen, or outside Windows.
    virtual void dragFromPress(float, float) {}

    /// Starts a new ImGui frame.
    virtual void beginFrame() = 0;

    /// Ends the ImGui frame and draws it over a cleared background into the back buffer, without presenting it: a
    /// frame drawn again before it is shown (beginFrame() ... draw() once more) replaces it.
    virtual void draw(float r, float g, float b) = 0;
    /// Shows the last frame draw() drew.
    virtual void present() = 0;
    /// Reads back the main window's next frame that present() shows (FrameCapture: its framebuffer's pixels) and calls
    /// `done` with it from inside that present(); a later call replaces one that hasn't run. Before open() it waits for
    /// the renderer that opens (a script asks while it loads); one that can't read frames back calls `done` with an
    /// error at once.
    virtual void captureNextFrame(std::function<void(FrameCapture)> done);
    /// The framebuffer size in pixels.
    [[nodiscard]] virtual std::pair<int, int> framebufferSize() const = 0;

    virtual void setTitle(const std::string& title) = 0;
    /// Sets the window's icon (title bar, task bar, Alt+Tab): `width` x `height` RGBA pixels, 8 bits per channel, rows
    /// top to bottom, straight alpha (DecodedImage's layout). The OS scales it to the sizes it shows. The icon it has
    /// already isn't set again, and none can be taken away. Returns false (and logs why) when the OS rejects it or the
    /// sizes don't match. Android has no window icon: a no-op there (true for valid sizes).
    virtual bool setIcon(std::span<const std::uint8_t>, int, int) { return true; }
    /// Colors the OS title bar (sRGB, 0..1) to match the app: on Windows 10 (20H1+) a dark `background` switches
    /// the title bar to dark mode; Windows 11 also takes both colors exactly. Calls with unchanged colors do
    /// nothing; other platforms ignore it.
    virtual void setTitleBarColors(std::array<float, 3>, std::array<float, 3>) {}
    /// Sets the size in unscaled units (dp at 100 %): multiplied by the content scale, which is in screen coordinates
    /// (pixels on Windows, points on macOS).
    virtual void setScaledSize(int, int) {}
    /// The size in setScaledSize's units (dp at 100 %): size() divided by the content scale, rounded.
    [[nodiscard]] virtual std::pair<int, int> scaledSize() const { return size(); }
    virtual void show() {}
    /// Centers the window on the primary monitor.
    virtual void center() {}
    /// Keeps the window (with its decorations) inside the work area (the monitor minus task bars and docks)
    /// of the monitor it overlaps most: shrinks it if it's larger, then moves it left/up if it extends past
    /// the right or bottom edge (and right/down if it starts before the left or top edge).
    virtual void keepInWorkArea() {}

    /// Multi-viewports: ImGui windows dragged out of the app window become OS windows of their own (ImGui's
    /// ImGuiConfigFlags_ViewportsEnable). Off by default. Applied at the next beginFrame(), except at the second
    /// frame, which ImGui doesn't allow to turn it on (then at the third): set it before the first frame to have it
    /// from the start.
    virtual void setViewports(bool) {}
    /// Docking: ImGui windows dock into dock spaces and onto each other (ImGuiConfigFlags_DockingEnable). Off by
    /// default. Applied at the next beginFrame().
    virtual void setDocking(bool) {}

    /// Current monitor content scale (DPI factor) of the window, in screen coordinates: ImGui's units, so the factor
    /// dp() needs. SDL's window display scale without the pixel density (which ImGui applies itself, as its
    /// framebuffer scale, and rasterizes fonts at): 1.5 at 150 % Windows scaling, 1 on a Retina Mac (density 2).
    [[nodiscard]] virtual float contentScale() const { return 1.0f; }
    /// Insets from the window's edges.
    struct Insets {
        float top = 0.0f, right = 0.0f, bottom = 0.0f, left = 0.0f;
    };
    /// The safe area's insets in window coordinates (ImGui's units): how far the system bars (a phone's status bar,
    /// navigation or gesture bar) and the display cutout reach into the window, from SDL_GetWindowSafeArea
    /// (in a browser from the page). All 0 on a desktop and before open(). Kept up to date from
    /// SDL_EVENT_WINDOW_SAFE_AREA_CHANGED and every resize (rotation); a change wakes the frame loop.
    [[nodiscard]] virtual Insets safeArea() const { return {}; }

    /// The refresh rate in Hz of the monitor the window overlaps most (the primary one when it overlaps none); 0 when
    /// it isn't known. Looked up again only after the window moved or was resized, or the monitors changed.
    [[nodiscard]] virtual int refreshRate() { return 0; }
};

/// What a person did at a backend that shows characters, as a CharacterWatch is asked about it.
struct CharacterInput {
    enum class Kind {
        Key,     ///< `what` is its name: "Escape", "Enter", "C"
        Text,    ///< `what` is the characters, typed (a space is one) or pasted
        Pointer, ///< the mouse moved, a button, the wheel
    };
    Kind kind = Kind::Key;
    std::string_view what{}; ///< while the call lasts
    bool ctrl = false, shift = false, alt = false;
};

/// Who watches a window that shows characters: the UI tests' watch mode. Main thread only. A watched window leaves
/// Ctrl+C to it: one nothing in the app takes doesn't close the app.
struct CharacterWatch {
    /// Asked about a person's input before the app gets it: false keeps it from the app. Injected input never comes
    /// here.
    std::function<bool(const CharacterInput&)> input{};
    /// Called for every frame the app draws, while ImGui::GetDrawData() holds it.
    std::function<void()> drawn{};
    /// The app's size in dp, when it isn't the window's: shown from the top left corner, as much as fits. 0: the
    /// window's.
    int width = 0, height = 0;
    /// Set by the window before each frame: how much of the app it shows (dp).
    int shownWidth = 0, shownHeight = 0;
};

/// What a backend that shows characters has for the UI tests: how it shows a frame drawn without its window, and a way
/// to watch its window.
struct CharacterScreen {
    float cellWidth = 0.0f, cellHeight = 0.0f; ///< a cell in dp
    int columns = 0, rows = 0;                 ///< the size to test at, unless another is asked for
    /// Gives the ImGui context the backend's fonts, as Window::create() does.
    void (*useFonts)() = nullptr;
    /// What each cell of the frame in ImGui::GetDrawData() shows, row after row: a character in UTF-8, nothing for the
    /// right half of a wide one.
    std::vector<std::string> (*cells)(int columns, int rows) = nullptr;
    /// Has `watch` watch the window, the open one or the next: until another does, or null. Not owned.
    void (*watch)(CharacterWatch* watch) = nullptr;
    /// What to print (copied, 1 KB at most) if the process dies while its window has the terminal: a crash, an exit.
    /// Forgotten when the window closes; empty: nothing.
    void (*lastWords)(std::string_view text) = nullptr;
};

/// A backend as its feature gives it to the programs that link it (linkedBackends()).
struct Backend {
    std::string_view name; ///< what FEATURES names
    std::unique_ptr<Window> (*makeWindow)() = nullptr;
    /// The skin its windows draw with, whatever design the theme names; empty: the theme's. For a backend that shows
    /// something else than pixels.
    std::string_view design{};
    const CharacterScreen* characters = nullptr; ///< null: its window has pixels
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

Window::~Window() = default;

void Window::captureNextFrame(std::function<void(FrameCapture)> done) {
    if (done) done(FrameCapture::failed("this backend has no pixels to read back"));
}

} // namespace imlui::platform
