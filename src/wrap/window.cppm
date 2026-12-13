// Module wrapper around SDL3 and the ImGui platform backend, with a renderer behind platform::RenderBackend: OpenGL 3.3
// (imlui.platform.opengl_backend) or SDL_GPU (imlui.platform.gpu_backend).
//
// Exposes a single `imlui::platform::Window` class: create a native window
// with an ImGui context, and drive the frame loop. No SDL / GL / GPU types leak
// out of this module.
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#endif
// The app keeps its own plain main(): SDL_main.h must not rename it (macros don't leave a module anyway); SDL_SetMainReady
// below says SDL's startup was done.
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#if defined(_WIN32)
// The native window handle, for the title bar colors (DwmSetWindowAttribute).
#include <windows.h>
#include <commctrl.h> // SetWindowSubclass: a maximized borderless window's client area (maximizedFrameProc)
#include <dwmapi.h>
#include <shellapi.h> // SHAppBarMessage: an auto-hiding taskbar's edge
#endif
#include "imgui.h"
#include "imgui_impl_sdl3.h"

export module imlui.platform.window;

import std;

import imlui.log;
import imlui.platform.startup;
import imlui.platform.system_appearance;
import imlui.platform.gpu_backend;
export import imlui.platform.graphics_api;
import imlui.platform.opengl_backend;
import imlui.platform.clipboard;
import imlui.platform.drop_events;
import imlui.platform.pointer_events;
import imlui.platform.render_backend;
import imlui.platform.text_input;
import imlui.platform.web_page;
export import imlui.platform.window_hit;
import imlui.platform.window_icon;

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
    };

    Window() = default;
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    /// Starts SDL and creates the ImGui context. The OS window and its renderer come with open(): until then the
    /// title, size and icon set are kept for it, and contentScale() is the primary monitor's. Returns false (and logs
    /// why) on failure.
    bool create(const Config& cfg);
    /// Creates the OS window (shown or not as the Config said) with the renderer `requested` asks for (Auto:
    /// defaultGraphicsApi()), and the ImGui backends. When that renderer can't start (no SDL_GPU driver for the GPU,
    /// no OpenGL 3.3), the window falls back to the other one (OpenGL for SDL_GPU, SDL_GPU for OpenGL) and logs a
    /// warning. Returns false (and logs why) when neither starts. Once per create().
    bool open(GraphicsApi requested);
    /// Starts making the graphics device open() will ask for (`requested`, as open() takes it) on another thread, so
    /// the program loads its UI or creates the OS window meanwhile. Call it only once the renderer is known: a device for
    /// another one would be made for nothing. Only where that's safe (GpuBackend::createInBackground: Direct3D 12);
    /// nothing otherwise, nor when one is being made already. After create(), before open().
    void prepareRenderer(GraphicsApi requested);
    void destroy();
    /// The renderer in use and its device, as logged (`SDL_GPU direct3d12 (NVIDIA ...)`); empty before open().
    [[nodiscard]] std::string rendererDescription() const;
    /// The renderer in use (its API, the device and driver version, what was asked for and whether it fell back);
    /// nullopt before open() and after destroy().
    [[nodiscard]] std::optional<RendererInfo> rendererInfo() const;

    [[nodiscard]] bool shouldClose() const;
    void requestClose();

    /// Called to render one complete frame (beginFrame ... endFrame) while
    /// events are being processed, e.g. during a live resize. What it throws (or the content scale callback, called
    /// from the same place) can't pass through SDL's and the OS's C frames: it is held, no refresh runs for the rest
    /// of that poll, and pollEvents() or waitEvents() rethrows it when the poll is over.
    void setRefreshCallback(std::function<void()> fn);

    /// Called when the monitor content scale of the window changes (moved to
    /// another monitor, or the OS scale setting changed). Gets the new scale.
    void setContentScaleCallback(std::function<void(float)> fn);

    /// Processes OS events. May render frames through the refresh callback.
    void pollEvents();

    /// Waits up to `seconds` for OS events and processes them (0 = don't wait,
    /// infinity = wait until an event arrives). May render frames through the
    /// refresh callback. Returns true if input or window events arrived.
    bool waitEvents(double seconds);

    /// Wakes a waitEvents() call from anywhere (thread-safe).
    static void postEmptyEvent();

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
    void setLifecycleCallback(std::function<void(Lifecycle)> fn);
    /// Called when the OS's light or dark mode changed (SDL_EVENT_SYSTEM_THEME_CHANGED: Windows' app mode, macOS's
    /// appearance, Android's dark theme), on the window's thread, from the event poll: the app reads the system
    /// appearance again (imlui.platform.system_appearance).
    void setSystemThemeCallback(std::function<void()> fn);
    /// Called when the OS's language or regional formats changed (SDL_EVENT_LOCALE_CHANGED), on the window's thread,
    /// from the event poll: the app reads them again (imlui.platform.date_preferences).
    void setLocaleCallback(std::function<void()> fn);
    /// The app is in the background: from SDL's will-enter-background event until its did-enter-foreground event (the
    /// GL context and the surface are back then); or its graphics device was lost and isn't back yet (below). Nothing is
    /// drawn or presented meanwhile (draw() and present() skip the renderer, and no refresh runs); a frame loop should
    /// render nothing.
    [[nodiscard]] bool background() const;

    /// Called after the graphics device or context was lost (a driver update, a GPU reset; a GL context Android or the
    /// browser took away), between frames, before any frame on the new one: what owns textures whose pixels are only
    /// on the GPU drops them. ImGui's font textures are uploaded again by themselves. The window starts its renderer
    /// again at once, then after longer and longer pauses (recoveryPause()); after maxRecoveries tries without a lasting
    /// one, it logs an error and asks to close (shouldClose()).
    void setRendererResetCallback(std::function<void()> fn);
    static constexpr int maxRecoveries = 7;
    /// The pause before try number `tries` + 1: none before the first, then 0.25 s, doubling up to 4 s.
    [[nodiscard]] static std::chrono::milliseconds recoveryPause(int tries);
    /// Loses the graphics device, as far as the window is concerned, and has the first `failures` tries to start it
    /// again fail. For tests and tools (native.injectDeviceLoss): between frames, after open().
    void simulateDeviceLoss(int failures = 0);
    /// The longest side in pixels of a texture the renderer can draw; 0 (not known) before open().
    [[nodiscard]] int maxTextureSize() const;
    /// Sends `event` as a phone's OS would have SDL send it: SDL's app events (will and did enter the background, or
    /// the foreground; low memory; terminating) pushed on this thread, so the event watch handles them at once
    /// (lifecycle callback, background()), then rethrows what the callback threw. For tests and tools
    /// (native.injectLifecycle): between frames, after open().
    void simulateLifecycle(Lifecycle event);
    /// How many event polls since create() paused vsync for a live resize (refreshDuringEvents): each switches the
    /// renderer's vsync off and on again, which on SDL_GPU rebuilds the swapchain twice. For tests.
    [[nodiscard]] int vsyncPauses() const;

    [[nodiscard]] bool minimized() const;
    [[nodiscard]] bool maximized() const;
    /// The window fills its monitor (setFullscreen).
    [[nodiscard]] bool fullscreen() const;
    /// The window has the keyboard focus (it is the active window).
    [[nodiscard]] bool focused() const;
    /// Minimizes, maximizes or restores the window (from minimized or maximized). Nothing before open().
    void minimize();
    void maximize();
    void restore();
    /// Puts the window in fullscreen (borderless, the monitor's desktop mode: no mode change) or back to how it was
    /// before (its size, maximized or not). Nothing before open().
    void setFullscreen(bool on);
    /// The window's size in window coordinates (pixels on Windows, points on macOS); {0, 0} before open().
    [[nodiscard]] std::pair<int, int> size() const;

    /// Whether the OS window has the system title bar and frame (the default). Off, it opens borderless, still
    /// resizable (SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE): the app draws its own title bar, and the hit test
    /// (setHitTest) tells the OS where its edges and drag areas are, so the window moves, snaps, maximizes and resizes
    /// as one with a frame. On Windows 11 it keeps the frame's shadow and rounded corners (DWM). Taken by open(): set
    /// it before; a later change applies to the next open().
    void setTitleBar(bool on);
    /// What open() made the window with: true before open().
    [[nodiscard]] bool titleBar() const;
    /// What the OS asks of each point of a window without a title bar (see setTitleBar): `fn(x, y)`, in window
    /// coordinates. Called from inside the event pump (also inside the OS's modal move and size loops), so it may
    /// only read what the last frame left; an exception it throws counts as WindowHit::Normal. Without one, the
    /// whole window is the app's: it can't be moved or resized by the user. Set before open() or after.
    void setHitTest(std::function<WindowHit(float x, float y)> fn);
    /// Without the title bar: a left press at (`x`, `y`) (window coordinates) that the hit test left to the app goes on
    /// as a press on a title bar there: the OS moves the window from that point, and snaps it, until the button is
    /// released. Nothing when it is up already, with the system title bar, fullscreen, or outside Windows.
    void dragFromPress(float x, float y);

    /// Starts a new ImGui frame.
    void beginFrame();

    /// Renders the ImGui frame over a cleared background and presents it (draw(), then present()).
    void endFrame(float r, float g, float b);
    /// Ends the ImGui frame and draws it over a cleared background into the back buffer, without presenting it: a
    /// frame drawn again before it is shown (beginFrame() ... draw() once more) replaces it.
    void draw(float r, float g, float b);
    /// Shows the last frame draw() drew.
    void present();
    /// Reads back the main window's next frame that present() shows (FrameCapture: its framebuffer's pixels) and calls
    /// `done` with it from inside that present(); a later call replaces one that hasn't run. Before open() it waits for
    /// the renderer that opens (a script asks while it loads); one that can't read frames back calls `done` with an
    /// error at once.
    void captureNextFrame(std::function<void(FrameCapture)> done);
    /// The framebuffer size in pixels.
    [[nodiscard]] std::pair<int, int> framebufferSize() const;

    void setTitle(const std::string& title);
    /// Sets the window's icon (title bar, task bar, Alt+Tab): `width` x `height` RGBA pixels, 8 bits per channel, rows
    /// top to bottom, straight alpha (DecodedImage's layout). The OS scales it to the sizes it shows. The icon it has
    /// already isn't set again, and none can be taken away. Returns false (and logs why) when the OS rejects it or the
    /// sizes don't match. Android has no window icon: a no-op there (true for valid sizes).
    bool setIcon(std::span<const std::uint8_t> rgba, int width, int height);
    /// Colors the OS title bar (sRGB, 0..1) to match the app: on Windows 10 (20H1+) a dark `background` switches
    /// the title bar to dark mode; Windows 11 also takes both colors exactly. Calls with unchanged colors do
    /// nothing; other platforms ignore it.
    void setTitleBarColors(std::array<float, 3> background, std::array<float, 3> text);
    /// On Android, setTitleBarColors() asks the activity for the system bars' icons that suit `background`: SDL's
    /// SDL_SendAndroidMessage(androidSystemBarsCommand, light), where `light` is 1 for a light background (dark icons)
    /// and 0 for a dark one, sent when it changes. imlui's activity (ImluiActivity, android/java) applies it in
    /// onUnhandledMessage (WindowInsetsController.setSystemBarsAppearance) as its COMMAND_SYSTEM_BARS, the same number
    /// (the test android.constants checks); an activity that doesn't know it logs it and goes on.
    static constexpr std::uint32_t androidSystemBarsCommand = 0x8100;
    /// Sets the size in screen coordinates.
    void setSize(int w, int h);
    /// Sets the size in unscaled units (dp at 100 %): multiplied by the content scale, which is in screen coordinates
    /// (pixels on Windows, points on macOS).
    void setScaledSize(int w, int h);
    /// The size in setScaledSize's units (dp at 100 %): size() divided by the content scale, rounded.
    [[nodiscard]] std::pair<int, int> scaledSize() const;
    void show();
    /// Centers the window on the primary monitor.
    void center();
    /// Keeps the window (with its decorations) inside the work area (the monitor minus task bars and docks)
    /// of the monitor it overlaps most: shrinks it if it's larger, then moves it left/up if it extends past
    /// the right or bottom edge (and right/down if it starts before the left or top edge).
    void keepInWorkArea();

    /// Multi-viewports: ImGui windows dragged out of the app window become OS windows of their own (ImGui's
    /// ImGuiConfigFlags_ViewportsEnable). Off by default. Applied at the next beginFrame(), except at the second
    /// frame, which ImGui doesn't allow to turn it on (then at the third): set it before the first frame to have it
    /// from the start.
    void setViewports(bool on);
    [[nodiscard]] bool viewports() const;
    /// Docking: ImGui windows dock into dock spaces and onto each other (ImGuiConfigFlags_DockingEnable). Off by
    /// default. Applied at the next beginFrame().
    void setDocking(bool on);
    [[nodiscard]] bool docking() const;

    /// Current monitor content scale (DPI factor) of the window, in screen coordinates: ImGui's units, so the factor
    /// dp() needs. SDL's window display scale without the pixel density (which ImGui applies itself, as its
    /// framebuffer scale, and rasterizes fonts at): 1.5 at 150 % Windows scaling, 1 on a Retina Mac (density 2).
    [[nodiscard]] float contentScale() const;
    /// Insets from the window's edges.
    struct Insets {
        float top = 0.0f, right = 0.0f, bottom = 0.0f, left = 0.0f;
    };
    /// The safe area's insets in window coordinates (ImGui's units): how far the system bars (a phone's status bar,
    /// navigation or gesture bar) and the display cutout reach into the window, from SDL_GetWindowSafeArea
    /// (in a browser from the page). All 0 on a desktop and before open(). Kept up to date from
    /// SDL_EVENT_WINDOW_SAFE_AREA_CHANGED and every resize (rotation); a change wakes the frame loop.
    [[nodiscard]] Insets safeArea() const;

    /// The refresh rate in Hz of the monitor the window overlaps most (the primary one when it overlaps none); 0 when
    /// it isn't known. Looked up again only after the window moved or was resized, or the monitors changed.
    [[nodiscard]] int refreshRate();

private:
    /// `resized`: called for a new framebuffer size (else for a repaint the OS asked for).
    void refreshDuringEvents(bool resized);
    /// SDL's event watch: sees each event as it's sent, also from inside the OS's modal loops (a live resize).
    static bool watchEvent(void* self, SDL_Event* event);
    /// watchEvent() for an event about the main window or the displays; may throw (the callbacks).
    void watchMainEvent(const SDL_Event& event);
    /// An event taken from the queue: to ImGui, and the window's own state.
    void handleEvent(const SDL_Event& event);
    /// One of SDL's app events, on the window's thread: background(), then the lifecycle callback; may throw.
    void onAppEvent(std::uint32_t type);
    /// The app events SDL sent on another thread (m_foreignAppEvents), handled now on the window's.
    void runForeignAppEvents();
    /// The renderer's device or context is gone, for the `reason` logged: recoverRenderer() follows between frames.
    void loseRenderer(std::string_view reason);
    /// Starts a lost renderer again when it's time to (outside a poll, in the foreground, the pause over).
    void recoverRenderer();
    /// How long until recoverRenderer() has something to do, in seconds: infinity when only an event brings that about.
    [[nodiscard]] double secondsUntilRecovery() const;
    /// After an event poll: resumes vsync (refreshDuringEvents) and forgets the frames it presented.
    void endPoll();
    /// endPoll(), then rethrows what a callback threw inside the event watch (m_eventError), if anything.
    void finishPoll();
    void onContentScale(float scale);
    /// Reads the safe area again (SDL_GetWindowSafeArea) into m_safeArea; true when it changed.
    bool updateSafeArea();
    /// The event is about the app's own window (not a secondary viewport's, and not about no window at all).
    [[nodiscard]] bool isMainWindowEvent(const SDL_Event& event) const;
    /// Makes the renderer for `api` (into `backend`), creates the OS window for it and attaches it. False (the window
    /// gone again, `backend` null when it couldn't be made) when it can't.
    bool openWith(GraphicsApi api, std::unique_ptr<RenderBackend>& backend);
    /// A renderer for `api` (OpenGL, or an SDL_GPU device: null when SDL can't make one).
    [[nodiscard]] std::unique_ptr<RenderBackend> makeBackend(GraphicsApi api);
    /// The device prepareRenderer() started, for the API it resolved to (or invalid).
    std::future<GpuBackend::Background> m_prepared;
    GraphicsApi m_preparedFor = GraphicsApi::Auto;
    /// Waits for the device prepareRenderer() started: for `api` it is returned, else thrown away (null).
    std::unique_ptr<GpuBackend> takePrepared(GraphicsApi api);

    std::function<void()> m_refresh;
    bool m_viewports = false;
    bool m_docking = false;
    int m_secondaryWindows = 0; ///< OS windows of ImGui windows dragged out, as last logged
    std::function<void(float)> m_onContentScale;
    std::function<void(Lifecycle)> m_onLifecycle;
    std::function<void()> m_onSystemTheme;
    std::function<void()> m_onLocale;
    bool m_background = false; ///< background()
    /// App events SDL sent on another thread than the window's (SDL 3 sends them on the thread that pumps the events,
    /// so none is expected): kept for the next poll's end, the loop woken. At most a few.
    std::mutex m_foreignMutex;
    std::vector<std::uint32_t> m_foreignAppEvents;
    bool m_inPoll = false, m_inRefresh = false;
    /// What a callback threw inside watchEvent(), which SDL (and on Windows the OS's modal loop) called: held there,
    /// rethrown by finishPoll() once the poll returned to this code.
    std::exception_ptr m_eventError;
    bool m_vsync = true;
    /// Vsync is off for the rest of this event poll: while a live resize renders frames from inside it.
    bool m_vsyncPaused = false;
    int m_vsyncPauses = 0; ///< vsyncPauses()
    /// The framebuffer size of the last frame presented from inside this event poll (a refresh after a resize
    /// already shows that size: not rendered again), or none.
    std::optional<std::pair<int, int>> m_presentedInPoll;
    bool m_hadEvents = false;
    bool m_shouldClose = false;
    SDL_Window* m_window = nullptr;
    std::unique_ptr<RenderBackend> m_backend;
    std::function<void(FrameCapture)> m_pendingCapture; ///< captureNextFrame() before open(): given to its renderer
    bool m_attached = false;    ///< m_backend is attached to m_window: not while a lost renderer fails to start again
    bool m_lost = false;        ///< the device or context was lost: the next recoverRenderer() starts another
    bool m_contextGone = false; ///< and only the browser can give it back (SDL_EVENT_RENDER_DEVICE_RESET follows)
    int m_recoveries = 0;       ///< tries to start the renderer again, until one lasts (loseRenderer(), onAppEvent())
    std::chrono::steady_clock::time_point m_lastRecovery;
    int m_simulatedFailures = 0; ///< simulateDeviceLoss()'s
    std::function<void()> m_onRendererReset;
    GraphicsApi m_requested = GraphicsApi::Auto; ///< what open() was asked for, for rendererInfo()
    bool m_fellBack = false;                     ///< open() took the fallback renderer, for rendererInfo()
    bool m_sdlInitialized = false;
    bool m_watching = false;
    /// The thread the window was opened on, which runs the frame loop: the only one watchEvent() acts on.
    SDL_ThreadID m_thread = 0;
    bool m_imguiReady = false; ///< the ImGui context exists
    bool m_visible = true;     ///< Config::visible, for open()
    /// The window's size in screen coordinates, set before open() (Config's, setSize, setScaledSize).
    std::pair<int, int> m_size{1, 1};
    std::optional<std::tuple<std::vector<std::uint8_t>, int, int>> m_icon; ///< set before open(): RGBA, width, height
    WindowIcon m_windowIcon;                                               ///< the open window's
    float m_scale = 1.0f;
    Insets m_safeArea;                ///< safeArea(), window coordinates
    std::optional<int> m_refreshRate; ///< refreshRate(), until the window moves or the monitors change
    std::string m_title;
    std::optional<std::pair<std::array<float, 3>, std::array<float, 3>>> m_titleBarColors;
    std::optional<bool> m_titleBarDark; ///< the dark mode last set on the title bar
    bool m_titleBar = true;             ///< setTitleBar(): for the next open()
    bool m_openedTitleBar = true;       ///< what the open window was made with
    /// setHitTest()'s function; SDL's callback holds its address (stable: a member of this window).
    std::function<WindowHit(float, float)> m_hitTest;
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

/// The user event postEmptyEvent() pushes (SDL_RegisterEvents), 0 while SDL isn't initialized: a post then does nothing.
std::atomic<std::uint32_t> wakeEventType{0};
/// Held by a post from reading wakeEventType until SDL_PushEvent returns, and by destroy() while it clears the type:
/// once destroy() has cleared it, no post is still inside SDL, so SDL_Quit() can't tear SDL down under a worker's push.
std::mutex wakeMutex;
/// A wake event is in the queue: further posts don't add another one (a burst of posts from workers wakes the loop
/// once, and can't fill SDL's queue). Cleared when the loop takes the event.
std::atomic<bool> wakePending{false};

/// A renderer started again and not lost for this long, whether it drew or the app was idle, counts as recovered: the
/// next loss starts from zero.
constexpr std::chrono::seconds recoveredAfter{10};

/// Both renderers update textures and draw large meshes. Said when neither has started (or a lost one isn't back):
/// ImGui builds the fonts for a renderer that does, and may not change its mind.
void promiseTextures() {
    ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
}

/// SDL's log lines (warnings and errors only, by SDL's default priorities) go to imlui's log, tagged `[sdl]`.
void logSdl(void*, int, SDL_LogPriority priority, const char* message) {
    log::Level level = log::Level::Info;
    switch (priority) {
    case SDL_LOG_PRIORITY_TRACE:
    case SDL_LOG_PRIORITY_VERBOSE:
    case SDL_LOG_PRIORITY_DEBUG: level = log::Level::Debug; break;
    case SDL_LOG_PRIORITY_INFO: level = log::Level::Info; break;
    case SDL_LOG_PRIORITY_WARN: level = log::Level::Warn; break;
    case SDL_LOG_PRIORITY_ERROR: level = log::Level::Error; break;
    case SDL_LOG_PRIORITY_CRITICAL: level = log::Level::Critical; break;
    default: break;
    }
    log::write(level, message ? message : "", "sdl");
}

/// The window's content scale in screen coordinates (contentScale()): SDL's display scale is the content scale times
/// the pixel density (2 on a Retina display, where screen coordinates are points), and ImGui works in screen
/// coordinates with the density as its framebuffer scale, so the density must not count twice. 1 when SDL can't tell.
float contentScaleOf(SDL_Window* window) {
    const float display = SDL_GetWindowDisplayScale(window);
    const float density = SDL_GetWindowPixelDensity(window);
    const float scale = display > 0.0f && density > 0.0f ? display / density : 0.0f;
    return scale > 0.0f ? scale : 1.0f;
}

/// SDL's app events: sent only to the event watches (SDL_SendAppEvent queues none), from the thread that pumps the
/// events (Android: SDL's thread, the frame loop's, from Android_PumpEvents; iOS: the main thread).
bool isAppEvent(std::uint32_t type) {
    switch (type) {
    case SDL_EVENT_TERMINATING:
    case SDL_EVENT_LOW_MEMORY:
    case SDL_EVENT_WILL_ENTER_BACKGROUND:
    case SDL_EVENT_DID_ENTER_BACKGROUND:
    case SDL_EVENT_WILL_ENTER_FOREGROUND:
    case SDL_EVENT_DID_ENTER_FOREGROUND: return true;
    default: return false;
    }
}

/// Logs why an SDL call failed (SDL_GetError).
void logSdlError(std::string_view what) { log::write(log::Level::Error, std::format("{}: {}", what, SDL_GetError()), "sdl"); }

/// The display whose work area overlaps `window`'s frame (decorations included) most; the primary one when none does.
SDL_DisplayID displayOf(SDL_Window* window) {
    int x = 0, y = 0, w = 0, h = 0;
    SDL_GetWindowPosition(window, &x, &y);
    SDL_GetWindowSize(window, &w, &h);
    int left = 0, top = 0, right = 0, bottom = 0;
    SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&count);
    SDL_DisplayID best = SDL_GetPrimaryDisplay();
    long long bestArea = 0;
    for (int i = 0; i < count; ++i) {
        SDL_Rect area{};
        if (!SDL_GetDisplayUsableBounds(displays[i], &area)) continue;
        const long long ow = std::max(0, std::min(x + w + right, area.x + area.w) - std::max(x - left, area.x));
        const long long oh = std::max(0, std::min(y + h + bottom, area.y + area.h) - std::max(y - top, area.y));
        if (ow * oh > bestArea) {
            bestArea = ow * oh;
            best = displays[i];
        }
    }
    SDL_free(displays);
    return best;
}

/// SDL's hit test of a window without a title bar: `data` is the window's setHitTest() function. Called from C (SDL's
/// window procedure, the OS's modal loops): nothing may unwind through it.
SDL_HitTestResult hitTest(SDL_Window*, const SDL_Point* point, void* data) {
    const auto& fn = *static_cast<const std::function<WindowHit(float, float)>*>(data);
    WindowHit hit = WindowHit::Normal;
    try {
        if (fn) hit = fn(static_cast<float>(point->x), static_cast<float>(point->y));
    } catch (...) {
        hit = WindowHit::Normal;
    }
    switch (hit) {
    case WindowHit::Normal: return SDL_HITTEST_NORMAL;
    case WindowHit::Draggable: return SDL_HITTEST_DRAGGABLE;
    case WindowHit::ResizeTopLeft: return SDL_HITTEST_RESIZE_TOPLEFT;
    case WindowHit::ResizeTop: return SDL_HITTEST_RESIZE_TOP;
    case WindowHit::ResizeTopRight: return SDL_HITTEST_RESIZE_TOPRIGHT;
    case WindowHit::ResizeRight: return SDL_HITTEST_RESIZE_RIGHT;
    case WindowHit::ResizeBottomRight: return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
    case WindowHit::ResizeBottom: return SDL_HITTEST_RESIZE_BOTTOM;
    case WindowHit::ResizeBottomLeft: return SDL_HITTEST_RESIZE_BOTTOMLEFT;
    case WindowHit::ResizeLeft: return SDL_HITTEST_RESIZE_LEFT;
    }
    return SDL_HITTEST_NORMAL;
}

/// The frame of a borderless window on Windows 11, as a framed one has it. SDL's borderless windowed style keeps
/// WS_CAPTION and WS_THICKFRAME (so Aero snap, the maximize and minimize animations and Win+arrows work) and gives the
/// whole window to the client area (WM_NCCALCSIZE): DWM then draws neither the shadow nor the rounded corners. A frame
/// extended 1px into the client area brings the shadow back (the app draws over that pixel), and the corner preference
/// asks for the rounded corners (Windows 11; earlier versions fail the call, which is fine).
#if defined(_WIN32)
/// A maximized window without a title bar: Windows sizes a maximized window with a resizable frame to the monitor's work
/// area plus its (invisible) frame on every side, and SDL gives the whole window to the client area, so the app drew
/// about 8px past every edge of the screen, over the taskbar too, which then took no clicks where the window covered
/// it. After SDL's WM_NCCALCSIZE, the client area of a maximized window is the work area of its monitor (the screen
/// less the taskbar), as a framed window's is. With an auto-hiding taskbar the work area is the whole monitor: a
/// pixel is left free at the taskbar's edge, so the mouse can still bring it out.
/// The rect a maximized window takes on the monitor of `hwnd`, in screen coordinates: its work area, less a pixel on
/// the edge of an auto-hiding taskbar (its work area is then the whole monitor). False when the monitor isn't known.
bool maximizedRect(HWND hwnd, RECT& rc, RECT& monitorRect) {
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    if (!monitor || !GetMonitorInfoW(monitor, &mi)) return false;
    rc = mi.rcWork;
    monitorRect = mi.rcMonitor;
    if (EqualRect(&mi.rcWork, &mi.rcMonitor)) {
        // An auto-hiding taskbar on one of this monitor's edges (ABM_GETAUTOHIDEBAREX asks per edge and monitor).
        const auto autoHides = [&](UINT edge) {
            APPBARDATA abd{};
            abd.cbSize = sizeof abd;
            abd.uEdge = edge;
            abd.rc = mi.rcMonitor;
            return SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &abd) != 0;
        };
        if (autoHides(ABE_BOTTOM)) --rc.bottom;
        else if (autoHides(ABE_TOP)) ++rc.top;
        else if (autoHides(ABE_LEFT)) ++rc.left;
        else if (autoHides(ABE_RIGHT)) --rc.right;
    }
    return true;
}

/// Both messages are answered after SDL's. WM_WINDOWPOSCHANGING: a maximized window is the rect itself, not that rect
/// grown by the frame. After a restore, Windows maximized it again over the whole monitor grown by the frame (-7, -7 to
/// 1927, 1087 on a 1920 x 1080 monitor), so the second maximize covered the taskbar, which took no clicks where the
/// window lay. (The first one keeps Windows' own rect, the work area grown by the frame as for any maximized window:
/// what shows ends at the taskbar.) WM_NCCALCSIZE: the client area of a maximized window is that rect, whatever the
/// window's size.
LRESULT CALLBACK maximizedFrameProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, maximizedFrameProc, id);
    const LRESULT result = DefSubclassProc(hwnd, msg, wparam, lparam);
    RECT rc{}, monitor{};
    if (msg == WM_WINDOWPOSCHANGING) {
        // The maximized rect, whatever computed it (Windows from SDL's WM_GETMINMAXINFO answer: the whole screen).
        auto* pos = reinterpret_cast<WINDOWPOS*>(lparam);
        if ((pos->flags & SWP_NOSIZE) == 0 && IsZoomed(hwnd) && maximizedRect(hwnd, rc, monitor)) {
            pos->x = rc.left;
            pos->y = rc.top;
            pos->cx = rc.right - rc.left;
            pos->cy = rc.bottom - rc.top;
            pos->flags &= ~static_cast<UINT>(SWP_NOMOVE);
        }
        return result;
    }
    if (msg != WM_NCCALCSIZE || wparam == FALSE || !IsZoomed(hwnd)) return result;
    if (maximizedRect(hwnd, rc, monitor)) reinterpret_cast<NCCALCSIZE_PARAMS*>(lparam)->rgrc[0] = rc;
    return result;
}
#endif

void styleBorderless([[maybe_unused]] SDL_Window* window) {
#if defined(_WIN32)
    auto* hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd) return;
    SetWindowSubclass(hwnd, maximizedFrameProc, 1, 0); // removed with the window (WM_NCDESTROY)

    constexpr DWORD cornerPreference = 33; // DWMWA_WINDOW_CORNER_PREFERENCE; the SDK may lack it
    constexpr int round = 2;               // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, cornerPreference, &round, sizeof round);
    const MARGINS margins{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(hwnd, &margins);
#endif
}

} // namespace

Window::~Window() { destroy(); }

bool Window::create(const Config& cfg) {
    SDL_SetLogOutputFunction(logSdl, nullptr);
    SDL_SetMainReady();
    // A UI app, not a game: the screen saver and the console's Ctrl+C stay the OS's and the app's (SDL would block the
    // first and turn the second into a quit event).
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    startup::mark("until Window::create");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        logSdlError("SDL_Init");
        return false;
    }
    startup::mark("SDL_Init (video)");
    m_sdlInitialized = true;
    m_shouldClose = false;

    // The size is in dp: scaled to the content scale of the display the window opens on (the primary one), as screen
    // coordinates (pixels on Windows, points on macOS, where that scale is 1 and the pixel density does the rest).
    // The window's own scale once it's open (contentScaleOf) may differ: open() tells the content-scale callback.
    float displayScale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (displayScale <= 0.0f) displayScale = 1.0f;
    m_scale = displayScale;
    const auto scaled = [&](int v) { return std::max(1, static_cast<int>(static_cast<float>(v) * displayScale + 0.5f)); };
    m_size = {scaled(cfg.width), scaled(cfg.height)};
    m_title = cfg.title;
    m_vsync = cfg.vsync;
    m_visible = cfg.visible;

    // The wake event of postEmptyEvent(): registered now, as SDL forgets the registrations when it quits.
    const std::uint32_t wake = SDL_RegisterEvents(1);
    {
        const std::scoped_lock lock{wakeMutex};
        wakePending = false;
        wakeEventType = wake; // 0 when SDL ran out of event numbers: then nothing wakes the loop early
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    m_imguiReady = true;
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr; // UI layout is owned by the Lua description
    // Before the backends start (which set the same flags again): the fonts are loaded before the window opens, as the
    // renderer is the script's choice, and must be built for a renderer that updates textures, as in the headless
    // harness.
    promiseTextures();
    return true;
}

void Window::prepareRenderer(GraphicsApi requested) {
    if (!m_sdlInitialized || m_window || m_prepared.valid()) return;
    m_preparedFor = requested == GraphicsApi::Auto ? defaultGraphicsApi() : requested;
    m_prepared = GpuBackend::createInBackground(m_preparedFor);
}

std::unique_ptr<GpuBackend> Window::takePrepared(GraphicsApi api) {
    if (!m_prepared.valid()) return nullptr;
    GpuBackend::Background made = m_prepared.get(); // the thread's exceptions too
    if (api != m_preparedFor) return nullptr;      // the device goes, on this thread
    startup::mark(std::format("GPU device (made on its own thread from {:.1f} to {:.1f} ms)", made.startedMs,
                              made.finishedMs));
    return std::move(made.backend);
}

std::unique_ptr<RenderBackend> Window::makeBackend(GraphicsApi api) {
    if (isGpuApi(api)) {
        // The device made in the background, else one now (also when that one failed: the same warning, once more).
        if (std::unique_ptr<GpuBackend> prepared = takePrepared(api)) return prepared;
        return GpuBackend::create(api);
    }
    (void)takePrepared(api); // not needed: thrown away
    return std::make_unique<OpenGLBackend>();
}

bool Window::openWith(GraphicsApi api, std::unique_ptr<RenderBackend>& backend) {
    // An SDL_GPU window takes no flags of the device's (GpuBackend::prepareWindow): it's created first, while the device
    // prepareRenderer() started may still be in the making. OpenGL's window takes its flags (SDL_WINDOW_OPENGL).
    const bool deviceLater = isGpuApi(api);
    if (!deviceLater && !(backend = makeBackend(api))) return false;
    SDL_WindowFlags flags = (deviceLater ? SDL_WindowFlags{0} : backend->prepareWindow()) | SDL_WINDOW_RESIZABLE |
                            SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (!m_visible) flags |= SDL_WINDOW_HIDDEN;
#if defined(__EMSCRIPTEN__)
    flags |= SDL_WINDOW_FILL_DOCUMENT; // the canvas is the page, whatever size the script asks for
#endif
    // Without the title bar: borderless and still resizable (SDL keeps the frame styles the OS moves and snaps by).
    if (!m_titleBar) flags |= SDL_WINDOW_BORDERLESS;
    followWantedDrops(); // the window takes drops once something in the app does
    m_window = SDL_CreateWindow(m_title.c_str(), m_size.first, m_size.second, flags);
    startup::mark("SDL_CreateWindow");
    if (!m_window) {
        logSdlError("SDL_CreateWindow");
        return false;
    }
    watchSystemAppearance(m_window);
    if (deviceLater) backend = makeBackend(api);
    if (backend && backend->attach(m_window, m_vsync)) {
        m_openedTitleBar = m_titleBar;
        if (!m_titleBar) {
            styleBorderless(m_window);
            if (!SDL_SetWindowHitTest(m_window, hitTest, &m_hitTest)) logSdlError("SDL_SetWindowHitTest");
        }
        return true;
    }
    SDL_DestroyWindow(m_window); // made with the failed renderer's flags (SDL_WINDOW_OPENGL)
    m_window = nullptr;
    return false;
}

bool Window::open(GraphicsApi requested) {
    if (!m_imguiReady || m_window) return false;
    const GraphicsApi first = requested == GraphicsApi::Auto ? defaultGraphicsApi() : requested;
    const GraphicsApi fallback = isGpuApi(first) ? GraphicsApi::OpenGL : GraphicsApi::Gpu;
    for (const GraphicsApi api : {first, fallback}) {
        std::unique_ptr<RenderBackend> backend;
        if (!openWith(api, backend)) {
            log::warn("renderer {} didn't start", graphicsApiName(api));
            continue;
        }
        if (api != first) log::warn("renderer {} instead of {}", graphicsApiName(api), graphicsApiName(first));
        m_backend = std::move(backend);
        m_attached = true;
        useClipboard(); // the app's own, which UI tests replace, not the backend's
        m_requested = requested;
        m_fellBack = api != first;
        break;
    }
    if (!m_backend) {
        log::error("no renderer started (tried {} and {})", graphicsApiName(first), graphicsApiName(fallback));
        return false;
    }

    if (m_icon) {
        const auto [rgba, width, height] = *std::exchange(m_icon, std::nullopt);
        setIcon(rgba, width, height);
    }
    // While the user drags a window edge, Windows runs a modal loop inside the event poll and the app loop is stalled.
    // SDL still sends the window's events (a new size, and an expose for each step of the drag and on a timer) through
    // its event watches as they happen, so frames are rendered from there to keep the UI live (watchEvent).
    m_thread = SDL_GetCurrentThreadID();
    m_watching = SDL_AddEventWatch(watchEvent, this);
    int w = 0, h = 0;
    SDL_GetWindowSize(m_window, &w, &h);
    log::info("window created ({}x{}, content scale {:.2f}, pixel density {:.2f}, {}{}), renderer: {}", w, h,
              contentScaleOf(m_window), SDL_GetWindowPixelDensity(m_window),
              SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?", m_openedTitleBar ? "" : ", no title bar",
              m_backend->description());
    // The script was loaded at the primary monitor's scale; the window's may be another (it opened elsewhere).
    onContentScale(contentScaleOf(m_window));
    watchPageInsets(m_window);
    watchPageGraphics(m_window);
    updateSafeArea();
    // The on-screen keyboard a field asks for, its height (imlui.platform.text_input): over the backend's IME callback.
    installTextInput(m_window);
    m_hadEvents = false;
    if (m_pendingCapture) m_backend->captureNextPresent(std::exchange(m_pendingCapture, nullptr));
    return true;
}

std::string Window::rendererDescription() const { return m_backend ? m_backend->description() : std::string{}; }

std::optional<RendererInfo> Window::rendererInfo() const {
    if (!m_backend) return std::nullopt;
    RendererInfo info = m_backend->info();
    info.requested = m_requested;
    info.fallback = m_fellBack;
    return info;
}

void Window::destroy() {
    (void)takePrepared(GraphicsApi::Auto); // a device still being made (the window never opened): before SDL_Quit
    if (m_watching) {
        SDL_RemoveEventWatch(watchEvent, this);
        m_watching = false;
    }
    if (m_backend) {
        uninstallTextInput();
        m_backend->detach();
        m_backend.reset();
    }
    m_pendingCapture = nullptr;
    m_attached = m_lost = m_contextGone = false;
    m_recoveries = m_simulatedFailures = 0;
    if (m_imguiReady) {
        ImGui::DestroyContext();
        m_imguiReady = false;
    }
    if (m_window) {
        watchPageInsets(nullptr);
        watchPageGraphics(nullptr);
        SDL_DestroyWindow(m_window);
        m_window = nullptr;
        m_windowIcon.release();
        m_safeArea = {};
    }
    if (m_sdlInitialized) {
        {
            // Waits for a post already pushing; later ones see 0 and leave SDL alone.
            const std::scoped_lock lock{wakeMutex};
            wakeEventType = 0;
            wakePending = false;
        }
        SDL_Quit();
        m_sdlInitialized = false;
    }
    m_refreshRate.reset();
    m_background = false;
    {
        const std::scoped_lock lock{m_foreignMutex};
        m_foreignAppEvents.clear();
    }
    m_titleBarColors.reset();
    m_titleBarDark.reset();
    m_title.clear();
    m_icon.reset();
    m_openedTitleBar = true;
}

bool Window::shouldClose() const { return m_shouldClose; }
void Window::requestClose() { m_shouldClose = true; }

void Window::setRefreshCallback(std::function<void()> fn) { m_refresh = std::move(fn); }

void Window::setContentScaleCallback(std::function<void(float)> fn) { m_onContentScale = std::move(fn); }

void Window::setLifecycleCallback(std::function<void(Lifecycle)> fn) { m_onLifecycle = std::move(fn); }
void Window::setSystemThemeCallback(std::function<void()> fn) { m_onSystemTheme = std::move(fn); }
void Window::setLocaleCallback(std::function<void()> fn) { m_onLocale = std::move(fn); }
bool Window::background() const { return m_background || m_lost; }

void Window::setRendererResetCallback(std::function<void()> fn) { m_onRendererReset = std::move(fn); }
int Window::maxTextureSize() const { return m_attached ? m_backend->maxTextureSize() : 0; }

std::chrono::milliseconds Window::recoveryPause(int tries) {
    if (tries <= 0) return std::chrono::milliseconds{0};
    return std::chrono::milliseconds{250 << std::min(tries - 1, 4)};
}

void Window::loseRenderer(std::string_view reason) {
    if (!m_backend || m_lost) return;
    // Here, not in a frame: an idle app draws none.
    if (std::chrono::steady_clock::now() - m_lastRecovery > recoveredAfter) m_recoveries = 0;
    m_lost = true;
    log::warn("the graphics device was lost ({}): starting the renderer again ({})", reason, rendererDescription());
}

double Window::secondsUntilRecovery() const {
    if (!m_lost || m_contextGone || m_background || m_shouldClose) return std::numeric_limits<double>::infinity();
    const std::chrono::duration<double> left =
        m_lastRecovery + recoveryPause(m_recoveries) - std::chrono::steady_clock::now();
    return std::max(0.0, left.count());
}

void Window::recoverRenderer() {
    // Not inside a poll: a live resize's frame may be what lost it, and SDL is in the middle of its event watches.
    if (m_inPoll || secondsUntilRecovery() > 0.0) return;
    const auto giveUp = [&] {
        log::error("the graphics device was lost and didn't come back after {} tries: closing the app", m_recoveries);
        m_shouldClose = true;
    };
    if (m_recoveries >= maxRecoveries) return giveUp(); // started again each time, and lost again at once
#if defined(__ANDROID__)
    // No surface to draw into (between surfaceDestroyed and surfaceCreated): not a try.
    if (!SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr)) {
        m_lastRecovery = std::chrono::steady_clock::now();
        m_recoveries = std::max(m_recoveries, 1); // a pause until the next look
        return;
    }
#endif
    ++m_recoveries;
    const bool paused = !m_attached;      // an earlier try failed
    if (m_attached) uninstallTextInput(); // as destroy() does, before the ImGui backends go
    // The secondary viewports' windows go with the ImGui backends; the next frame makes them again.
    if (m_simulatedFailures > 0) {
        --m_simulatedFailures;
        m_backend->detach();
        m_attached = false;
    } else {
        m_attached = m_backend->restart(m_window, m_vsync);
    }
    m_lastRecovery = std::chrono::steady_clock::now();
    if (m_onRendererReset) m_onRendererReset();
    if (!m_attached) {
        promiseTextures();
        if (m_recoveries >= maxRecoveries) giveUp();
        return;
    }
    useClipboard();
    installTextInput(m_window);
    // Nothing took the input since the try that failed, a button or key released among it: let go of them all, as when
    // the app loses the focus (ImGui does for one frame, and a drag is canceled).
    if (paused) ImGui::GetIO().AddFocusEvent(false);
    m_lost = false;
    log::info("the renderer started again (try {}): {}", m_recoveries, rendererDescription());
    // A frame on the new one, without waiting for input.
    m_hadEvents = true;
    postEmptyEvent();
}

void Window::simulateDeviceLoss(int failures) {
    m_simulatedFailures = failures;
    loseRenderer("simulated");
    recoverRenderer();
}

bool Window::watchEvent(void* userdata, SDL_Event* event) {
    // Any thread may push an event (postEmptyEvent), and on Android SDL sends the window's own events (a resize, the
    // surface coming back after a pause) from the Java UI thread, while the frame loop runs on SDL's thread: rendering
    // from there would race it (two threads presenting to one Vulkan swapchain). Only events sent on the window's
    // thread are looked at here; the others reach handleEvent() through the queue.
    auto* self = static_cast<Window*>(userdata);
    // The app's lifecycle (a phone's): SDL sends these to the watches alone, and the app must act before the watch
    // returns (save before it may be killed). On the window's thread, at once; from another thread (not expected),
    // kept for the end of the poll and the loop woken.
    if (isAppEvent(event->type)) {
        if (SDL_GetCurrentThreadID() != self->m_thread) {
            {
                const std::scoped_lock lock{self->m_foreignMutex};
                if (self->m_foreignAppEvents.size() < 16) self->m_foreignAppEvents.push_back(event->type);
            }
            postEmptyEvent();
            return true;
        }
        try {
            self->onAppEvent(event->type);
        } catch (...) {
            if (!self->m_eventError) self->m_eventError = std::current_exception();
        }
        return true;
    }
    if (SDL_GetCurrentThreadID() != self->m_thread) return true;
    // A secondary viewport's window (an ImGui window dragged out): the backend moves and sizes it itself, and its
    // size, repaint and monitor aren't the app window's.
    if (event->type >= SDL_EVENT_WINDOW_FIRST && event->type <= SDL_EVENT_WINDOW_LAST && !self->isMainWindowEvent(*event))
        return true;
    // Called from C (SDL, and the OS's modal loop of a live resize): an exception must not unwind through those frames
    // (SDL holds its event watch lock here). Only the main thread's events run callbacks, so only it gets here with one.
    try {
        self->watchMainEvent(*event);
    } catch (...) {
        if (!self->m_eventError) self->m_eventError = std::current_exception();
    }
    return true;
}

void Window::watchMainEvent(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        // A resize step sends both: the new size, then an expose at that size, rendered only once.
        m_hadEvents = true;
        updateSafeArea(); // the frame rendered here lays out in the new size's safe area
        refreshDuringEvents(true);
        break;
    case SDL_EVENT_WINDOW_EXPOSED: refreshDuringEvents(false); break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        // Here rather than from the queue: moving a window to another monitor is a modal loop on Windows too.
        if (m_window) onContentScale(contentScaleOf(m_window));
        break;
    case SDL_EVENT_WINDOW_MOVED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
    case SDL_EVENT_DISPLAY_ADDED:
    case SDL_EVENT_DISPLAY_REMOVED:
    case SDL_EVENT_DISPLAY_MOVED:
    case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
    case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
        m_refreshRate.reset(); // may now overlap another monitor most, or the monitor changed its mode
        break;
    default: break;
    }
}

void Window::onAppEvent(std::uint32_t type) {
    switch (type) {
    case SDL_EVENT_WILL_ENTER_BACKGROUND:
    case SDL_EVENT_DID_ENTER_BACKGROUND:
        // Android sends both at once (onPause); the first one counts.
        if (m_background) return;
        m_background = true;
        // The renderer lasted until the user left: Android may take the context on each visit, however short.
        if (!m_lost) m_recoveries = 0;
        log::info("app: in the background");
        if (m_onLifecycle) m_onLifecycle(Lifecycle::Background);
        break;
    case SDL_EVENT_WILL_ENTER_FOREGROUND: break; // Android: SDL restores the GL context after this one
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        if (!m_background) return;
        m_background = false;
        m_hadEvents = true;
        m_presentedInPoll.reset(); // the surface may be a new one: what was presented isn't on it
        log::info("app: in the foreground");
        if (m_onLifecycle) m_onLifecycle(Lifecycle::Foreground);
        break;
    case SDL_EVENT_LOW_MEMORY:
        if (m_onLifecycle) m_onLifecycle(Lifecycle::LowMemory);
        break;
    case SDL_EVENT_TERMINATING:
        log::info("app: terminating");
        if (m_onLifecycle) m_onLifecycle(Lifecycle::Terminating);
        break;
    default: break;
    }
}

void Window::runForeignAppEvents() {
    std::vector<std::uint32_t> events;
    {
        const std::scoped_lock lock{m_foreignMutex};
        events.swap(m_foreignAppEvents);
    }
    for (const std::uint32_t type : events)
        try {
            onAppEvent(type);
        } catch (...) {
            if (!m_eventError) m_eventError = std::current_exception();
        }
}

void Window::simulateLifecycle(Lifecycle event) {
    if (!m_window) return;
    std::vector<std::uint32_t> types;
    switch (event) {
    case Lifecycle::Background: types = {SDL_EVENT_WILL_ENTER_BACKGROUND, SDL_EVENT_DID_ENTER_BACKGROUND}; break;
    case Lifecycle::Foreground: types = {SDL_EVENT_WILL_ENTER_FOREGROUND, SDL_EVENT_DID_ENTER_FOREGROUND}; break;
    case Lifecycle::LowMemory: types = {SDL_EVENT_LOW_MEMORY}; break;
    case Lifecycle::Terminating: types = {SDL_EVENT_TERMINATING}; break;
    }
    for (const std::uint32_t type : types) {
        // SDL_PushEvent runs the event watches on this thread before it queues the event; the queued copy is left to
        // handleEvent(), which has nothing to do with it.
        SDL_Event e{};
        e.type = type;
        if (!SDL_PushEvent(&e)) logSdlError("SDL_PushEvent");
    }
    if (m_eventError) std::rethrow_exception(std::exchange(m_eventError, nullptr));
}

void Window::handleEvent(const SDL_Event& event) {
    if (wakeEventType != 0 && event.type == wakeEventType) {
        wakePending = false;
        return; // only wakes the loop: not input
    }
    const int queued = imguiQueuedEvents();
    touchMousePressed(event); // a finger down where the last one lifted: the mouse back at it (pointer_events)
    beforeKeyEvent(event);    // what was typed before the key goes first (text_input)
    if (m_attached) ImGui_ImplSDL3_ProcessEvent(&event);
    // What watchMainEvent() keeps up to date, again from the queue, for the events it didn't see (sent on another
    // thread: Android's). Seeing one twice changes nothing.
    switch (event.type) {
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        if (m_window && isMainWindowEvent(event)) onContentScale(contentScaleOf(m_window));
        break;
    case SDL_EVENT_WINDOW_MOVED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
    case SDL_EVENT_DISPLAY_ADDED:
    case SDL_EVENT_DISPLAY_REMOVED:
    case SDL_EVENT_DISPLAY_MOVED:
    case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
    case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED: m_refreshRate.reset(); break;
    default: break;
    }
    // The system bars moved (shown, hidden, three buttons for gestures, a rotation) or the window changed size: a
    // frame with the new safe area.
    if ((event.type == SDL_EVENT_WINDOW_SAFE_AREA_CHANGED || event.type == SDL_EVENT_WINDOW_RESIZED ||
         event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) &&
        isMainWindowEvent(event) && updateSafeArea())
        m_hadEvents = true;
    // Pen, finger and pinch events (imlui.input.pointer_input), and the pen's mouse events marked as the pen's.
    if (forwardPointerEvent(event, m_window, queued)) m_hadEvents = true;
    // The on-screen keyboard shown, hidden or changing height (imlui.platform.text_input): a frame laid out for it.
    if (handleTextInputEvent(event)) m_hadEvents = true;
    // Another text on the clipboard: a frame for what shows whether there is one (imlui.platform.clipboard).
    if (handleClipboardEvent(event)) m_hadEvents = true;
    // Files and text another program drags over the window (imlui.input.drop_input).
    if (forwardDropEvent(event)) m_hadEvents = true;
    switch (event.type) {
    case SDL_EVENT_QUIT: m_shouldClose = true; break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        // A secondary viewport's close (Alt+F4 on a dragged-out window) is the backend's: ImGui closes that window.
        if (isMainWindowEvent(event)) m_shouldClose = true;
        break;
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        if (isMainWindowEvent(event)) m_windowIcon.afterFullscreen(m_window);
        break;
    case SDL_EVENT_RENDER_DEVICE_LOST:
        // A browser took the WebGL context away (imlui.platform.web_page): it says when it gives it back.
        loseRenderer("the browser took the WebGL context");
        m_contextGone = true;
        break;
    case SDL_EVENT_RENDER_DEVICE_RESET:
        // Android with OpenGL ES: the EGL context didn't survive the background and SDL made a new one, without the
        // textures and buffers the renderer made. Or the browser gave its context back, as empty.
        m_contextGone = false;
        loseRenderer("its context was made again");
        break;
    case SDL_EVENT_SYSTEM_THEME_CHANGED:
        // SDL switched the title bar to the OS's light or dark mode: the app's colors again.
        if (const auto colors = m_titleBarColors) {
            m_titleBarColors.reset();
            m_titleBarDark.reset();
            setTitleBarColors(colors->first, colors->second);
        }
        m_hadEvents = true;
        if (m_onSystemTheme) m_onSystemTheme();
        break;
    case SDL_EVENT_LOCALE_CHANGED:
        if (m_onLocale) m_onLocale();
        break;
    // Input, and what changes the window's look: the frame loop wakes up for these (waitEvents() returns true).
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_TEXT_EDITING:
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_SHOWN: m_hadEvents = true; break;
    default: break;
    }
}

bool Window::updateSafeArea() {
    Insets in;
    if (m_window) {
#if defined(__EMSCRIPTEN__)
        const PageInsets page = pageInsets(); // SDL says the whole window is safe there
        in = {.top = static_cast<float>(page.top),
              .right = static_cast<float>(page.right),
              .bottom = static_cast<float>(page.bottom),
              .left = static_cast<float>(page.left)};
#else
        SDL_Rect safe{};
        int w = 0, h = 0;
        SDL_GetWindowSize(m_window, &w, &h);
        if (SDL_GetWindowSafeArea(m_window, &safe) && safe.w > 0 && safe.h > 0) {
            in.top = static_cast<float>(std::max(0, safe.y));
            in.left = static_cast<float>(std::max(0, safe.x));
            in.bottom = static_cast<float>(std::max(0, h - (safe.y + safe.h)));
            in.right = static_cast<float>(std::max(0, w - (safe.x + safe.w)));
        }
#endif
    }
    const bool changed = in.top != m_safeArea.top || in.right != m_safeArea.right || in.bottom != m_safeArea.bottom ||
                         in.left != m_safeArea.left;
    if (changed)
        log::info("safe area insets: top {:.0f}, right {:.0f}, bottom {:.0f}, left {:.0f}", in.top, in.right, in.bottom,
                  in.left);
    m_safeArea = in;
    return changed;
}

Window::Insets Window::safeArea() const { return m_safeArea; }

void Window::onContentScale(float scale) {
    m_hadEvents = true;
    if (scale <= 0.0f || scale == m_scale) return;
    log::info("content scale changed: {:.2f} -> {:.2f}", m_scale, scale);
    m_scale = scale;
    if (m_onContentScale) m_onContentScale(scale);
}

void Window::pollEvents() {
    m_inPoll = true;
    try {
        SDL_Event event;
        while (SDL_PollEvent(&event))
            handleEvent(event);
        if (minimized()) {
            // Don't spin while minimized.
            if (SDL_WaitEventTimeout(&event, 100)) handleEvent(event);
        }
    } catch (...) {
        endPoll();
        throw;
    }
    finishPoll();
}

bool Window::waitEvents(double seconds) {
    m_inPoll = true;
    seconds = std::min(seconds, secondsUntilRecovery());
    try {
        SDL_Event event;
        // Whole milliseconds, rounded up: waking early would only poll again until the time is due.
        if (seconds >= 1e9 ? SDL_WaitEvent(&event)
            : seconds > 0.0
                ? SDL_WaitEventTimeout(&event, static_cast<Sint32>(std::min(std::ceil(seconds * 1000.0), 2.0e9)))
                : false)
            handleEvent(event);
        while (SDL_PollEvent(&event))
            handleEvent(event);
    } catch (...) {
        endPoll();
        throw;
    }
    const bool had = std::exchange(m_hadEvents, false);
    finishPoll();
    return had;
}

void Window::postEmptyEvent() {
    // A wake already queued: no lock (a burst of posts from workers costs one atomic exchange each).
    if (wakePending.exchange(true)) return;
    // Under the lock up to the push's return: destroy() can't clear the type and quit SDL in between (wakeMutex).
    // SDL_PushEvent runs the event watches on this thread; watchEvent() ignores this event and takes no lock.
    const std::scoped_lock lock{wakeMutex};
    const std::uint32_t type = wakeEventType;
    if (type == 0) {
        wakePending = false;
        return;
    }
    SDL_Event event{};
    event.type = type;
    if (!SDL_PushEvent(&event)) wakePending = false; // not queued: the next post tries again
}

bool Window::minimized() const { return m_window && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MINIMIZED) != 0; }
bool Window::maximized() const { return m_window && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MAXIMIZED) != 0; }
bool Window::focused() const { return m_window && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0; }

void Window::minimize() {
    if (m_window) SDL_MinimizeWindow(m_window);
}
void Window::maximize() {
    if (m_window) SDL_MaximizeWindow(m_window);
}
void Window::restore() {
    if (m_window) SDL_RestoreWindow(m_window);
}
bool Window::fullscreen() const { return m_window && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) != 0; }
void Window::setFullscreen(bool on) {
    if (!m_window) return;
    SDL_SetWindowFullscreenMode(m_window, nullptr); // borderless desktop fullscreen, not an exclusive mode
    SDL_SetWindowFullscreen(m_window, on);
}

std::pair<int, int> Window::size() const {
    int w = 0, h = 0;
    if (m_window) SDL_GetWindowSize(m_window, &w, &h);
    return {w, h};
}

void Window::setTitleBar(bool on) { m_titleBar = on; }
bool Window::titleBar() const { return m_window ? m_openedTitleBar : true; }
void Window::setHitTest(std::function<WindowHit(float x, float y)> fn) { m_hitTest = std::move(fn); }
void Window::dragFromPress([[maybe_unused]] float x, [[maybe_unused]] float y) {
#if defined(_WIN32)
    if (!m_window || titleBar() || fullscreen()) return;
    // The mouse's real state: not an injected press, nor one released since.
    if ((SDL_GetGlobalMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) == 0) return;
    auto* hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    POINT at{static_cast<LONG>(x), static_cast<LONG>(y)};
    if (!hwnd || !ClientToScreen(hwnd, &at)) return;
    ReleaseCapture(); // SDL captured the mouse on the press: the OS's move loop takes it
    // Posted, so it runs from the event pump like a real one. A release meanwhile is still queued behind it, and ends
    // the move loop at once. SDL tells the app of the release when the loop gives up the capture.
    PostMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(at.x, at.y));
#endif
}

bool Window::isMainWindowEvent(const SDL_Event& event) const {
    return m_window && event.window.windowID == SDL_GetWindowID(m_window);
}

void Window::setViewports(bool on) { m_viewports = on; }
bool Window::viewports() const { return m_viewports; }
void Window::setDocking(bool on) { m_docking = on; }
bool Window::docking() const { return m_docking; }

void Window::beginFrame() {
    // ImGui asserts when viewports turn on at the second NewFrame (FrameCount 1): that one frame waits.
    ImGuiIO& io = ImGui::GetIO();
    const bool on = (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) != 0;
    if (m_viewports != on && !(m_viewports && ImGui::GetFrameCount() == 1)) {
        if (m_viewports)
            io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
        else
            io.ConfigFlags &= ~ImGuiConfigFlags_ViewportsEnable;
        log::info("multi-viewports {}", m_viewports ? "on" : "off");
    }
    if (m_docking != ((io.ConfigFlags & ImGuiConfigFlags_DockingEnable) != 0)) {
        if (m_docking)
            io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        else
            io.ConfigFlags &= ~ImGuiConfigFlags_DockingEnable;
        log::info("docking {}", m_docking ? "on" : "off");
    }
    if (m_attached) {
        // Before the backend's NewFrame, which may start or stop the text input: the keyboard the field asks for.
        syncTextInput();
        m_backend->newFrame();
        const int queued = imguiQueuedEvents();
        ImGui_ImplSDL3_NewFrame();
        // While injected input owns the mouse, what the backend just read of the OS pointer doesn't apply
        // (imlui.platform.pointer_events).
        dropOsPointerReadings(queued);
    }
    ImGui::NewFrame();
}

void Window::endFrame(float r, float g, float b) {
    draw(r, g, b);
    present();
}

void Window::draw(float r, float g, float b) {
    ImGui::Render();
    // Also when the frame is drawn again before it's shown: the backend creates and updates the textures the frame
    // asked for (new glyphs, images) here. Not in the background: the surface may be gone (and the GL context with
    // it); the textures wait for the next frame drawn.
    if (m_attached && !background()) m_backend->draw(ImGui::GetDrawData(), {r, g, b});
    // Multi-viewports: creates, moves, resizes and destroys the secondary windows for this frame. ImGui needs it after
    // every frame (a frame drawn again included) while viewports are on; it returns at once while they're off.
    ImGui::UpdatePlatformWindows();
}

void Window::captureNextFrame(std::function<void(FrameCapture)> done) {
    if (!done) return;
    if (!m_backend) {
        m_pendingCapture = std::move(done);
        return;
    }
    m_backend->captureNextPresent(std::move(done));
}

void Window::present() {
    if (m_lost) return recoverRenderer();
    if (!m_backend || m_background) return;
    // The secondary windows show the frame draw() ended last (no extra vertical blank per window).
    if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) m_backend->renderPlatformWindows();
    // A window dragged out or merged back: rare, and worth a line.
    if (const int windows = ImGui::GetPlatformIO().Viewports.Size - 1; windows != m_secondaryWindows) {
        log::info("{} window{} outside the app window", windows, windows == 1 ? "" : "s");
        m_secondaryWindows = windows;
    }
    const bool shown = m_backend->present();
    if (m_backend->lost()) {
        loseRenderer("a driver update, a GPU reset or an unplugged GPU");
        return recoverRenderer();
    }
    if (!shown) {
        // Not shown, but the next frame can be (the surface was made again): one more, without waiting for input.
        m_hadEvents = true;
        postEmptyEvent();
        return;
    }
    if (m_inPoll) m_presentedInPoll = framebufferSize();
}

std::pair<int, int> Window::framebufferSize() const {
    int w = 0, h = 0;
    if (m_window) SDL_GetWindowSizeInPixels(m_window, &w, &h);
    return {w, h};
}

void Window::setTitle(const std::string& title) {
    if (title != m_title) {
        m_title = title;
        if (m_window) SDL_SetWindowTitle(m_window, title.c_str());
    }
}

bool Window::setIcon(std::span<const std::uint8_t> rgba, int width, int height) {
    if (width <= 0 || height <= 0 || rgba.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)
        return false;
#if defined(__ANDROID__)
    return true; // no window icon on Android (the launcher shows the app's): SDL_SetWindowIcon would only fail
#else
    if (!m_window) { // set when open() creates it
        if (!m_imguiReady) return false;
        m_icon.emplace(std::vector<std::uint8_t>{rgba.begin(), rgba.end()}, width, height);
        return true;
    }
    return m_windowIcon.set(m_window, rgba, width, height);
#endif
}

void Window::setTitleBarColors(std::array<float, 3> background, std::array<float, 3> text) {
    if (!m_window || m_titleBarColors == std::pair{background, text}) return;
    m_titleBarColors = std::pair{background, text};
#if defined(_WIN32)
    auto* hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd) return;
    // Relative luminance (Rec. 709 weights on the sRGB values: precise enough to tell dark from light).
    const float luma = 0.2126f * background[0] + 0.7152f * background[1] + 0.0722f * background[2];
    // DWMWA_USE_IMMERSIVE_DARK_MODE is 20 from Windows 10 20H1 on and was 19 before; the SDK may lack either.
    constexpr DWORD useImmersiveDarkMode = 20, useImmersiveDarkModeBefore20H1 = 19;
    const bool isDark = luma < 0.5f;
    const bool darkChanged = m_titleBarDark != isDark;
    m_titleBarDark = isDark;
    const BOOL dark = isDark ? TRUE : FALSE;
    if (FAILED(DwmSetWindowAttribute(hwnd, useImmersiveDarkMode, &dark, sizeof dark)))
        DwmSetWindowAttribute(hwnd, useImmersiveDarkModeBefore20H1, &dark, sizeof dark);
    // Windows 10 doesn't repaint the caption of a visible window when its dark mode changes (only on the next
    // resize or activation): a frame change forces the non-client repaint. Only on an actual change, as the
    // Engine calls this every frame (unchanged colors return above anyway).
    if (darkChanged && IsWindowVisible(hwnd))
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    // DWMWA_CAPTION_COLOR / DWMWA_TEXT_COLOR: Windows 11 only; earlier versions fail the call, which is fine.
    constexpr DWORD captionColor = 35, textColor = 36;
    const auto colorRef = [](std::array<float, 3> c) {
        const auto byte = [](float v) { return static_cast<DWORD>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
        return static_cast<COLORREF>(byte(c[0]) | (byte(c[1]) << 8) | (byte(c[2]) << 16));
    };
    const COLORREF caption = colorRef(background), captionText = colorRef(text);
    DwmSetWindowAttribute(hwnd, captionColor, &caption, sizeof caption);
    DwmSetWindowAttribute(hwnd, textColor, &captionText, sizeof captionText);
#elif defined(__ANDROID__)
    // The system bars' icons follow the app: dark icons over a light background, light ones over a dark one. Android
    // sets that from the activity's UI thread only, so it is asked of the activity (SDL_SendAndroidMessage: SDL's
    // SDLActivity.onUnhandledMessage, on that thread), which applies it if it knows androidSystemBarsCommand.
    (void)text;
    const float luma = 0.2126f * background[0] + 0.7152f * background[1] + 0.0722f * background[2];
    const bool isDark = luma < 0.5f;
    if (m_titleBarDark == isDark) return;
    m_titleBarDark = isDark;
    SDL_SendAndroidMessage(androidSystemBarsCommand, isDark ? 0 : 1);
#elif defined(__EMSCRIPTEN__)
    const auto byte = [](float v) { return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
    setPageColor(byte(background[0]) << 16 | byte(background[1]) << 8 | byte(background[2]));
#endif
}

void Window::setSize(int w, int h) {
    if (m_window)
        SDL_SetWindowSize(m_window, w, h);
    else
        m_size = {std::max(1, w), std::max(1, h)};
}

// m_scale is in screen coordinates already (contentScaleOf: the pixel density is left out).
void Window::setScaledSize(int w, int h) {
    setSize(static_cast<int>(static_cast<float>(w) * m_scale + 0.5f),
            static_cast<int>(static_cast<float>(h) * m_scale + 0.5f));
}
std::pair<int, int> Window::scaledSize() const {
    const auto [w, h] = size();
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    return {static_cast<int>(static_cast<float>(w) / scale + 0.5f),
            static_cast<int>(static_cast<float>(h) / scale + 0.5f)};
}
void Window::show() {
    if (m_window) SDL_ShowWindow(m_window);
}

void Window::center() {
    if (!m_window) return;
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    SDL_Rect bounds{};
    if (display == 0 || !SDL_GetDisplayBounds(display, &bounds)) return;
    int w = 0, h = 0;
    SDL_GetWindowSize(m_window, &w, &h);
    SDL_SetWindowPosition(m_window, bounds.x + (bounds.w - w) / 2, bounds.y + (bounds.h - h) / 2);
}

void Window::keepInWorkArea() {
    if (!m_window) return;
    int x = 0, y = 0, w = 0, h = 0;
    SDL_GetWindowPosition(m_window, &x, &y);
    SDL_GetWindowSize(m_window, &w, &h);
    // Decorations (title bar, borders) count: the whole frame must fit.
    int left = 0, top = 0, right = 0, bottom = 0;
    SDL_GetWindowBordersSize(m_window, &top, &left, &bottom, &right);

    const SDL_DisplayID best = displayOf(m_window);
    if (best == 0) return;
    SDL_Rect area{};
    if (!SDL_GetDisplayUsableBounds(best, &area) || area.w <= 0 || area.h <= 0) return;

    const int maxW = std::max(1, area.w - left - right), maxH = std::max(1, area.h - top - bottom);
    const int nw = std::min(w, maxW), nh = std::min(h, maxH);
    // Past the right/bottom edge: move back in; then make sure the top-left (title bar) is on screen.
    int nx = std::min(x, area.x + area.w - right - nw), ny = std::min(y, area.y + area.h - bottom - nh);
    nx = std::max(nx, area.x + left);
    ny = std::max(ny, area.y + top);
    if (nw != w || nh != h) {
        log::info("window {}x{} doesn't fit the work area: {}x{}", w, h, nw, nh);
        SDL_SetWindowSize(m_window, nw, nh);
    }
    if (nx != x || ny != y) SDL_SetWindowPosition(m_window, nx, ny);
}

float Window::contentScale() const { return m_scale; }

int Window::vsyncPauses() const { return m_vsyncPauses; }

int Window::refreshRate() {
    if (!m_window) return 0;
    if (!m_refreshRate) {
        const SDL_DisplayID display = displayOf(m_window);
        const SDL_DisplayMode* mode = display != 0 ? SDL_GetCurrentDisplayMode(display) : nullptr;
        m_refreshRate = mode ? static_cast<int>(std::lround(mode->refresh_rate)) : 0;
    }
    return *m_refreshRate;
}

void Window::refreshDuringEvents(bool resized) {
    // Only from inside pollEvents(): no frame is in progress then. Not after one threw (rethrown when the poll ends):
    // the app's state may be half-way through a frame.
    if (!m_inPoll || m_inRefresh || !m_refresh || m_eventError || background()) return;
    // The repaint that follows a resize step, at the size just presented: that frame shows it already. Rendering it
    // again would wait for another vertical blank on every step of the drag.
    if (!resized && m_presentedInPoll == framebufferSize()) return;
    // A live resize (Windows runs it as a modal loop inside the poll) renders a frame for each step: with vsync
    // each would wait for a vertical blank, and the window's content would trail its edge. The compositor shows a
    // windowed app's frames without tearing anyway; vsync is back when the poll returns. Only from the poll's second
    // frame on: switching costs as much as the waits it saves on SDL_GPU (its Direct3D 12 and Vulkan drivers wait for
    // the GPU and rebuild the swapchain for each present mode change), and showing the window, a move, a size set by
    // the app or another monitor's scale renders a single frame in the poll, at most a vertical blank's wait.
    if (m_vsync && !m_vsyncPaused && m_backend && m_presentedInPoll) {
        m_backend->setVsync(false);
        m_vsyncPaused = true;
        ++m_vsyncPauses;
    }
    m_inRefresh = true;
    struct Reset {
        bool& flag;
        ~Reset() { flag = false; }
    } reset{m_inRefresh};
    m_refresh();
}

void Window::endPoll() {
    m_inPoll = false;
    m_presentedInPoll.reset();
    if (m_vsyncPaused) {
        if (m_backend) m_backend->setVsync(true);
        m_vsyncPaused = false;
    }
}

void Window::finishPoll() {
    endPoll();
    runForeignAppEvents();
    recoverRenderer();
    if (m_eventError) std::rethrow_exception(std::exchange(m_eventError, nullptr));
}

} // namespace imlui::platform
