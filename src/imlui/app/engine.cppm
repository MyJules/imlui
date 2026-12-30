// Engine: owns the window (the linked backend's: an OS window or the terminal), the Lua state and the frame loop.
//
//  * loads Lua and fonts through Resources: imlui:/imlui.lua (the declarative DSL) and the entry script
//    (app:/main.lua), which returns the root element (usually an ApplicationWindow)
//  * renders that tree on demand through the Renderer: after input (a few frames after pointer motion, a short
//    settle period after other input), and while animations, timers or scripts request frames
//  * keeps the UI scaled to the monitor DPI times the user zoom
//  * hot-reloads when a .lua resource in a mutable mount (a directory) changes; a changed image is decoded again
//    without a reload. The files are scanned on a thread of the engine's own every 400 ms (not the background pool,
//    whose long-running tasks would hold it up), and not at all when no mount can change (only embedded files and
//    .pak archives)
//  * exposes `imlui.native` to Lua (theme, colors, time, quit, ...), the `window` object (imlui.lua.window_object: the
//    window's size, zoom and state, applied between frames), and `imlui.storage` (ui.storage): a Storage per
//    Lua state, in the folder the root `ApplicationWindow { org, app }` names (EngineConfig::storageDir overrides it)
//  * owns the TypeRegistry: C++ element types and singletons registered with registerType<T>() and
//    registerSingleton(), installed into every new Lua state
//  * follows a phone's app lifecycle (imlui.app.lifecycle): saves and runs the script's onBackground hooks when the app
//    goes to the background and renders nothing until it is back (then a full frame), trims its caches on low memory,
//    and runs the onQuit callbacks when the OS says it is terminating
//  * writes the Lua language-server definitions of those types instead of running, when EngineConfig::luaDefinitions
//    is set (`--lua-defs <dir>`)
export module imlui.app.engine;

import std;

import lua;
import imgui;
import lua.stack_guard;
import imlui.controls;
import imlui.diag.memory_overlay;
import imlui.diag.memory_stats;
import imlui.color;
import imlui.log;
import imlui.platform.memory;
import imlui.platform.startup;
import imlui.platform.window;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.font_library;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.theme.theme;
import imlui.theme.theme_for;
import imlui.widgets;
import imlui.skin;
import imlui.lua.carried_states;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.lua.native;
import imlui.lua.painter;
import imlui.lua.protected_render;
import imlui.lua.resources;
import imlui.lua.storage;
import imlui.lua.window_object;
import imlui.resources;
import imlui.resources.mount;
import imlui.resources.name;
import imlui.resources.path_text;
import imlui.image.decode;
import imlui.image.encode;
import imlui.platform.atomic_file;
import imlui.image.image_cache;
import imlui.storage;
import imlui.runtime.back_press;
import imlui.runtime.background;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.runtime.layout_box;
import imlui.runtime.layout_cache;
import imlui.runtime.main_thread;
import imlui.runtime.main_timers;
import imlui.runtime.safe_area;
import imlui.input.keyboard;
import imlui.runtime.keyboard_reveal;
import imlui.runtime.owned_windows;
import imlui.ui.renderer;
import imlui.ui.stack_layout;
import imlui.runtime.touch_scroll;
import imlui.ui.window_controls;
import imlui.ui.window_drag;
import imlui.ui.elements.builtin;
import imlui.types.script_object;
import imlui.types.element;
import imlui.types.type_info;
import imlui.types.registry;
import imlui.types.carried_ui_states;
import imlui.types.lua_definitions;
import imlui.app.config;
import imlui.app.host_settings;
import imlui.app.lifecycle;
import imlui.features.linked;
import imlui.app.file_snapshot;
import imlui.app.reload_controls;
import imlui.app.window_memory;
import imlui.platform.host_loop;
import imlui.platform.leak_report;
import imlui.platform.system_appearance;
import imlui.platform.date_preferences;
import imlui.platform.system_languages;
import imlui.language;
import imlui.calendar.locale;
import imlui.theme.system_colors;

export namespace imlui {

class Engine {
public:
    explicit Engine(EngineConfig config);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    /// Registers element type T (derived from imlui::Element, with `static void declare(TypeBuilder<T>&)`)
    /// as `name`, usable from Lua like a built-in: `name { prop = ..., onSignal = ... }`. Call before run().
    template <class T>
        requires std::derived_from<T, Element> && std::default_initializable<T>
    TypeInfo& registerType(std::string name) {
        return m_types.registerType<T>(std::move(name));
    }

    /// Exposes `object` (derived from imlui::ScriptObject) to Lua as the global `name`. Not owned: it must
    /// outlive run() (declare it before the Engine, or use the shared_ptr overload). Call before run().
    template <class T>
        requires std::derived_from<T, ScriptObject>
    TypeInfo& registerSingleton(std::string name, T& object) {
        return m_types.registerSingleton<T>(std::move(name), object);
    }

    /// Exposes `object` to Lua as the global `name` and keeps it alive as long as the Engine, so it
    /// outlives run() and every Lua state. Call before run().
    template <class T>
        requires std::derived_from<T, ScriptObject>
    TypeInfo& registerSingleton(std::string name, std::shared_ptr<T> object) {
        return m_types.registerSingleton<T>(std::move(name), std::move(object));
    }

    /// The registered types and singletons.
    TypeRegistry& types();

    /// The resources the engine loads scripts and fonts from (EngineConfig::resources). Mount more before run().
    Resources& resources();

    /// Runs `fn` on the main thread at the next loop iteration and wakes the loop. The one Engine call
    /// that is safe from any thread: hand results of worker threads to the UI through it. The same as the free
    /// imlui::post (module imlui.runtime.main_thread), which code without an Engine& uses; to post to an element or
    /// singleton that may be destroyed meanwhile, use its ScriptObject::handle().
    void post(std::function<void()> fn);

    void requestQuit();
    /// Reloads the script before the next frame, carrying its state over (as a changed file does).
    void requestReload();
    /// Reloads the script before the next frame with every `state {}` at its initial values (Ctrl+Shift+R in a dev
    /// build, the error overlay's "Reload fresh", `ui.reload{ fresh = true }`).
    void requestFreshReload();
    /// The app's window. Throws std::logic_error in a program that links no backend.
    platform::Window& window();

    /// Writes the Lua language-server definitions (LuaLS `---@meta` files) of the registered types and singletons into
    /// `dir`, created when missing: `imlui.lua` (the DSL, from luaPreludeDefinitions in the resources), `types.lua`
    /// (luaTypeDefinitions) and the editor plugin `plugin.lua` (luaIdPlugin in the resources). Logs and returns false
    /// when it fails. Call after registering everything.
    bool writeLuaDefinitions(const std::filesystem::path& dir);

    /// Creates the window, loads the script and runs the frame loop until quit. With EngineConfig::luaDefinitions set,
    /// writes the Lua definitions there instead (writeLuaDefinitions) and returns 0, or 1 when that failed, without
    /// creating a window.
    ///
    /// In a browser (platform::hostOwnsLoop) it returns 0 as soon as the window is open, and the page runs the frames:
    /// the Engine, and what it refers to, must outlive main() (make it `static`).
    int run();

    /// The app's part of its end, as run() does it once the loop is over, the window and the state still there: the
    /// remembered window saved, the script's onQuit callbacks and its savedStates (imlui.app.lifecycle's
    /// runQuitHooks). Once per loaded script: not again at the end of the loop, nor after the OS's terminating event.
    /// Between frames. Public for the UI tests' `t:quit()` in watch mode, after which the frames go on; an app quits
    /// with requestQuit().
    void runQuitCallbacks();

private:
    /// run() with SDL and the ImGui context started: loads the script and opens the window with the renderer it asks
    /// for, ready for step(). False when no renderer started.
    bool openWindow();
    /// One round of the frame loop: posts, timers, changed files, the events (waited for while nothing is due, except
    /// where the host owns the loop) and a frame when one is due. False once the app quits.
    bool step();
    /// With vsync off, keeps the minimum frame interval at the monitor's refresh rate.
    void capFrameRate();
    /// For a run() that leaves before it creates the window: what the host started or posted while it set up (a
    /// singleton's first scan, queued at registration) ends as at the end of a run (shutdown()): tokens stopped,
    /// workers joined, what they posted and the timers dropped. Otherwise a task still running, or its post, is live at
    /// exit (the debug build's exit leak report lists it).
    void endSetupWork();
    /// Undoes what openWindow() and the loop set up (wake handlers, timers, posts, the Lua state, the window, the
    /// background pool). run() calls it however the loop leaves; a second call does nothing harmful.
    void shutdown();
    /// A lifecycle event from the window (imlui.app.lifecycle's handleLifecycle, and the engine's part: a full frame on
    /// the foreground, the onQuit callbacks and the quit on terminating). Called between frames, from the event poll.
    void onLifecycle(Lifecycle event);
    /// Reads the system appearance again (imlui.platform.system_appearance) into systemColors(); when it changed, the
    /// script's theme follows it (ui.__systemColors) and frames are asked for. At the start, when the OS's light or
    /// dark mode changed and when the app comes back to the foreground (Android's dynamic colors change while it is
    /// away, with the wallpaper). Between frames.
    void refreshSystemColors();
    /// Reads how the OS writes dates and times (imlui.platform.date_preferences) into the app's date locale
    /// (imlui.calendar.locale), and asks for frames when that changed. At the start, when the OS says so and when the
    /// app comes back to the foreground (Android's 24-hour setting says nothing). Between frames.
    static void refreshDatePreferences();
    /// The languages the user prefers (imlui.language): an app that follows them reloads in the new one.
    void refreshSystemLanguages();
    /// One complete frame, presented. Also called from inside event processing while
    /// the window is being resized. After the window size or the scale changed, a frame whose layout was stale
    /// (layout::staleCount: placed by sizes of the last frame's width) is rendered again before it is presented, up to
    /// resizePasses times, so a resize shows each size laid out for it rather than a frame late.
    void renderFrame();
    /// renderFrame() up to drawing it into the back buffer (not presented).
    void renderPass();
    /// Renders per presented frame after a size or scale change, at most (a layout that settles over more frames
    /// still does, on the frames after).
    static constexpr int resizePasses = 3;
    /// Applies a pending zoom and re-applies the theme when the effective scale changed.
    void syncScale();
    /// Adds the fonts the current theme declares to the resources watched for hot reload.
    void watchThemeFonts();
    /// How long the loop may sleep before it has to check for changed files.
    [[nodiscard]] double secondsUntilFileCheck() const;
    void renderTree();
    /// ui.__tick: due Lua timers, ticking elements (Timer), onFrame; asks for the frame of the next timer.
    void runTick();
    /// A frame due while the window is minimized and no other window of the app shows: the tick alone (timers and
    /// onFrame go on), without the tree, drawing or presenting. What only the tree runs (a Canvas's onPaint, bindings)
    /// waits for the restore, whose event starts the settle period: a full frame then.
    void tickWhileMinimized();
    /// The window is minimized and ImGui has no other OS window shown (multi-viewports: a floating group, a Window).
    [[nodiscard]] bool nothingShown() const;
    /// Runs the script's onBack handlers (ui.__back): Back was pressed and nothing in the UI took it.
    void runBackHandlers();

    /// Starts a scan of the watched files on m_scanThread every 400 ms, and takes the result of the last one: drops
    /// the changed images and sets m_reload when a watched resource changed (see resourcesChanged).
    void checkForChanges();
    /// Takes m_snapshot (and m_snapshotTime) now, on the main thread (the first one, before the first load).
    void takeSnapshot();
    /// Stops m_scanThread and waits for a scan in progress; forgets its request and result (a new inbox).
    void stopScanThread();
    void reloadNow();
    /// Applies the root element's width/height/title/icon to the native window and takes its `renderer`
    /// (m_requestedRenderer). The icon's resource name goes into `watched`, so editing the file reloads.
    void applyRootWindowProps(lua::State* state, int rootRef, std::set<std::string>& watched);
    /// Reads, decodes and sets the native window's icon (a full resource name); reports why it can't.
    void applyWindowIcon(const std::string& name);
    /// Applies a size a script wrote to `window.width` / `window.height`.
    void applyPendingWindowSize();
    /// Runs the minimize, maximize, restore or fullscreen a caption button or a script asked for during the frame.
    void applyPendingWindowAction();
    /// What the window's hit test answers at (x, y) (window coordinates), from the drag areas the last frame published.
    [[nodiscard]] platform::WindowHit hitTest(float x, float y) const;
    void syncTitleBar();
    /// Saves the window's next presented frame as a PNG at `path`, then calls `done` from a post with "" or what
    /// failed.
    void captureScreenshot(std::filesystem::path path, std::function<void(std::string error)> done);
    /// EngineConfig::screenshot: takes it once the UI has settled (or at screenshotAfter), then quits. In step().
    void checkScreenshotOption();

    EngineConfig m_config;
    /// What the app is shown in: the backend's (EngineConfig::backend). Null in a program that links none.
    std::unique_ptr<platform::Window> m_window;
    const platform::Backend* m_backend = nullptr; ///< what made m_window
    TypeRegistry m_types;
    Renderer m_renderer{m_types, stackLayout()};
    ImageCache m_images{m_config.resources}; ///< what Image elements draw; outlives the ImGui context (see ~ImageCache)
    HostSettings m_settings{m_renderer};     ///< title, zoom, window size: what m_hooks set
    luaui::NativeHooks m_hooks;
    luaui::WindowObject m_windowObject{m_hooks}; ///< `ui.window`, in every Lua state
    lua::State* m_state = nullptr;
    /// m_state's ui.storage: each load gets its own, so the app it names (ApplicationWindow { app }) is that script's.
    /// Outlives the state (closed first).
    std::unique_ptr<Storage> m_storage;
    /// The root's `persist`: the window remembered between runs, in m_storage.
    WindowMemory m_windowMemory{[this] { return m_storage.get(); }};
    int m_rootRef = lua::noRef;
    int m_tickRef = lua::noRef;
    int m_overlayRef = lua::noRef;
    bool m_quit = false;
    bool m_quitCallbacksRan = false; ///< runQuitCallbacks() ran for the script that is loaded
    bool m_rendering = false;        ///< inside renderFrame()
    int m_framesRendered = 0; ///< counted only for EngineConfig::exitAfterFrames
    bool m_reload = false;
    bool m_reloadFresh = false; ///< the reload m_reload asks for starts every state fresh (requestFreshReload)
    int m_appliedWidth = 0;
    int m_appliedHeight = 0;
    /// The root's `renderer` at the last load: the window opens with it (unless EngineConfig::renderer says otherwise)
    /// after the first load; a reload that asks for another one is told it takes a restart.
    platform::GraphicsApi m_requestedRenderer = platform::GraphicsApi::Auto;
    std::optional<platform::GraphicsApi> m_openedWith; ///< what open() was asked for, once the window is open
    /// The root's `titleBar` at the last load: the window opens with it after the first load, like the renderer.
    bool m_requestedTitleBar = true;
    /// The window's size on the last frame it was neither maximized, minimized nor fullscreen (WindowState).
    std::pair<int, int> m_normalSize{0, 0};
    /// Whether the window was maximized on the last frame it wasn't fullscreen (or minimized): what leaving fullscreen
    /// returns to (SDL restores it), and what WindowState::maximized says while fullscreen, where SDL reports false.
    bool m_maximizedBeforeFullscreen = false;
    /// The root's `maximized` / `fullscreen`, read at each load and applied once, when the window first shows.
    bool m_openMaximized = false;
    bool m_openFullscreen = false;
    float m_themeScale = 0.0f; ///< dpiScale() the ImGui style was last built for
    std::pair<int, int> m_presentedSize{-1, -1}; ///< framebuffer size of the last presented frame
    float m_presentedScale = 0.0f;               ///< dpiScale() of the last presented frame
    FileSnapshot m_snapshot;
    ResourceTime m_snapshotTime; ///< when the scan of m_snapshot started
    struct ScanInbox;
    /// Where checkForChanges() leaves a scan request and m_scanThread its result; shared with the thread.
    std::shared_ptr<ScanInbox> m_scanInbox;
    /// Runs the scans (ScanInbox::scanLoop), started by the first one. Its own thread, not the background pool: an
    /// app's long-running runAsync tasks there would hold the scans up for as long as they run, and hot reload would
    /// stop.
    std::jthread m_scanThread;
    bool m_scanning = false; ///< a scan was requested: the loop waits for its post, not for the next check
    bool m_watching = false; ///< hot reload is on and some mount's files may change (Resources::mayChange)
    /// The resources the current Lua state read or loaded, and the current theme's fonts: watched for hot reload.
    /// Each load starts a set of its own (its state holds a pointer to it, see registerResources), which replaces this
    /// one when the load succeeds: a file the script no longer reads stops being watched. Never null.
    std::unique_ptr<std::set<std::string>> m_loaded = std::make_unique<std::set<std::string>>();
    std::chrono::steady_clock::time_point m_lastCheck;
    /// The memory overlay and its leak warnings (EngineConfig::memoryDiagnostics); none when off.
    std::optional<MemoryOverlay> m_memoryOverlay;
    /// The error overlay and the fresh-reload hotkey (EngineConfig::freshReloadHotkey).
    ReloadControls m_reloadControls{m_config.freshReloadHotkey};
    /// native.screenshot's requests: nullopt while pending, then "" or what failed (forgotten once read).
    std::map<std::int64_t, std::optional<std::string>> m_screenshots;
    std::int64_t m_nextScreenshot = 1;
    /// EngineConfig::screenshot: when the window opened, whether it was asked for, and whether it failed (exit code 1).
    std::chrono::steady_clock::time_point m_openedAt;
    /// The startup timeline (imlui.platform.startup): whether the first frame was presented, and the memory at rest logged.
    bool m_firstFramePresented = false;
    bool m_restReported = false;
    bool m_screenshotTaken = false;
    bool m_screenshotFailed = false;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// After a window event (a resize, a new scale, a restore, a reload), frames keep coming this long, as after input
/// other than hover (imlui.runtime.frame_request's inputSettleSeconds): layouts settle and transitions start.
constexpr double settleSeconds = inputSettleSeconds;
/// EngineConfig::screenshot without screenshotAfter: taken at the latest this long after the window opened (a spinner
/// never lets the UI settle).
constexpr double screenshotSettleLimit = 5.0;
/// Changed .lua files are looked for this often.
constexpr double fileCheckSeconds = 0.4;
/// While minimized, the loop wakes at most this often.
constexpr double minimizedSeconds = 0.1;

/// The largest root window width or height, in dp: `window.width`'s limit too, bigger than any screen and far from
/// overflowing an int once scaled to pixels.
constexpr double maxWindowExtent = 100000.0;

/// The resize band along the edges of a window without the title bar, dp (times the content scale, not the zoom): the
/// hit test resizes from there.
constexpr float resizeBorder = 6.0f;

/// The native window's icon when the root sets none: imlui's own (src/resources/icon/icon.png).
constexpr std::string_view defaultWindowIcon = "imlui:/icon/icon.png";

/// A root window width/height from the script as a whole number of dp: 0 (no size) unless finite and positive,
/// at most maxWindowExtent.
int windowExtent(double v) {
    if (!std::isfinite(v) || v <= 0.0) return 0;
    return static_cast<int>(std::min(v, maxWindowExtent));
}

void closeState(lua::State* state) {
    if (state) lua::close(state);
}

/// Gives the Lua pool's empty chunks back to the OS after a big drop (a page of thousands of elements left, then
/// collected); lua::trimMemory decides, and costs a few comparisons when it doesn't. Called outside every Lua call.
/// The C heap is left alone: _heapmin gave nothing back after the same drop.
void trimLuaMemory(lua::State* state) {
    if (!state) return;
    const std::size_t released = lua::trimMemory(state);
    if (released == 0) return;
    const lua::MemoryStats stats = lua::memoryStats(state);
    const auto mib = [](std::size_t bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); };
    log::info("lua memory: gave {:.1f} MiB back ({:.1f} MiB reserved, {:.1f} MiB of it free; {:.1f} MiB private)",
              mib(released), mib(stats.reserved), mib(stats.free), mib(platform::privateBytes().value_or(0)));
}

} // namespace

/// One scan's request (copies: the scan thread shares nothing else with the loop) and its result: the watched files'
/// times, and the cached images' (ImageCache::refresh).
struct Engine::ScanInbox {
    struct Request {
        Resources resources; ///< a copy: the mounts are shared and safe from any thread
        std::set<std::string> watched;
        std::vector<std::string> images;
        std::vector<std::string> unscanned; ///< EngineConfig::unscannedPrefixes
    };
    struct Result {
        FileSnapshot files;
        std::map<std::string, std::optional<ResourceTime>> images;
        /// The request's watched names: what the state had read when the scan was asked for. The result is compared
        /// against them, not against the loaded names when it arrives: a reload meanwhile replaced those with the new
        /// script's, and a name only the old one read since the last scan would look like a new file (a reload more).
        std::set<std::string> watched;
        ResourceTime takenAt; ///< when the scan started
        bool ok = false;      ///< false: the scan failed (out of memory); nothing to compare
    };
    std::mutex mutex;
    std::condition_variable_any wake; ///< a request was left
    std::optional<Request> request;   ///< guarded by `mutex`: set by checkForChanges(), taken by the scan thread
    std::optional<Result> result;     ///< guarded by `mutex`: set when the scan ended

    /// The scan thread: runs each request and leaves its result, until `stop`.
    static void scanLoop(const std::shared_ptr<ScanInbox>& inbox, const std::stop_token& stop);
};

void Engine::ScanInbox::scanLoop(const std::shared_ptr<ScanInbox>& inbox, const std::stop_token& stop) {
    for (;;) {
        std::optional<Request> request;
        {
            std::unique_lock lock{inbox->mutex};
            if (!inbox->wake.wait(lock, stop, [&] { return inbox->request.has_value(); })) return; // stopped
            request.swap(inbox->request);
        }
        Result result;
        result.takenAt = ResourceTime::clock::now(); // before the scan: an edit during it counts as after
        try {
            result.files = scanResources(request->resources, request->watched, request->unscanned);
            for (const auto& name : request->images)
                result.images.emplace(name, request->resources.modified(name));
            result.watched = std::move(request->watched);
            result.ok = true;
        } catch (const std::exception& e) { // out of memory: no result this time, the next scan tries again
            log::error("hot reload: scanning the files failed: {}", e.what());
        }
        request.reset(); // its copies go here, not under the lock
        if (stop.stop_requested()) return;
        {
            std::scoped_lock lock{inbox->mutex};
            inbox->result = std::move(result);
        }
        imlui::post([] {}); // wakes the loop (the free function: Engine::post would need `this`)
    }
}

Engine::Engine(EngineConfig config) : m_config{std::move(config)}, m_scanInbox{std::make_shared<ScanInbox>()} {
    // Debug builds on Windows: what the app leaves allocated is printed when the process exits (IMLUI_LEAK_REPORT=0
    // turns it off). See imlui.platform.leak_report.
    platform::enableExitLeakReport({.who = "imlui app", .failExitCode = 0});
    startup::mark("until Engine");
    registerBuiltinTypes(m_types);
    registerLinkedFeatureTypes(m_types); // the elements of the features the program links
    startup::mark("element types registered");
    m_renderer.setImages(&m_images);
    m_backend = linkedBackend(m_config.backend);
    if (!m_backend && !m_config.backend.empty()) {
        m_backend = linkedBackend();
        log::warn("backend '{}' isn't linked in this program (BACKENDS {})", m_config.backend, m_config.backend);
    }
    if (m_backend) {
        m_window = m_backend->makeWindow();
        m_hooks.backend = m_backend->name;
        if (m_backend->characters) {
            m_settings.fixZoom();
            m_renderer.setCharacters(true);
        }
    }
    m_images.setAsync(true); // decodes on the background pool: a large image no longer stalls a frame
    m_hooks.characters = [this] { return m_renderer.characters(); };
    m_hooks.quit = [this] { requestQuit(); };
    m_hooks.reload = [this] { requestReload(); };
    // native.injectLifecycle: the event goes through SDL as a phone's would (Window::simulateLifecycle), between
    // frames; with EngineConfig::injectedLifecycleKeepsFrames (the UI tests' watch mode) the app's part alone, as the
    // headless harness does, and the frames go on.
    m_hooks.lifecycle = [this](lua::State*, std::string_view name, double seconds) {
        const std::optional<Lifecycle> event = lifecycleNamed(name);
        if (!event) return false;
        std::function<void()> send;
        if (m_config.injectedLifecycleKeepsFrames)
            send = [this, e = *event] {
                handleLifecycle(m_state, e);
                requestFrame();
            };
        else
            send = [this, e = *event] { m_window->simulateLifecycle(e); };
        if (seconds > 0.0)
            addMainTimer(seconds, std::move(send)); // a C++ timer: it fires in the background too
        else
            post(std::move(send));
        return true;
    };
    // native.injectDeviceLoss: the window starts its renderer again, between frames.
    m_hooks.deviceLoss = [this](int failures) {
        post([this, failures] { m_window->simulateDeviceLoss(failures); });
    };
    // native.renderer(): nil while the first load runs, the window opening after it with the renderer it asks for.
    m_hooks.renderer = [this] { return m_window ? m_window->rendererInfo() : std::nullopt; };
    m_hooks.fullDebug = m_config.fullDebugLibrary;
    m_hooks.checkProps = m_config.unknownPropWarnings;
    m_hooks.args = m_config.scriptArguments;
    // native.screenshot(): the result waits in m_screenshots until the script reads it (screenshotResult).
    m_hooks.screenshot = [this](std::filesystem::path path) {
        const std::int64_t id = m_nextScreenshot++;
        m_screenshots[id] = std::nullopt;
        captureScreenshot(std::move(path), [this, id](std::string error) {
            if (const auto it = m_screenshots.find(id); it != m_screenshots.end()) it->second = std::move(error);
            requestFrame(); // for the script's wait
        });
        return id;
    };
    m_hooks.screenshotResult = [this](std::int64_t id) -> std::optional<std::string> {
        const auto it = m_screenshots.find(id);
        if (it == m_screenshots.end()) return "no such screenshot request";
        if (!it->second) return std::nullopt;
        std::string result = *std::move(it->second);
        m_screenshots.erase(it);
        return result;
    };
    m_settings.install(m_hooks); // zoom, window size
    m_types.registerOwnSingleton("window", m_windowObject);
    if (m_config.memoryDiagnostics)
        m_memoryOverlay.emplace(
            MemoryOverlayOptions{.hotkey = m_config.memoryOverlayHotkey, .open = m_config.memoryOverlayOpen});
}

Engine::~Engine() {
    stopScanThread();
    closeState(m_state);
}

TypeRegistry& Engine::types() { return m_types; }
Resources& Engine::resources() { return m_config.resources; }

void Engine::post(std::function<void()> fn) { imlui::post(std::move(fn)); }

void Engine::requestQuit() { m_quit = true; }
void Engine::requestReload() { m_reload = true; }
void Engine::requestFreshReload() { m_reload = m_reloadFresh = true; }
platform::Window& Engine::window() {
    if (!m_window) throw std::logic_error{"imlui: this program links no backend (BACKENDS gui or tui)"};
    return *m_window;
}

bool Engine::writeLuaDefinitions(const std::filesystem::path& dir) {
    const std::optional<std::string> prelude = m_config.resources.readText(luaPreludeDefinitions);
    if (!prelude) {
        log::error("Lua definitions: {} isn't in the resources", luaPreludeDefinitions);
        return false;
    }
    const std::optional<std::string> plugin = m_config.resources.readText(luaIdPlugin);
    if (!plugin) {
        log::error("Lua definitions: {} isn't in the resources", luaIdPlugin);
        return false;
    }
    if (const std::string error = imlui::writeLuaDefinitions(m_types, dir, *prelude, *plugin); !error.empty()) {
        log::error("Lua definitions: {}", error);
        return false;
    }
    // Each linked feature's (imlui.features.linked), as feature_<name>.lua; one left by a feature this program no
    // longer links is removed, so the editor doesn't offer what would raise "not linked".
    std::set<std::filesystem::path> written;
    for (const LinkedFeature& feature : linkedFeatures()) {
        const std::optional<std::string> text = m_config.resources.readText(featureDefinitionsResource(feature.name));
        if (!text) continue; // a feature with nothing for the editor
        const std::filesystem::path file = dir / std::format("feature_{}.lua", feature.name);
        written.insert(file.filename());
        // Unchanged: not written again (its time stays, for build steps), as writeLuaDefinitions does.
        std::string old;
        if (std::ifstream in{file, std::ios::binary}; in) old.assign(std::istreambuf_iterator<char>{in}, {});
        if (old == *text) continue;
        std::ofstream out{file, std::ios::binary | std::ios::trunc};
        out.write(text->data(), static_cast<std::streamsize>(text->size()));
        if (!out) {
            log::error("Lua definitions: can't write {}", pathToUtf8Lossy(file));
            return false;
        }
    }
    std::error_code listing;
    for (const auto& entry : std::filesystem::directory_iterator(dir, listing)) {
        const std::string name = pathToUtf8Lossy(entry.path().filename());
        if (name.starts_with("feature_") && name.ends_with(".lua") && !written.contains(entry.path().filename())) {
            std::error_code ignored;
            std::filesystem::remove(entry.path(), ignored);
        }
    }
    std::error_code ec;
    log::info("Lua definitions written to {}", pathToUtf8Lossy(std::filesystem::absolute(dir, ec)));
    return true;
}

int Engine::run() {
    startup::mark("main until Engine::run (config, types)");
    // A build step or CI job asked for the editor definitions: nothing to show.
    if (!m_config.luaDefinitions.empty()) {
        const bool written = writeLuaDefinitions(m_config.luaDefinitions);
        endSetupWork();
        return written ? 0 : 1;
    }
    // A program built with SKINS none (imlui_set_skins(<target> none)) has no skin to draw a window's UI with.
    if (!hasAnySkin()) {
        log::error("{}", noSkinsError("a window"));
        endSetupWork();
        return 1;
    }
    if (!m_window) {
        log::error("this program links no backend to show the app in: name gui or tui in its BACKENDS");
        endSetupWork();
        return 1;
    }
    // The window starts hidden: its title and size come from the script.
    platform::Window::Config wc = m_config.window;
    wc.visible = false;
    if (!m_config.screenshot.empty()) wc.activate = false; // nobody uses it: the focus stays where the user works
    if (!m_window->create(wc)) {
        log::error("failed to create the window");
        endSetupWork();
        return 1;
    }
    setScreenshotRun(!m_config.screenshot.empty());
    useBackendParts(m_backend->name); // what the linked features have for this backend (the system's file dialogs)
    {
        // However the loop leaves (an exception too), shutdown() tears down what it set up: the window (and with it the
        // ImGui context and the backend's textures) before ~Engine destroys the image cache, whose textures the
        // backend's shutdown still walks; the wake handlers before the window goes.
        struct Shutdown {
            Engine& engine;
            bool armed = true;
            ~Shutdown() {
                if (armed) engine.shutdown();
            }
        } shutdown{*this};
        if (!openWindow()) return 1;
        if constexpr (platform::hostOwnsLoop) {
            shutdown.armed = false; // the last step does it
            platform::startHostLoop([this] {
                if (step()) return true;
                runQuitCallbacks();
                this->shutdown();
                return false;
            });
            return 0;
        }
        while (step()) {}
        runQuitCallbacks();
    }
    if (m_screenshotFailed) return 1;
    // A smoke run (exitAfterFrames) fails when the script reported an error.
    if (m_config.exitAfterFrames > 0 && !luaui::errors().empty()) {
        log::error("exiting after {} frames with script errors", m_framesRendered);
        return 1;
    }
    return 0;
}

bool Engine::openWindow() {
    // The graphics device is most of the window's opening time: made in the background while the script loads, when the
    // renderer is fixed already (EngineConfig::renderer); else once the script has said which (below), never by guess.
    if (m_config.renderer) m_window->prepareRenderer(*m_config.renderer);
    m_framesRendered = 0; // the run before this one counted its own (shutdown() resets the rest)
    m_screenshotTaken = m_screenshotFailed = false;
    // Keep drawing while the OS blocks the loop (live window resize, a modal loop on Windows): the refresh callback
    // runs only inside waitEvents(), outside any frame, so the posted functions and due C++ timers run first, as the
    // loop would (they would stall for as long as the drag lasts otherwise).
    m_window->setRefreshCallback([this] {
        runPosted();
        runDueMainTimers();
        renderFrame();
    });
    // A phone's lifecycle (imlui.app.lifecycle): from the event poll, between frames.
    m_window->setLifecycleCallback([this](Lifecycle event) { onLifecycle(event); });
    // The OS's colors: read before the script loads, so a theme that follows them (dark = "system", dynamicColor) has
    // them at once, and again when they change.
    m_window->setSystemThemeCallback([this] { refreshSystemColors(); });
    refreshSystemColors();
    m_window->setLocaleCallback([this] {
        refreshDatePreferences();
        refreshSystemLanguages();
    });
    // The images' pixels were on the lost graphics device alone: decoded again. And the whole frame, as a new size.
    m_window->setRendererResetCallback([this] {
        m_images.clear();
        m_presentedSize = {-1, -1};
        requestFramesFor(settleSeconds);
    });
    m_images.setMaxTextureSize([this] { return m_window->maxTextureSize(); });
    refreshDatePreferences();
    refreshSystemLanguages();
    // Moved to a monitor with another DPI: the next frame re-applies the theme.
    m_window->setContentScaleCallback([](float scale) {
        setContentScale(scale);
        requestFramesFor(settleSeconds);
    });
    setContentScale(m_window->contentScale());
    for (const auto& line : m_config.resources.describe())
        log::info("mount {}", line);
    startup::mark("system colors, locale, content scale");
    loadFonts(m_config.resources);
    startup::mark("fonts");
    setMissingIconWarnings(m_config.missingIconWarnings);
    loadIcons(m_config.resources);
    startup::mark("icons");
    if (const std::string design{m_backend->design}; hasDesign(design)) {
        setDefaultDesign(design);
    } else if (!design.empty()) {
        log::warn("the {} backend is drawn for the skin '{}', which this program doesn't link (SKINS): using '{}'",
                  m_backend->name, design, defaultDesign());
    }
    setTheme(defaultTheme());
    applyPendingTheme();
    startup::mark("default theme");
    m_themeScale = dpiScale();

    // Embedded files and .pak archives never change: with nothing else mounted, there is nothing to poll for. The first
    // scan is taken before the first load, so an edit made while the script loads (or before the window shows) is a
    // change on the first poll: a script file has its time from before the load, and a name read while loading counts
    // as changed when its time is at or after the scan (resourcesChanged).
    m_watching = hasThreads && m_config.hotReload && m_config.resources.mayChange(); // the scan has a thread
    if (m_watching) takeSnapshot();
    reloadNow();
    startup::mark("script loaded");
    if (startup::enabled()) {
        // The program's own memory, before the graphics driver's (the device and the window are most of it).
        startup::reportMemory("before the window (no graphics driver yet)");
        startup::mark("memory counted (the timeline's own cost)");
    }
    // The renderer is the script's choice, so the OS window opens only now (hidden): what the load set on it (title,
    // size, icon) was kept for it.
    const platform::GraphicsApi renderer = m_config.renderer.value_or(m_requestedRenderer);
    // Without the system title bar: the hit test tells the OS where the window's edges and drag areas are.
    m_window->setTitleBar(m_requestedTitleBar);
    m_window->setHitTest([this](float x, float y) { return hitTest(x, y); });
    window_drag::clear();
    m_window->prepareRenderer(renderer); // the device made while the OS window is created
    if (!m_window->open(renderer)) {
        log::error("failed to create the window");
        return false;
    }
    m_openedWith = renderer;
    // A caption button or a script asks for these (imlui.ui.window_controls): a close at once, the others after the
    // frame (resizing inside it would lay it out at two sizes), from the requests noted.
    setWindowActionHandler([this](WindowAction action) {
        if (action == WindowAction::Close) m_window->requestClose();
        requestFrame();
    });
    applyPendingWindowSize(); // a script that sets the window's size while loading wins over its root size
    m_window->center();
    m_window->keepInWorkArea();
    // The script's theme now, so the title bar has its colors before the window first shows.
    if (applyPendingTheme()) watchThemeFonts();
    syncTitleBar();
    startup::mark("window set up (size, theme, title bar)");
    if (m_config.window.visible) m_window->show(); // else the host shows it
    startup::mark("window shown");
    // The root's maximized / fullscreen: from its normal size (centered above), which a restore then returns to. Noted
    // now: no frame sees the window at that size before it maximizes.
    m_normalSize = m_window->scaledSize();
    m_maximizedBeforeFullscreen = m_openMaximized;
    if (m_openMaximized) m_window->maximize();
    if (m_openFullscreen) m_window->setFullscreen(true);
    m_lastCheck = std::chrono::steady_clock::now();

    // On-demand rendering: sleep in waitEvents() until input arrives or the next
    // requested frame, Lua timer, C++ main timer or file check is due, and render only then.
    setFrameWakeHandler([this] { m_window->wake(); });
    // With vsync off, at most the monitor's refresh rate (vsync paces it otherwise): an animation asks for a frame
    // every frame, and nothing else would stop it from rendering as fast as the CPU and GPU go. Kept up to date in
    // the loop: the window may move to a monitor with another rate (refreshRate() is cached until it moves). A benchmark
    // turns it off (EngineConfig::capFrameRate).
    capFrameRate();
    requestFramesFor(settleSeconds);
    // From here on a post() from any thread wakes the loop. Functions posted before run() are run below, first.
    setPostWakeHandler([this] { m_window->wake(); });
    m_openedAt = std::chrono::steady_clock::now();
    return true;
}

void Engine::captureScreenshot(std::filesystem::path path, std::function<void(std::string error)> done) {
    // The frame comes from inside present(): encoded and written from a post, after the frame.
    m_window->captureNextFrame([path = std::move(path), done = std::move(done)](platform::FrameCapture frame) {
        imlui::post([path, done, frame = std::move(frame)] { // the free one: Engine::post needs `this`
            std::string error = frame.error;
            if (error.empty()) {
                const std::vector<std::byte> png = encodePng(frame.width, frame.height, frame.rgba);
                if (png.empty())
                    error = "the frame couldn't be encoded as a PNG";
                else {
                    std::filesystem::path temp = path;
                    temp += ".partial";
                    error = platform::replaceFileAtomically(path, temp,
                                                            {reinterpret_cast<const char*>(png.data()), png.size()});
                }
            }
            if (!error.empty()) error = std::format("screenshot {}: {}", pathToUtf8Lossy(path), error);
            done(std::move(error));
        });
    });
    requestFrame();
}

void Engine::checkScreenshotOption() {
    if (m_config.screenshot.empty() || m_screenshotTaken) return;
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_openedAt).count();
    // A decode in the background asks for a frame only once it is done.
    const auto settled = [&] { return std::isinf(secondsUntilFrame()) && m_images.pendingCount() == 0; };
    const bool due = m_config.screenshotAfter ? elapsed >= *m_config.screenshotAfter
                                              : elapsed >= screenshotSettleLimit || settled();
    if (!due) return;
    m_screenshotTaken = true;
    captureScreenshot(m_config.screenshot, [this](std::string error) {
        if (error.empty())
            log::info("screenshot saved to {}", pathToUtf8Lossy(m_config.screenshot));
        else {
            log::error("{}", error);
            m_screenshotFailed = true;
        }
        m_quit = true;
    });
}

void Engine::capFrameRate() {
    if (!m_config.window.vsync && m_config.capFrameRate)
        setMinFrameInterval(1.0 / unsyncedFrameRate(m_window->refreshRate()));
}

bool Engine::step() {
    if (m_window->shouldClose() || m_quit) return false;
    runPosted();
    runDueMainTimers();
    // In the background (a phone's): no frames, file checks, reloads nor image sweeps until the app is back (the
    // frame requests wait for it). Posts and C++ timers still run; the OS's events and the posts wake the loop. On
    // Android, SDL blocks it in the poll anyway until the app is back (SDL_HINT_ANDROID_BLOCK_ON_PAUSE).
    const bool background = m_window->background();
    if (!background) {
        checkForChanges();
        if (m_reload) {
            m_reload = false;
            reloadNow();
            requestFramesFor(settleSeconds);
        }
    }
    capFrameRate();
    if (!background) checkScreenshotOption();
    // The startup timeline's memory at rest: 3 s after the window opened (an animated page never idles).
    if (startup::enabled() && !m_restReported && m_firstFramePresented &&
        std::chrono::steady_clock::now() - m_openedAt >= std::chrono::seconds{3}) {
        m_restReported = true;
        const MemoryStats stats = memoryStats(m_state);
        const auto mb = [](std::size_t bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); };
        startup::reportMemory("at rest", std::format("of them the font atlas {:.1f} MB, the Lua heap {:.1f} MB, "
                                                     "{} images {:.1f} MB, {} ImGui textures",
                                                     mb(stats.fontAtlasBytes), mb(stats.luaHeapBytes),
                                                     stats.imageEntries, mb(stats.imageBytes), stats.imguiTextures));
    }
    double wait = std::min(secondsUntilFrame(), secondsUntilFileCheck());
    if (m_window->minimized() && !m_config.window.drawMinimized) wait = std::max(wait, minimizedSeconds);
    if (!m_config.screenshot.empty() && !m_screenshotTaken) // woken for the screenshot's time
        wait = std::min(
            wait,
            std::max(0.0, m_config.screenshotAfter.value_or(screenshotSettleLimit) -
                              std::chrono::duration<double>(std::chrono::steady_clock::now() - m_openedAt).count()));
    // Images not drawn for their idle time are released while the app sleeps too (one wake per batch).
    wait = std::min(wait, m_images.secondsUntilIdleSweep());
    if (startup::enabled() && !m_restReported) // woken for the timeline's memory at rest
        wait = std::min(wait, std::max(0.05, 3.0 - std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                                                                 m_openedAt).count()));
    if (background) wait = std::numeric_limits<double>::infinity();
    wait = std::min(wait, secondsUntilMainTimer()); // C++ timers fire on time, minimized too: they don't render
    // Again: what ran above (a post, a timer, a reload) may have asked to quit, and nothing would wake the loop for it.
    if (m_window->shouldClose() || m_quit) return false;
    setLoopAwake(false);
    const platform::Window::Received received = m_window->waitEvents(platform::hostOwnsLoop ? 0.0 : wait);
    setLoopAwake(true);
    // Pointer motion alone asks for a few frames, other input for the settle period (imlui.runtime.frame_request).
    if (received == platform::Window::Received::Input)
        requestInputFrames(InputKind::Other);
    else if (received == platform::Window::Received::Hover)
        requestInputFrames(InputKind::Hover);
    runPosted();        // may notify() and so request a frame
    runDueMainTimers(); // likewise (a delay() settling)
    if (m_window->background()) return true;
    if (secondsUntilFrame() > 0.0 && m_images.secondsUntilIdleSweep() <= 0.0)
        m_images.sweepIdle(); // asks for the frame in which the backend destroys their textures
    if (secondsUntilFrame() <= 0.0) {
        if (nothingShown()) {
            tickWhileMinimized(); // not a frame rendered: exitAfterFrames doesn't count it
            return true;
        }
        renderFrame();
        if (m_config.exitAfterFrames > 0 && ++m_framesRendered >= m_config.exitAfterFrames) m_quit = true;
    }
    return true;
}

bool Engine::nothingShown() const {
    // The main viewport is the app window: any other one is an OS window of its own, which may still be on screen.
    return m_window->minimized() && !m_config.window.drawMinimized && ImGui::GetCurrentContext() &&
           ImGui::GetPlatformIO().Viewports.Size <= 1;
}

void Engine::tickWhileMinimized() {
    m_rendering = true; // the same Lua runs as in a frame: what the OS reports meanwhile waits for its end, as then
    struct Ticking {
        bool& flag;
        ~Ticking() { flag = false; }
    } ticking{m_rendering};
    trimLuaMemory(m_state);
    // The requests this tick serves are dropped, as a frame's are: an animation that asked for the next frame doesn't
    // run (no tree renders it) and so doesn't ask again, and the loop sleeps until a timer, input or the restore.
    beginFrameRequests();
    runTick();
    // What a timer asked of the window, as after a frame: `window:restore()` from a timer brings it back.
    applyPendingWindowSize();
    applyPendingWindowAction();
}

void Engine::onLifecycle(Lifecycle event) {
    // SDL sends them from the event poll, never inside a frame; one that came there anyway waits for the frame's end.
    if (m_rendering) {
        post([this, event] { onLifecycle(event); });
        return;
    }
    handleLifecycle(m_state, event);
    switch (event) {
    case Lifecycle::Foreground:
        refreshSystemColors(); // the wallpaper (Android's dynamic colors) may have changed meanwhile
        refreshDatePreferences();
        refreshSystemLanguages();
        // A full frame, laid out again: the surface may be a new one, its size another (rotated meanwhile).
        m_presentedSize = {-1, -1};
        requestFramesFor(settleSeconds);
        break;
    case Lifecycle::Terminating:
        // The last chance: Android waits a second at most for the loop to end once the activity is destroyed.
        runQuitCallbacks();
        requestQuit();
        break;
    case Lifecycle::Background:
    case Lifecycle::LowMemory: break;
    }
}

void Engine::refreshSystemColors() {
    if (m_rendering) {
        post([this] { refreshSystemColors(); });
        return;
    }
    static_assert(platform::androidSystemPalettesCount == systemPaletteColors);
    const platform::SystemAppearance appearance = platform::readSystemAppearance();
    SystemColors read{.dark = appearance.dark,
                      .palettes = systemPalettesFrom(appearance.palettes),
                      .highContrast = appearance.highContrast,
                      .reducedMotion = appearance.reducedMotion};
    if (const auto& c = appearance.contrastColors)
        read.contrast = ContrastColors{.window = colorFromRgb(c->window),
                                       .text = colorFromRgb(c->text),
                                       .highlight = colorFromRgb(c->highlight),
                                       .highlightText = colorFromRgb(c->highlightText),
                                       .link = colorFromRgb(c->link),
                                       .disabledText = colorFromRgb(c->disabledText)};
    if (!setSystemColors(std::move(read))) return;
    const SystemColors& colors = systemColors();
    log::info("system colors: {}{}{}, {}", colors.dark ? (*colors.dark ? "dark" : "light") : "light or dark unknown",
              colors.highContrast == true ? ", high contrast" : "",
              colors.reducedMotion == true ? ", reduced motion" : "",
              colors.palettes ? "dynamic color palettes (accent1 600: " + toHex(colors.palettes->accent1.stops[8]) + ")"
                              : std::string{"no dynamic color"});
    requestFramesFor(settleSeconds);
    if (!m_state) return; // before the script loads: its theme reads them as it is made
    lua::StackGuard guard{m_state};
    constexpr std::string_view call = R"(local f = require("imlui").__systemColors; if f then f() end)";
    if (lua::loadbuffer(m_state, call, "=imlui.systemColors") != lua::ok) {
        luaui::reportError(std::string{lua::tostring(m_state, -1)});
        return;
    }
    luaui::safeCall(m_state, 0, 0);
}

void Engine::refreshDatePreferences() {
    const platform::DatePreferences read = platform::readDatePreferences();
    calendar::Preferences p;
    if (read.firstWeekday) p.firstDayOfWeek = static_cast<calendar::Weekday>(*read.firstWeekday);
    p.hour24 = read.hour24;
    if (read.order) {
        switch (*read.order) {
        case platform::DatePreferences::Order::YearMonthDay: p.dateFormat = "yyyy-MM-dd"; break;
        case platform::DatePreferences::Order::DayMonthYear: p.dateFormat = "dd/MM/yyyy"; break;
        case platform::DatePreferences::Order::MonthDayYear: p.dateFormat = "MM/dd/yyyy"; break;
        }
    }
    if (calendar::setPlatformPreferences(std::move(p))) requestFramesFor(settleSeconds);
}

void Engine::refreshSystemLanguages() {
    if (m_rendering) {
        post([this] { refreshSystemLanguages(); });
        return;
    }
    if (!language::setSystemLanguages(platform::readSystemLanguages()) || !m_state) return;
    lua::StackGuard guard{m_state};
    constexpr std::string_view call = R"(local f = require("imlui").__systemLanguages; if f then f() end)";
    if (lua::loadbuffer(m_state, call, "=imlui.systemLanguages") != lua::ok) {
        luaui::reportError(std::string{lua::tostring(m_state, -1)});
        return;
    }
    luaui::safeCall(m_state, 0, 0);
}

void Engine::runQuitCallbacks() {
    m_windowMemory.save();
    if (!m_state || std::exchange(m_quitCallbacksRan, true)) return;
    runQuitHooks(m_state);
}

void Engine::endSetupWork() {
    shutdownBackground();
    clearPosted();
    clearMainTimers();
}

void Engine::shutdown() {
    setPostWakeHandler({}); // before the window goes: waits for a worker inside the handler
    // The linked features close what they opened, while the state lives (the notifications: the platform's connection
    // and Linux's listening thread, shown ones stay; a tap from now on isn't heard, a second run() initializes it again
    // on its first notify(). The file dialogs: one still open has its future cancelled; its answer, if it still comes,
    // is dropped).
    featuresShutdown();
    // Still waiting: dropped, like the posts (a capture may post). Before the state closes: a dropped delay cancels
    // itself, which may resume a coroutine in it.
    clearMainTimers();
    clearPosted(); // still queued: dropped (they may refer to the Lua state closed below)
    setFrameWakeHandler({});
    setMinFrameInterval(0.0);
    log::info("shutting down");
    closeState(m_state);
    m_state = nullptr;
    m_storage.reset();
    // What the dropped timers resumed (and the state's finalizers) may have added timers, posts and frame requests:
    // dropped too, or the next run() (tests run several) would start with them.
    clearMainTimers();
    clearPosted();
    clearFrameRequests();
    m_window->setRefreshCallback({});
    m_window->setContentScaleCallback({});
    m_window->setLifecycleCallback({});
    m_window->setSystemThemeCallback({});
    m_window->setRendererResetCallback({});
    m_images.setMaxTextureSize({});
    m_window->setHitTest({});
    setWindowActionHandler({});
    setWindowState({});
    window_drag::clear();
    // The cached images' textures go with the window (its backend destroys them): dropped first, so a second run()
    // decodes them again instead of drawing textures of a context that's gone.
    m_images.clear();
    windows::clear(); // what the closed state's elements released: their windows go with the context
    m_window->destroy();
    useBackendParts({});
    m_openedWith.reset();
    m_requestedRenderer = platform::GraphicsApi::Auto;
    m_requestedTitleBar = true;
    clearFontLibrary();
    clearIcons(); // their fonts went with the atlas, and the resources may go with the config
    // The background pool: tokens stopped, queued tasks dropped, workers joined (or detached after a second). After
    // the window went, so a slow task doesn't keep it on screen; after the state closed, so the elements' own tasks
    // were already stopped by their deaths. What they posted meanwhile is dropped (their objects are dead or unused).
    shutdownBackground();
    // A scan still in flight is waited for and forgotten (its post is dropped just below).
    stopScanThread();
    clearPosted();
    clearMainTimers();
    // What this run left, so a second run() on the same Engine starts as the first did. The frame count is reset when
    // the next run starts: run() reports it after this.
    m_quit = false;
    m_quitCallbacksRan = false;
    m_screenshots.clear();
    m_reload = m_reloadFresh = false;
    m_rootRef = m_tickRef = m_overlayRef = lua::noRef; // references into the state closed above
    m_appliedWidth = m_appliedHeight = 0;               // the next window gets the root's size again
    m_watching = false;
    m_snapshot.clear();
    m_loaded = std::make_unique<std::set<std::string>>();
    m_presentedSize = {-1, -1};
    m_presentedScale = 0.0f;
    m_normalSize = {0, 0};
    m_openMaximized = m_openFullscreen = m_maximizedBeforeFullscreen = false;
    m_windowMemory.reset();
}

// ------------------------------------------------------------ frame

void Engine::renderFrame() {
    m_rendering = true;
    struct Rendering {
        bool& flag;
        ~Rendering() { flag = false; }
    } rendering{m_rendering};
    // Before the frame, outside every Lua call (the posts and timers ran, ui.__tick hasn't): the memory a collection
    // freed since the last frame (a big page left) goes back to the OS.
    trimLuaMemory(m_state);
    // A new window size (a resize, maximize) or scale: layouts that place children by their sizes on the last frame
    // (a Row, a stack's align, the TopAppBar, a branch the new size class switches on) are a frame late. Such a frame
    // is drawn again before it's shown: a live resize presents one frame per size, which would show each size laid
    // out for the one before. A frame that rendered nothing stale is presented as it is (one pass: the common case).
    const std::pair<int, int> size = m_window->framebufferSize();
    for (int pass = 1;; ++pass) {
        const std::uint64_t stale = layout::staleCount();
        renderPass();
        const bool changed = size != m_presentedSize || dpiScale() != m_presentedScale;
        if (!changed || pass >= resizePasses || layout::staleCount() == stale) break;
    }
    if (!m_firstFramePresented) startup::mark("first frame built (layout, render)");
    m_window->present();
    if (!m_firstFramePresented) {
        m_firstFramePresented = true;
        startup::mark("first frame presented");
        startup::report();
    }
    m_presentedSize = size;
    m_presentedScale = dpiScale();
    m_images.collect(); // textures the backend destroyed while drawing this frame
    windows::collect(); // the child windows of elements that died (imlui.runtime.owned_windows)
    if (!m_renderer.windowTitle().empty()) m_window->setTitle(m_renderer.windowTitle());
    applyPendingWindowSize();
    // A press on a drag area that came before the hit test knew the point.
    if (const std::optional<ImVec2> press = window_drag::takePress()) m_window->dragFromPress(press->x, press->y);
    applyPendingWindowAction();
}

void Engine::renderPass() {
    beginFrameRequests(); // requests made from here on are for the next frame
    syncScale();
    // The window as this frame sees it: a TitleBar's restore glyph and dimmed buttons, `window.maximized` bindings.
    if (!m_window->maximized() && !m_window->minimized() && !m_window->fullscreen()) m_normalSize = m_window->scaledSize();
    if (!m_window->minimized() && !m_window->fullscreen()) m_maximizedBeforeFullscreen = m_window->maximized();
    setWindowState({.maximized = m_window->fullscreen() ? m_maximizedBeforeFullscreen : m_window->maximized(),
                    .fullscreen = m_window->fullscreen(),
                    .normalWidth = m_normalSize.first,
                    .normalHeight = m_normalSize.second,
                    .focused = m_window->focused(),
                    .titleBar = m_window->titleBar()});
    if (!m_window->minimized())
        m_windowMemory.note({.width = m_normalSize.first,
                             .height = m_normalSize.second,
                             .maximized = m_maximizedBeforeFullscreen,
                             .fullscreen = m_window->fullscreen() && !fullscreenBorrowed(),
                             .zoom = zoom()});
    // The system bars' and cutout's insets (all 0 on a desktop): the main viewport's work rect keeps out of them.
    const platform::Window::Insets safe = m_window->safeArea();
    setPlatformSafeArea({safe.top, safe.right, safe.bottom, safe.left});
    touch::routeWheel(); // the wheel over a row that scrolls only sideways: before ImGui hands it out in NewFrame
    m_window->beginFrame();
    // The on-screen keyboard's height for this frame (0 on a desktop): the work rect ends above it too. A new height
    // lays the content out again, and layouts placed by last frame's sizes settle over the next frames.
    const float keyboardBefore = keyboard::inset();
    keyboard::beginFrame();
    if (keyboard::inset() != keyboardBefore) requestFramesFor(settleSeconds);
    applySafeArea();
    m_windowObject.frameBegan(); // `window`'s on<Name>Changed for what changed since the last frame
    renderTree();
    // The field being typed in stays in view above the keyboard: its windows scroll on the next frame.
    if (keyboard::keepActiveInputInView()) requestFrame();
    // The error overlay and the fresh-reload hotkey: the reload runs between frames.
    switch (m_reloadControls.frame()) {
    case ReloadRequest::None: break;
    case ReloadRequest::Reload: requestReload(); break;
    case ReloadRequest::Fresh: requestFreshReload(); break;
    }
    // After the tree, outside it: a window of its own, which asks for frames only while open.
    if (m_memoryOverlay) m_memoryOverlay->frame(m_state, clockTime());
    // ImGui's own InputText (the ImGuiDemo element's demo window) blinks its caret without asking for frames: the frame
    // of its next blink. imlui's text editor asks for its own.
    if (const ImGuiContext& g = *ImGui::GetCurrentContext(); g.ActiveId != 0 && g.InputTextState.ID == g.ActiveId)
        requestFrameAfter(widgets::secondsToCaretBlink(g.InputTextState.CursorAnim));
    // Held buttons: repeat buttons, drags that pause, press animations.
    if (ImGui::IsAnyMouseDown()) requestFrameAfter(1.0 / 30.0);
    // The frame's drag areas, for the hit test the OS runs between frames (imlui.ui.window_drag).
    window_drag::publish();
    const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    syncTitleBar();
    m_window->draw(bg.x, bg.y, bg.z);
}

void Engine::syncTitleBar() {
    // The OS title bar follows the theme: its window background and text colors (any preset, light or dark).
    const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    const ImVec4 fg = ImGui::GetStyle().Colors[ImGuiCol_Text];
    m_window->setTitleBarColors({bg.x, bg.y, bg.z}, {fg.x, fg.y, fg.z});
}

void Engine::applyPendingWindowSize() {
    const std::optional<std::pair<float, float>> size = m_settings.takePendingWindowSize();
    if (!size) return;
    // The layout's dp at the zoom the next frame has: dp at 100 % (scaled by the monitor content scale, like the root
    // window's width/height) times that zoom.
    // What wasn't written (0) stays as the window has it.
    const float z = m_settings.zoom();
    const auto [width, height] = m_window->scaledSize();
    m_window->setScaledSize(size->first > 0.0f ? static_cast<int>(std::lround(size->first * z)) : width,
                            size->second > 0.0f ? static_cast<int>(std::lround(size->second * z)) : height);
    m_window->keepInWorkArea(); // a "phone preview" toggle must not push the window off-screen
    requestFramesFor(settleSeconds);
}

void Engine::applyPendingWindowAction() {
    const WindowRequests r = takeWindowRequests();
    if (!r.maximized && !r.fullscreen && !r.minimize && !r.restore) return;
    // What the frame asked for last, from what the window is now: a maximize and a restore in one frame do nothing.
    if (r.fullscreen && *r.fullscreen != m_window->fullscreen()) m_window->setFullscreen(*r.fullscreen);
    if (r.restore || (r.maximized == false && m_window->maximized()))
        m_window->restore();
    else if (r.maximized == true && !m_window->maximized())
        m_window->maximize();
    if (r.minimize) m_window->minimize();
    requestFramesFor(settleSeconds);
}

platform::WindowHit Engine::hitTest(float x, float y) const {
    // Fullscreen: no edges to resize by and no drag areas (a drag would pull the window out of it). The app's own.
    if (m_window->fullscreen()) return platform::WindowHit::Normal;
    const auto [w, h] = m_window->size();
    // The band is in screen coordinates like the point: dp times the monitor's content scale (not the zoom).
    return platform::windowHitTest(x, y, static_cast<float>(w), static_cast<float>(h), m_window->maximized(),
                                   std::round(resizeBorder * contentScale()), window_drag::areas());
}

void Engine::syncScale() {
    if (const std::optional<float> z = m_settings.takePendingZoom()) setZoom(*z);
    // applyPendingTheme() builds the style at the current scale, so only a
    // scale change without a new theme needs the current one re-applied.
    const bool applied = applyPendingTheme();
    if (applied) watchThemeFonts();
    if (!applied && dpiScale() != m_themeScale) {
        log::info("scale {:.2f} (content scale {:.2f} x zoom {:.2f})", dpiScale(), contentScale(), zoom());
        reapplyTheme();
    }
    m_themeScale = dpiScale();
}

void Engine::watchThemeFonts() {
    const FontSet& fonts = theme().fonts;
    auto watch = [&](const std::string& name) {
        if (const auto canonical = normalizeName(name)) m_loaded->insert(*canonical);
    };
    watch(fonts.regular);
    watch(fonts.medium);
    for (const auto& name : fonts.fallback)
        watch(name);
    for (const auto& [key, name] : fonts.named)
        watch(name);
}

double Engine::secondsUntilFileCheck() const {
    // A scan in flight posts when it is done, which wakes the loop.
    if (!m_watching || m_scanning) return std::numeric_limits<double>::infinity();
    const std::chrono::duration<double> since = std::chrono::steady_clock::now() - m_lastCheck;
    return std::max(0.0, fileCheckSeconds - since.count());
}

void Engine::renderTree() {
    if (!m_state || m_rootRef == lua::noRef) return;
    lua::StackGuard guard{m_state};
    // The keys pressed for the Shortcuts on screen until now, before the onFrame callbacks and the tree.
    m_renderer.beginFrame();
    runTick();
    // Protected: a Lua error that escapes an unprotected call while rendering is reported, not a panic (abort).
    lua::rawgeti(m_state, lua::registryIndex, m_rootRef);
    luaui::renderProtected(m_state, 1, [this](lua::State* state) { m_renderer.render(state, 1); });
    lua::settop(m_state, 0);
    if (m_overlayRef != lua::noRef) {
        // ui.__overlays: snackbars and other app-level overlays
        lua::rawgeti(m_state, lua::registryIndex, m_overlayRef);
        luaui::renderProtected(m_state, 1,
                               [this](lua::State* state) { m_renderer.renderChildren(luaui::Node{state, 1}); });
        lua::settop(m_state, 0);
    }
    // A drag and drop's preview, over everything, and its end.
    m_renderer.finishFrame(m_state);
    // A Back press nothing in the tree took: a text field, a menu, else the app's onBack handlers (ui.__back).
    if (back::finishFrame()) runBackHandlers();
}

void Engine::runTick() {
    if (!m_state || m_tickRef == lua::noRef) return;
    lua::StackGuard guard{m_state};
    // ui.__tick runs due timers and returns the seconds until the next one.
    lua::rawgeti(m_state, lua::registryIndex, m_tickRef);
    lua::pushnumber(m_state, clockTime());
    if (luaui::safeCall(m_state, 1, 1) && lua::isnumber(m_state, -1)) requestFrameAfter(lua::tonumber(m_state, -1));
    lua::settop(m_state, 0);
}

void Engine::runBackHandlers() {
    constexpr std::string_view back = R"(local back = require("imlui").__back; if back then back() end)";
    if (lua::loadbuffer(m_state, back, "=imlui.back") != lua::ok) {
        luaui::reportError(std::string{lua::tostring(m_state, -1)});
        lua::settop(m_state, 0);
        return;
    }
    luaui::safeCall(m_state, 0, 0);
    lua::settop(m_state, 0);
}

// ------------------------------------------------------------ loading

void Engine::checkForChanges() {
    if (!m_watching) return;
    if (m_scanning) {
        std::optional<ScanInbox::Result> result;
        {
            std::scoped_lock lock{m_scanInbox->mutex};
            result.swap(m_scanInbox->result);
        }
        if (!result) return; // still running
        m_scanning = false;
        m_lastCheck = std::chrono::steady_clock::now(); // the next scan 400 ms after this one ended
        if (!result->ok) return;
        // A changed image is decoded again at its next use; no reload needed.
        if (m_images.refresh(result->images) > 0) requestFramesFor(settleSeconds);
        if (resourcesChanged(m_snapshot, result->files, result->watched, m_snapshotTime, m_config.unscannedPrefixes))
            m_reload = true;
        m_snapshot = std::move(result->files);
        m_snapshotTime = result->takenAt;
        return;
    }
    if (std::chrono::steady_clock::now() - m_lastCheck < std::chrono::duration<double>(fileCheckSeconds)) return;
    // Off the main thread: listing a directory mount walks its folders and checks every file against its selection,
    // and timing every watched file is a stat each. The scan works on copies and leaves its result in the inbox; its
    // post wakes the loop, whose next checkForChanges() takes it.
    if (!m_scanThread.joinable())
        m_scanThread = std::jthread{[inbox = m_scanInbox](std::stop_token stop) { ScanInbox::scanLoop(inbox, stop); }};
    {
        std::scoped_lock lock{m_scanInbox->mutex};
        m_scanInbox->request =
            ScanInbox::Request{m_config.resources, *m_loaded, m_images.names(), m_config.unscannedPrefixes};
    }
    m_scanInbox->wake.notify_one();
    m_scanning = true;
}

void Engine::takeSnapshot() {
    m_snapshotTime = ResourceTime::clock::now(); // before the scan: an edit during it counts as after
    m_snapshot = scanResources(m_config.resources, *m_loaded, m_config.unscannedPrefixes);
}

void Engine::stopScanThread() {
    if (m_scanThread.joinable()) {
        m_scanThread.request_stop(); // wakes its wait; a scan in progress ends first (a walk and a stat per file)
        m_scanThread.join();
    }
    m_scanThread = {};
    m_scanning = false;
    m_scanInbox = std::make_shared<ScanInbox>();
}

void Engine::reloadNow() {
    luaui::clearErrors();
    luaui::saveStates(m_state);
    // The old script's states, carried over to the new one (taken before the new state's setup relinks the
    // singletons), unless this reload starts them fresh. A failed load leaves the old state as it was: taking the
    // snapshot only reads it, and a fresh request stays for the next attempt (cleared once a load succeeds).
    const bool fresh = m_reloadFresh;
    const luaui::CarriedStates carried =
        m_state && m_config.keepState && !fresh ? luaui::CarriedStates::take(m_state) : luaui::CarriedStates{};
    // And the UI states of the elements that keep theirs (`keepUiState`), which the new script's elements take as they
    // are built: pending from before the load, dropped if it fails (the old elements were only read).
    (m_state && m_config.keepState && !fresh && !carried.fresh() ? CarriedUiStates::take(m_state) : CarriedUiStates{})
        .give();
    lua::State* state = nullptr;
    int root = lua::noRef;
    int tick = lua::noRef;
    int overlays = lua::noRef;
    // What this load reads: a set of its own, so the names only the previous script read drop out (see m_loaded).
    auto loadedNames = std::make_unique<std::set<std::string>>();
    // Its own storage too: the new script names its app when its ApplicationWindow is made. Destroyed after the state
    // when the load fails (the state is closed inside the attempt).
    auto storage = std::make_unique<Storage>(m_config.storageDir);
    // A transaction over the host settings: the script starts from the default theme, and when
    // it fails, what it set while loading (the theme, the title, the zoom, the window size, ...) is undone.
    const bool ok = m_settings.reload([&] {
        state = lua::newstate();
        if (!state) {
            luaui::reportError("cannot create a Lua state: out of memory");
            return false;
        }
        lua::atpanic(state, &luaui::panicHandler); // an error outside every protected call: log why before the abort
        bool loaded = false;
        // All of the setup runs protected: a Lua error it raises (out of memory, a library's loader) is reported like
        // a script error instead of reaching the panic handler, which aborts.
        luaui::protectedCall(state, "loading the script", [&] {
            lua::openlibs(state);
            carried.give(state); // before the DSL runs: it takes the states from the registry
            luaui::registerNative(state, &m_hooks);
            luaui::registerStorage(state, storage.get());
            luaui::registerPainter(state);
            m_types.install(state); // before the DSL: its constructors look the registered types up

            // Lua comes from the resources: `require "imlui"` is imlui:/imlui.lua, components are found next to the
            // entry script.
            luaui::registerResources(state, m_config.resources, loadedNames.get());
            startup::mark("Lua state, libraries, natives");
            if (startup::enabled() && lua::loadbuffer(state, "require('imlui')", "=imlui.startup") == lua::ok &&
                luaui::safeCall(state, 0, 0))
                startup::mark("imlui.lua (the DSL)");

            constexpr std::string_view boot =
                R"(local ui = require("imlui"); return ui.__load(...), ui.__tick, ui.__overlays)";
            if (lua::loadbuffer(state, boot, "=imlui.boot") != lua::ok) {
                luaui::reportError(std::string{lua::tostring(state, -1)});
                return;
            }
            lua::pushstring(state, m_config.entry);
            if (!luaui::safeCall(state, 1, 3)) return;
            if (!lua::istable(state, -3)) {
                luaui::reportError(m_config.entry +
                                   ": script must return a root element, e.g. `return ApplicationWindow { ... }`");
                return;
            }
            overlays = lua::istable(state, -1) ? lua::ref(state) : (lua::pop(state), lua::noRef);
            // Only a function: lua::ref of nil is refNil, not noRef, and renderTree would call it on every frame.
            tick = lua::isfunction(state, -1) ? lua::ref(state) : (lua::pop(state), lua::noRef); // pops __tick
            root = lua::ref(state); // pops root
            loaded = true;
        });
        if (!loaded) {
            CarriedUiStates::drop(); // the new elements that took theirs go with the state
            // Before the settings are restored: closing runs the state's finalizers, which may set them too.
            lua::close(state);          // destroys its instances and detaches the singletons from it
            m_types.detachState(state); // also when the setup failed before install() made the state detach them
            if (m_state) m_types.activate(m_state);
            // Still watched alongside the running script's: fixing what failed (a data file the new script read,
            // say) must reload.
            m_loaded->merge(*loadedNames);
        }
        return loaded;
    });
    if (!ok) return;
    m_reloadFresh = false;
    m_quitCallbacksRan = false; // the new script's haven't

    applyRootWindowProps(state, root, *loadedNames);

    closeState(m_state);
    m_loaded = std::move(loadedNames); // after closing the old state, which held the old set
    m_storage = std::move(storage);    // likewise
    // `persist`: the window as the last run left it, before it first shows (a reload doesn't apply it again).
    if (m_windowMemory.enabled() && !m_storage->hasApp()) {
        luaui::reportError(
            "ApplicationWindow: `persist` needs the app's name (`ApplicationWindow { app }` or `ui.app`)");
    } else if (const std::optional<SavedWindow> saved = m_windowMemory.enabled() && !m_openedWith
                                                            ? m_windowMemory.restore(state, maxWindowExtent)
                                                            : std::nullopt) {
        if (saved->width > 0) {
            m_window->setScaledSize(saved->width, saved->height);
            m_window->keepInWorkArea();
        }
        m_openMaximized = saved->maximized;
        m_openFullscreen = saved->fullscreen;
        m_settings.setZoom(saved->zoom);
    }
    watchThemeFonts();                 // the theme in use until the script's own applies (which adds its fonts)
    m_state = state;
    m_rootRef = root;
    m_tickRef = tick;
    m_overlayRef = overlays;
    log::info("loaded {} ({})", m_config.entry, m_config.resources.origin(m_config.entry));
}

void Engine::applyRootWindowProps(lua::State* state, int rootRef, std::set<std::string>& watched) {
    double width = 0;
    double height = 0;
    std::string title;
    bool viewports = false;
    bool docking = false;
    bool titleBar = true;
    bool maximized = false;
    bool fullscreen = false;
    bool persist = false;
    std::string renderer;
    std::optional<std::string> icon{std::string{defaultWindowIcon}}; // nullopt: `icon = false`
    // Protected: the root table's own metatable (a script's __index) may raise.
    luaui::protectedCall(state, "the root window's properties", [&] {
        lua::rawgeti(state, lua::registryIndex, rootRef);
        const luaui::Node n{state, -1};
        width = n.number("width", 0);
        height = n.number("height", 0);
        title = n.string("title", "");
        viewports = n.boolean("viewports", false);
        docking = n.boolean("docking", false);
        renderer = n.string("renderer", "");
        titleBar = n.boolean("titleBar", true);
        maximized = n.boolean("maximized", false);
        fullscreen = n.boolean("fullscreen", false);
        persist = n.boolean("persist", false);
        const lua::Type t = n.push("icon");
        if (t == lua::Type::String)
            icon = std::string{lua::tostring(state, -1)};
        else if (t == lua::Type::Boolean && !lua::toboolean(state, -1))
            icon.reset();
        else if (t != lua::Type::Nil)
            luaui::reportError("ApplicationWindow: `icon` must be a resource name or false");
        lua::pop(state, 1);
    });
    // Read here, before the first frame: ImGui wants multi-viewports on from its first NewFrame. Every load sets it,
    // so a reloaded script without the prop turns them off.
    m_window->setViewports(viewports);
    // Docking is the docking feature's (DockSpace, the dock look, Windows docking where a layout puts them): without
    // it ImGui's docking stays off, so no window docks with ImGui's own look.
    if (docking && !linkedFeature("docking")) {
        luaui::reportError("ApplicationWindow: `docking` needs the docking feature: add it to the program's FEATURES "
                           "(imlui_add_app(<target> ... FEATURES docking))");
        docking = false;
    }
    m_window->setDocking(docking);
    // Read before the window opens (openWindow), which is when it counts: switching renderers takes a new window.
    const std::optional<platform::GraphicsApi> api =
        renderer.empty() ? platform::GraphicsApi::Auto : platform::parseGraphicsApi(renderer);
    if (!api)
        luaui::reportError(std::format("ApplicationWindow: unknown renderer \"{}\" (\"auto\", \"opengl\", \"gpu\", "
                                       "\"direct3d12\", \"vulkan\" or \"metal\")",
                                       renderer));
    m_requestedRenderer = api.value_or(platform::GraphicsApi::Auto);
    if (m_openedWith && !m_config.renderer && m_requestedRenderer != *m_openedWith)
        log::info("renderer \"{}\" applies when the app starts again (running on {})",
                  platform::graphicsApiName(m_requestedRenderer), m_window->rendererDescription());
    // How the window first shows (openWindow). A reload doesn't apply them again: the user may have changed it since.
    m_openMaximized = maximized;
    m_openFullscreen = fullscreen;
    // `persist` (the window remembered between runs; reloadNow restores it): nothing for a terminal, which has no size
    // or zoom of its own.
    m_windowMemory.setEnabled(persist && !m_backend->characters);
    // Like the renderer: the OS window is made with or without its title bar.
    m_requestedTitleBar = titleBar;
    if (m_openedWith && m_requestedTitleBar != m_window->titleBar())
        log::info("titleBar = {} applies when the app starts again", m_requestedTitleBar ? "true" : "false");
    // Size is re-applied on hot reload only when the script changed it. A script's size may be anything (math.huge,
    // NaN, 1e12): checked before the cast to int, which is undefined behaviour out of int's range.
    const int w = windowExtent(width), h = windowExtent(height);
    if (w > 0 && h > 0 && (w != m_appliedWidth || h != m_appliedHeight)) {
        m_appliedWidth = w;
        m_appliedHeight = h;
        // width/height are dp: scaled by the monitor content scale (not by the user zoom).
        m_window->setScaledSize(w, h);
        m_window->keepInWorkArea();
    }
    // A script that no longer names a title (HostSettings::reload cleared the last one's) shows the configured one
    // again, not the last script's.
    m_window->setTitle(!title.empty()                      ? title
                      : !m_renderer.windowTitle().empty() ? m_renderer.windowTitle()
                                                          : m_config.window.title);
    // Every load sets it again: the file may be what changed. A relative name is the entry script's folder's.
    if (icon) {
        if (const std::optional<std::string> name = resolveName(m_config.entry, *icon)) {
            watched.insert(*name);
            applyWindowIcon(*name);
        } else {
            luaui::reportError(std::format("ApplicationWindow: icon \"{}\" is not a valid resource name", *icon));
        }
    } else {
        featuresAppIcon({});
    }
}

void Engine::applyWindowIcon(const std::string& name) {
    const std::optional<ResourceData> bytes = m_config.resources.read(name);
    if (!bytes) {
        luaui::reportError(std::format("ApplicationWindow: icon \"{}\" not found", name));
        return;
    }
    const DecodedImage image = decodeImage(bytes->bytes());
    if (!image.ok()) {
        luaui::reportError(std::format("ApplicationWindow: icon \"{}\": {}", name, image.error));
        return;
    }
    m_window->setIcon(image.rgba, image.width, image.height);
    // The linked features' (the notifications' icon): the same image, as the PNG the platforms take; a JPEG none.
    const std::span<const std::byte> data = bytes->bytes();
    constexpr std::array<unsigned char, 8> pngSignature{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    const bool png = data.size() >= pngSignature.size() &&
                     std::ranges::equal(data.first(pngSignature.size()), pngSignature, {},
                                        [](std::byte b) { return std::to_integer<unsigned char>(b); });
    featuresAppIcon(png ? data : std::span<const std::byte>{});
}

} // namespace imlui
