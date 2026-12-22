// HeadlessFrame: a test harness that renders imlui elements in real ImGui frames without a window, a GPU or
// an ImGui backend. Part of imlui_testing (src/testing/), which only test executables link: the UI test runner
// (imlui.testing.ui_tests) and imlui's own tests (tests/support/headless_frame.cppm wraps it).
//
// It owns Resources like the Engine's (the library's files at `imlui:/` and `imlui:/fonts/`, and the UI test library
// at `imlui:/uitest/`, as Options::mountLibrary says; tests may mount `app:/` and more before start()), an ImGui
// context (with the default design's text faces and the icon packs' fonts loaded through those resources, as the
// skins' widgets measure and draw with them), a TypeRegistry, a Renderer and, once started, a Lua state set up like the
// Engine's: the registered types installed, the real `imlui.native` (with empty host hooks but the window size's), the
// `window` object (imlui.lua.window_object: its size is the display's, its zoom applies at once, and maximize,
// fullscreen and the like do nothing, with no window), painter, `imlui.resource`
// and `imlui.storage` libraries (storage in Options::storageDir), and imlui:/imlui.lua loaded through the resource
// searcher. Lua code runs in the UI script environment (ui.env), so element constructors, `state`, `bind`, ids and the
// registered types are free names, as in a UI script:
//
//   testing::HeadlessFrame h;
//   h.registerType<Gauge>("Gauge");
//   ASSERT_EQ(h.run("root = Column { Gauge { value = 0.5 } }"), "");
//   h.renderFrame("root");
//   Gauge* g = h.instance<Gauge>("gauge");
//
// Time: the harness replaces the app clock (imlui.runtime.clock) with a simulated one that starts at 0 and advances by
// Options::deltaTime at the start of every frame, and by advanceTime() between frames (the app idling: like a
// backend, the next frame's ImGui DeltaTime then includes the idle time, so ImGui's time catches up at that frame).
// ui.time(), the timers, the Timer element, the snackbar and the frame requests all run on it. The C++ main timers
// (imlui.runtime.main_timers: delay()) run when the time advances: at the start of every frame (before ui.__tick) and
// in advanceTime(), like the Engine's loop running them between frames; the harness drops those left when it goes.
//
// Errors the scripts report go to luaui::errors() (cleared when the harness is created and destroyed).
//
// Isolation: what one test does must not reach the next. A harness starts from the platform's input at rest (no pointer
// samples, finger, touch gesture or keyboard: pointer::reset(), touch::reset(), keyboard::reset(), as the window's
// input would be in a new process) and an empty clipboard of its own (imlui.platform.clipboard; the user's is never
// touched), and its new ImGui context gets a key of its own (imlui.runtime.context_key) however
// the allocator places it, so no per-context store takes it for the one before. When it goes it restores the default
// theme if one was applied or left pending while it ran (the theme is global: a test's `theme { design = "fluent" }`
// would otherwise style every later test), and forgets its context's key.
// Main thread only, one harness at a time (ImGui and the error list are global).
export module imlui.testing.headless_frame;

import std;

import lua;
import imgui;
import imlui.app.config;
import imlui.app.lifecycle;
import imlui.lua.carried_states;
import imlui.types.carried_ui_states;
import imlui.lua.errors;
import imlui.lua.native;
import imlui.lua.node;
import imlui.lua.painter;
import imlui.lua.protected_render;
import imlui.lua.resources;
import imlui.lua.storage;
import imlui.lua.window_object;
import imlui.resources;
import imlui.theme.dpi;
import imlui.theme.font_library;
import imlui.image.image_cache;
import imlui.storage;
import imlui.theme.icons;
import imlui.theme.system_fonts;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.runtime.back_press;
import imlui.runtime.background;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.runtime.main_timers;
import imlui.runtime.owned_windows;
import imlui.runtime.safe_area;
import imlui.skin.linked;
import imlui.features.linked;
import imlui.theme.linked_icons;
import imlui.runtime.touch_scroll;
import imlui.input.drop_input;
import imlui.input.keyboard;
import imlui.input.pointer_input;
import imlui.platform.clipboard;
import imlui.runtime.context_key;
import imlui.runtime.keyboard_reveal;
import imlui.ui.renderer;
import imlui.ui.stack_layout;
import imlui.ui.window_drag;
import imlui.ui.elements.builtin;
import imlui.types.element;
import imlui.types.script_object;
import imlui.types.type_info;
import imlui.types.registry;
import imlui.testing.test_platform;
import imlui.testing.files;
import imlui.testing.rasterizer;

export namespace imlui::testing {

class HeadlessFrame {
public:
    struct Options {
        float width = 800.0f; ///< display size in pixels
        float height = 600.0f;
        float deltaTime = 1.0f / 60.0f; ///< seconds between frames
        /// Registers the built-in element types (Column, Dialog, ModalNavigationDrawer, ...) first,
        /// like the Engine does; types registered afterwards replace built-ins of the same name.
        bool builtins = false;
        /// Mounts the library's files (imlui:/ and imlui:/fonts/) into the harness's resources, before the fonts
        /// load. Unset: the library's packages, the linked skins' and icon packs' (mountLibraryFiles()) and the UI
        /// test library's (mountTestingFiles()): their source folders in a dev build, the embedded copies otherwise.
        std::function<void(Resources&)> mountLibrary{};
        /// Gives the test scripts the whole Lua `debug` library (NativeHooks::fullDebug, as
        /// EngineConfig::fullDebugLibrary does for an app); without it they get debug.traceback alone, as shipped. For
        /// tests that use it to reach what the DSL and C++ hide.
        bool fullDebug = false;
        /// Warns about the props an element's type doesn't take (NativeHooks::checkProps), as a dev build of an app does;
        /// on with fullDebug too. The UI test runner turns it on.
        bool checkProps = false;
        /// Whether such a warning is to be logged (NativeHooks::firstWarning). Unset: always.
        std::function<bool(std::string_view warning)> firstWarning{};
        /// Lets a theme read the OS's fonts by `system:/fonts/<file>` (setSystemFontsEnabled()). Off by default, so
        /// text measures the same on every machine.
        bool systemFonts = false;
        /// Sets the atlas' font loader before the fonts load, as a backend does when it makes its window: a terminal's
        /// cells (platform::CharacterScreen::useFonts), so the fonts are what they are in the terminal. Unset:
        /// ImGui's own, as in a window.
        void (*useFonts)() = nullptr;
        /// The folder `ui.storage` (and `DockSpace { persist }`) use, as EngineConfig::storageDir. Unset: the OS's
        /// per-user folder of the app the script names, which a test shouldn't touch.
        std::filesystem::path storageDir{};
        /// reload() carries the old state's `state {}` values over, as EngineConfig::keepState. Off: every reload
        /// starts them from their initial values.
        bool keepState = true;
        /// Plays a renderer backend's part with the textures after each frame, as the OpenGL backend does (without a
        /// GPU): a texture that wants creating gets an id, one that wants updates is up to date, and one that wants
        /// destroying (and wasn't used in the frame) is destroyed. Without it, textures ImGui or the image cache drop
        /// are never destroyed, so they pile up: the leak suite (leak_churn_test) turns it on.
        bool textureBackend = false;
        /// With textureBackend: keeps a copy of every texture's pixels as it is created or updated, until it is
        /// destroyed, as the GPU would hold them (the image cache frees a texture's own pixels once it is uploaded),
        /// for textures() and so for rasterize().
        bool keepTextures = false;
        /// Renders the root inside a window covering the display. Off: at the top level, as the Engine does, for an
        /// app's root (an ApplicationWindow opens its own window, which a window above it would cover).
        bool rootWindow = true;
        /// Renders ui.__overlays (the snackbar and other app-level overlays) after the tree, like the Engine.
        bool overlays = false;
        /// Applies a theme a script set (theme { ... }: native.setTheme makes it pending) at the start of the next
        /// frame, as the Engine does between frames: its design (skin), colors, fonts and metrics. Off: the theme stays
        /// pending until the test applies it (applyPendingTheme(), imlui's own tests).
        bool applyThemes = true;
        /// Called inside each frame after the tree (where the Engine draws its error and memory overlays), before
        /// ImGui::Render.
        std::function<void()> afterTree{};
        /// Called inside each frame right after ImGui::Render, while ImGui::GetDrawData() holds the frame as a backend
        /// would draw it (before the texture step and the collections that may drop textures and windows): where a
        /// screenshot is taken (rasterize()).
        std::function<void()> afterRender{};
    };

    HeadlessFrame();
    explicit HeadlessFrame(Options options);
    ~HeadlessFrame();
    HeadlessFrame(const HeadlessFrame&) = delete;
    HeadlessFrame& operator=(const HeadlessFrame&) = delete;
    HeadlessFrame(HeadlessFrame&&) = delete;
    HeadlessFrame& operator=(HeadlessFrame&&) = delete;

    /// Registers element type T as `name`. Call before start() (or the first run()).
    template <class T>
        requires std::derived_from<T, Element> && std::default_initializable<T>
    TypeInfo& registerType(std::string name) {
        return m_types.registerType<T>(std::move(name));
    }

    /// Changes the display size from the next frame on (a window resize).
    void setSize(float width, float height) {
        m_options.width = width;
        m_options.height = height;
    }

    [[nodiscard]] Renderer& renderer();
    [[nodiscard]] TypeRegistry& types();
    /// The harness's resources. Mount more (e.g. `app:/` on a temporary folder) before start().
    [[nodiscard]] Resources& resources();
    /// Resources the Lua state read or loaded, like the Engine watches for hot reload.
    [[nodiscard]] const std::set<std::string>& loadedResources() const;

    /// What was copied (Ctrl+C in a field or a selectable Text): the harness has a clipboard of its own, empty at
    /// first, and never touches the user's.
    [[nodiscard]] static std::string clipboardText();
    /// The URLs opened (a Link, ui.openUrl()): nothing is opened for real.
    [[nodiscard]] static std::vector<std::string>& openedUrls();
    /// The image cache the Image elements draw from (decoding from resources()), like the Engine's.
    [[nodiscard]] ImageCache& images();

    /// Creates the Lua state, once (run() calls it). Types registered later need a new harness.
    void start();
    /// A hot reload as the Engine does it (Engine::reloadNow): a new Lua state set up like start()'s (the types and
    /// singletons installed into it, TypeRegistry::install calling the singletons' scriptReloading() first) runs
    /// `code`; when that succeeds the old state is closed (its elements die) and the new one takes its place, else the
    /// new state is closed and the old one stays, its singletons pointed back at it. The names scripts set in the old
    /// state are gone; the ImGui context, the renderer and the resources stay. The old state's `state {}` values are
    /// carried over (Options::keepState; `ui.reload{ fresh = true }` before it doesn't). Returns the error, or
    /// "" on success.
    std::string reload(std::string_view code = {});
    /// The Lua state (started on demand).
    [[nodiscard]] lua::State* state();

    /// Runs `code` in the UI script environment. Returns the error message, or "" on success. Assignments
    /// to free names (`root = Column { ... }`) stay in the environment, where renderFrame/instance look.
    std::string run(std::string_view code);

    /// Renders one ImGui frame: advances the time by Options::deltaTime, runs ui.__tick (timers, onFrame),
    /// and renders the element held by `root` in the script environment inside a full-display window
    /// (Options::rootWindow), then the overlays and, for a Back press nothing took, ui.__back (like the Engine).
    /// Key and mouse events queued before (native.injectKey / injectMouse, or ImGui::GetIO()) are seen. Ends with
    /// images().collect(), like the Engine.
    void renderFrame(std::string_view root);
    void renderFrames(std::string_view root, int count);
    /// A left click at (x, y) in screen pixels, rendering `root`: move, press and release (native.injectMouse),
    /// each followed by one frame, then `framesAfter - 1` more frames to react. The window exists only after the
    /// first frame, so render one before a click on a fresh tree.
    void click(std::string_view root, float x, float y, int framesAfter = 1);
    /// Frames rendered so far.
    [[nodiscard]] int frames() const;
    /// Advances the simulated app clock by `seconds` without rendering (time passing while the app sleeps), and runs
    /// the C++ main timers due by then.
    void advanceTime(double seconds);
    /// The simulated app clock's time (clockTime()).
    [[nodiscard]] double time() const;
    /// How far a frame advances the clock (Options::deltaTime), seconds.
    [[nodiscard]] float deltaTime() const { return m_options.deltaTime; }

    /// The C++ instance of the typed element held by `name` in the script environment, synced (like a
    /// parent's Frame::Child::as<T>()); nullptr when it isn't a T.
    template <class T>
        requires std::derived_from<T, ScriptObject>
    [[nodiscard]] T* instance(std::string_view name) {
        return dynamic_cast<T*>(syncElement(name));
    }
    /// The same, untyped.
    Element* syncElement(std::string_view name);

    /// The pixels of the textures the harness keeps (Options::keepTextures), by id, for rasterize(); a texture whose
    /// ImTextureData still holds its pixels (none uploaded: no textureBackend) is read from there instead.
    [[nodiscard]] TextureLookup textures() const;

    /// Pushes ui.env[name] (resolved like a free name in a UI script) and returns its type.
    lua::Type pushName(std::string_view name);

private:
    /// The references a set-up state keeps (start(), reload()).
    struct Boot {
        int run = lua::noRef;
        int env = lua::noRef;
        int tick = lua::noRef;
        int overlays = lua::noRef;
    };
    /// A new Lua state set up for the scripts (its references in `refs`; none, with the error reported, when
    /// imlui:/imlui.lua failed to load).
    /// `carried`: the old state's states, handed to the new state's DSL (reload()).
    lua::State* newState(Boot& refs, const luaui::CarriedStates* carried = nullptr);
    /// The textures' backend step (Options::textureBackend).
    void updateTextures();

    Options m_options;
    Resources m_resources; ///< before the ImGui context: the font atlas points into its font bytes
    std::set<std::string> m_loaded;
    ImGuiContext* m_context = nullptr;
    TypeRegistry m_types;
    Renderer m_renderer{m_types, stackLayout()};
    ImageCache m_images{m_resources};
    luaui::NativeHooks m_hooks;
    luaui::WindowObject m_windowObject{m_hooks}; ///< `ui.window`
    /// `window.width` / `height` written since the last frame began (dp): the display has that size from the next one.
    std::optional<std::pair<float, float>> m_pendingWindowSize;
    Storage m_storage{m_options.storageDir}; ///< ui.storage; outlives the state (closed first)
    lua::State* m_state = nullptr;
    int m_runRef = lua::noRef;
    int m_envRef = lua::noRef;
    int m_tickRef = lua::noRef;
    int m_overlayRef = lua::noRef;
    int m_frames = 0;
    std::uint64_t m_themeGeneration = 0; ///< themeGeneration() when the harness was made
    double m_time = 0.0;             ///< the simulated app clock
    double m_idle = 0.0;             ///< advanceTime() since the last frame: added to the next frame's DeltaTime
    std::intptr_t m_nextTexture = 1; ///< the next texture id updateTextures() hands out
    /// What a texture's pixels are kept as (Options::keepTextures).
    struct KeptTexture {
        int width = 0;
        int height = 0;
        bool alphaOnly = false;
        std::vector<std::uint8_t> pixels;
    };
    std::map<ImTextureID, KeptTexture> m_kept; ///< by id; a texture's entry goes when it is destroyed
};

} // namespace imlui::testing

module :private;

namespace imlui::testing {

HeadlessFrame::HeadlessFrame() : HeadlessFrame(Options{}) {}

HeadlessFrame::HeadlessFrame(Options options) : m_options{std::move(options)} {
    if (m_options.mountLibrary) {
        m_options.mountLibrary(m_resources);
    } else {
        mountLibraryFiles(m_resources);
        mountTestingFiles(m_resources);
    }
    setSystemFontsEnabled(m_options.systemFonts);
    luaui::clearErrors();
    setClockSource([this] { return m_time; });
    clearFrameRequests();
    clearMainTimers();    // they were due on another clock
    window_drag::clear(); // a harness before this one left its areas
    // The platform's input at rest, as in a new process: a test that left a finger down, a fling going, a pen sample
    // queued or the keyboard up doesn't hand it to this one.
    pointer::reset();
    touch::reset();
    keyboard::reset();
    drop::reset();
    m_themeGeneration = themeGeneration();
    platform::injectClipboard(true); // an empty one of the test's own, never the user's
    m_context = ImGui::CreateContext();
    platform::useClipboard();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    useTestPlatform(); // a test never opens a browser
    io.DisplaySize = {m_options.width, m_options.height};
    io.DeltaTime = m_options.deltaTime;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;      // like the platform window
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;  // no backend: fonts needn't be prebuilt
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset; // like the OpenGL 3 backend: 64k+ vertices per window
    // The design's faces and the icon packs' fonts in this context's atlas, like the Engine: the widgets measure text and draw
    // icons with them. Every harness loads them, so the font pointers never outlive their context into the next
    // harness.
    if (m_options.useFonts) m_options.useFonts();
    loadFonts(m_resources);
    loadIcons(m_resources);
    m_renderer.setImages(&m_images);
    m_types.registerOwnSingleton("window", m_windowObject);
    if (m_options.builtins) {
        registerBuiltinTypes(m_types);
        registerLinkedFeatureTypes(m_types); // the elements of the features the test program links
    }
}

HeadlessFrame::~HeadlessFrame() {
    // The Lua state first: closing it destroys the element instances and detaches the singletons.
    if (m_state) lua::close(m_state);
    // The default theme again when this harness's test changed it (applied, or left pending), in this context and with
    // this harness's resources (the fonts), so the next test starts from it.
    if (applyPendingTheme() || themeGeneration() != m_themeGeneration) {
        setTheme(Theme{});
        applyPendingTheme();
    }
    clearFontLibrary(); // its fonts are this context's, its resources this harness's
    clearIcons();       // the same for the icon packs' fonts
    windows::clear();   // the windows the closed state's elements released go with the context
    forgetContext(m_context); // a context made where this one was gets a key of its own
    ImGui::DestroyContext(m_context);
    pointer::reset();
    touch::reset();
    keyboard::reset();
    drop::reset();
    luaui::clearErrors();
    clearFrameRequests();
    // As the Engine's shutdown: the background pool stopped (its workers joined, or detached when a task doesn't
    // return within a second), so it doesn't outlive the harness (the exit-time leak report would show it). What the
    // closed state posted stays queued, unlike the Engine's: tests check what it does (runPosted()).
    shutdownBackground();
    clearMainTimers();
    setClockSource({});
}

Renderer& HeadlessFrame::renderer() { return m_renderer; }
TypeRegistry& HeadlessFrame::types() { return m_types; }
Resources& HeadlessFrame::resources() { return m_resources; }
const std::set<std::string>& HeadlessFrame::loadedResources() const { return m_loaded; }

std::string HeadlessFrame::clipboardText() { return platform::clipboardText(); }
std::vector<std::string>& HeadlessFrame::openedUrls() { return testing::openedUrls(); }
int HeadlessFrame::frames() const { return m_frames; }
void HeadlessFrame::advanceTime(double seconds) {
    m_time += seconds;
    m_idle += seconds;
    runDueMainTimers(); // the Engine's loop wakes for them while it idles
}
double HeadlessFrame::time() const { return m_time; }
ImageCache& HeadlessFrame::images() { return m_images; }

void HeadlessFrame::start() {
    if (m_state) return;
    Boot refs;
    m_state = newState(refs);
    m_runRef = refs.run;
    m_envRef = refs.env;
    m_tickRef = refs.tick;
    m_overlayRef = refs.overlays;
}

lua::State* HeadlessFrame::newState(Boot& refs, const luaui::CarriedStates* carried) {
    lua::State* state = lua::newstate();
    lua::atpanic(state, &luaui::panicHandler);
    lua::openlibs(state);
    if (carried) carried->give(state);
    // In a terminal's characters when the test says so (renderer().setCharacters(true), before the first run()), as
    // the Engine with the terminal backend: keyLabel() and ui.inTerminal follow the renderer, as KeyHints does.
    m_hooks.characters = [this] { return m_renderer.characters(); };
    m_hooks.fullDebug = m_options.fullDebug; // as EngineConfig::fullDebugLibrary: off unless asked for, as shipped
    m_hooks.checkProps = m_options.checkProps || m_options.fullDebug;
    m_hooks.firstWarning = m_options.firstWarning;
    // `window.width` / `height` resize the display from the next frame on, as the Engine resizes the window after the
    // frame.
    m_hooks.setWindowSize = [this](float w, float h) {
        m_pendingWindowSize = std::pair{w, h};
        const float scale = dpiScale();
        setSize(w > 0.0f ? w * scale : m_options.width, h > 0.0f ? h * scale : m_options.height); // 0: not written
    };
    m_hooks.pendingWindowSize = [this] { return m_pendingWindowSize; };
    // native.injectLifecycle: the app's part of the event (imlui.app.lifecycle, as the Engine does it) before the next
    // frame, or after `seconds` of the simulated clock. There is no window: frames go on as the test renders them.
    m_hooks.lifecycle = [this](lua::State*, std::string_view name, double seconds) {
        const std::optional<Lifecycle> event = lifecycleNamed(name);
        if (!event) return false;
        addMainTimer(seconds, [this, e = *event] { handleLifecycle(m_state, e); });
        return true;
    };
    luaui::registerNative(state, &m_hooks);
    luaui::registerStorage(state, &m_storage);
    luaui::registerPainter(state);
    m_types.install(state);
    luaui::registerResources(state, m_resources, &m_loaded);
    // Returns the code runner, the script environment, ui.__tick and ui.__overlays.
    const std::string boot = R"(
        local ui = require("imlui")
        local function run(code)
            local chunk, err = load(code, "=test", "t", ui.env)
            if not chunk then error(err, 0) end
            chunk()
        end
        return run, ui.env, ui.__tick, ui.__overlays)";
    bool loaded = lua::loadbuffer(state, boot, "=headless_frame") == lua::ok;
    if (loaded) loaded = lua::pcall(state, 0, 4, 0) == lua::ok;
    if (!loaded) {
        luaui::reportError("HeadlessFrame: loading imlui:/imlui.lua failed: " + lua::toStringAny(state, -1));
        lua::settop(state, 0);
        return state;
    }
    refs.overlays = lua::ref(state);
    refs.tick = lua::ref(state);
    refs.env = lua::ref(state);
    refs.run = lua::ref(state);
    return state;
}

std::string HeadlessFrame::reload(std::string_view code) {
    start();
    m_loaded.clear(); // what the new script reads
    luaui::saveStates(m_state);
    const luaui::CarriedStates carried =
        m_options.keepState ? luaui::CarriedStates::take(m_state) : luaui::CarriedStates{}; // as the Engine
    (m_options.keepState && !carried.fresh() ? CarriedUiStates::take(m_state) : CarriedUiStates{}).give();
    Boot refs;
    lua::State* state = newState(refs, &carried);
    std::string error = refs.run == lua::noRef ? "the Lua state failed to start" : "";
    if (error.empty() && !code.empty()) {
        lua::rawgeti(state, lua::registryIndex, refs.run);
        lua::pushstring(state, code);
        if (lua::pcall(state, 1, 0, 0) != lua::ok) error = lua::toStringAny(state, -1);
        lua::settop(state, 0);
    }
    if (!error.empty()) {
        // As the Engine after a failed load: the new state goes, the old one serves the singletons again.
        CarriedUiStates::drop();
        lua::close(state);
        m_types.detachState(state);
        if (m_state) m_types.activate(m_state);
        return error;
    }
    if (m_state) lua::close(m_state);
    m_state = state;
    m_runRef = refs.run;
    m_envRef = refs.env;
    m_tickRef = refs.tick;
    m_overlayRef = refs.overlays;
    return "";
}

void HeadlessFrame::updateTextures() {
    // As a GPU texture: made from the whole of Pixels, then updated in the rects asked for (`Updates`, else
    // `UpdateRect`) only, since an update's Pixels may hold nothing else (the image cache's atlas pages).
    const auto keep = [this](const ImTextureData* tex) {
        if (!m_options.keepTextures || !tex->Pixels) return;
        const std::size_t bytes = static_cast<std::size_t>(tex->Width) * static_cast<std::size_t>(tex->Height) *
                                  static_cast<std::size_t>(tex->BytesPerPixel);
        m_kept[tex->TexID] = {.width = tex->Width,
                              .height = tex->Height,
                              .alphaOnly = tex->Format != ImTextureFormat_RGBA32,
                              .pixels = std::vector<std::uint8_t>(tex->Pixels, tex->Pixels + bytes)};
    };
    const auto update = [this, &keep](const ImTextureData* tex) {
        if (!m_options.keepTextures || !tex->Pixels) return;
        const auto it = m_kept.find(tex->TexID);
        if (it == m_kept.end() || it->second.width != tex->Width || it->second.height != tex->Height) {
            keep(tex);
            return;
        }
        const auto copy = [&](const ImTextureRect& r) {
            const auto bpp = static_cast<std::size_t>(tex->BytesPerPixel);
            const auto pitch = static_cast<std::size_t>(tex->Width) * bpp;
            for (int y = r.y; y < r.y + r.h; ++y) {
                const std::size_t at = static_cast<std::size_t>(y) * pitch + r.x * bpp;
                std::copy_n(tex->Pixels + at, r.w * bpp, it->second.pixels.begin() + static_cast<std::ptrdiff_t>(at));
            }
        };
        if (tex->Updates.empty())
            copy(tex->UpdateRect);
        else
            for (const ImTextureRect& r : tex->Updates)
                copy(r);
    };
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures) {
        if (tex->Status == ImTextureStatus_WantCreate) {
            tex->SetTexID(static_cast<ImTextureID>(m_nextTexture++));
            tex->SetStatus(ImTextureStatus_OK);
            keep(tex);
        } else if (tex->Status == ImTextureStatus_WantUpdates) {
            update(tex);
            tex->SetStatus(ImTextureStatus_OK);
        } else if (tex->Status == ImTextureStatus_WantDestroy && tex->UnusedFrames > 0) {
            m_kept.erase(tex->TexID);
            tex->SetTexID(imgui::invalidTextureId);
            tex->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

TextureLookup HeadlessFrame::textures() const {
    return [this](ImTextureID id) -> RasterTexture {
        const auto it = m_kept.find(id);
        if (it == m_kept.end()) return {};
        const KeptTexture& k = it->second;
        return {.width = k.width, .height = k.height, .alphaOnly = k.alphaOnly, .pixels = k.pixels.data()};
    };
}

lua::State* HeadlessFrame::state() {
    start();
    return m_state;
}

std::string HeadlessFrame::run(std::string_view code) {
    start();
    if (m_runRef == lua::noRef) return "the Lua state failed to start";
    const int top = lua::gettop(m_state);
    lua::rawgeti(m_state, lua::registryIndex, m_runRef);
    lua::pushstring(m_state, code);
    std::string error;
    if (lua::pcall(m_state, 1, 0, 0) != lua::ok) error = lua::toStringAny(m_state, -1);
    lua::settop(m_state, top);
    return error;
}

lua::Type HeadlessFrame::pushName(std::string_view name) {
    start();
    if (m_envRef == lua::noRef) {
        lua::pushnil(m_state);
        return lua::Type::Nil;
    }
    lua::rawgeti(m_state, lua::registryIndex, m_envRef);
    const std::string key{name};
    lua::getfield(m_state, -1, key.c_str());
    lua::remove(m_state, -2);
    return lua::type(m_state, -1);
}

void HeadlessFrame::renderFrame(std::string_view root) {
    start();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {m_options.width, m_options.height};
    m_pendingWindowSize.reset();
    io.DeltaTime = m_options.deltaTime + static_cast<float>(m_idle);
    m_time += static_cast<double>(m_options.deltaTime); // ImGui's time advances by DeltaTime in NewFrame
    m_idle = 0.0;
    runDueMainTimers(); // the loop iteration this frame belongs to
    if (m_options.applyThemes) applyPendingTheme(); // as the Engine's loop does between frames (Engine::syncScale)
    beginFrameRequests();
    touch::routeWheel(); // as the Engine does before NewFrame
    ImGui::NewFrame();
    // native.injectKeyboard's keyboard and native.injectSafeArea's insets, as the Engine applies the window's.
    keyboard::beginFrame();
    applySafeArea();
    m_windowObject.frameBegan(); // as the Engine: `window`'s on<Name>Changed for what changed since the last frame
    const int top = lua::gettop(m_state);
    m_renderer.beginFrame(); // the keys pressed for the Shortcuts of the frame before, as the Engine does
    if (m_tickRef != lua::noRef) {
        lua::rawgeti(m_state, lua::registryIndex, m_tickRef);
        lua::pushnumber(m_state, clockTime());
        luaui::safeCall(m_state, 1, 0);
    }
    if (m_options.rootWindow) {
        ImGui::SetNextWindowPos({0.0f, 0.0f});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##headless", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
    }
    // Protected like the Engine's render pass: an escaped Lua error is reported (and ImGui recovered).
    if (pushName(root) == lua::Type::Table)
        luaui::renderProtected(m_state, 1, [this](lua::State* state) { m_renderer.render(state, 1); });
    lua::settop(m_state, top);
    if (m_options.rootWindow) ImGui::End();
    if (m_options.overlays && m_overlayRef != lua::noRef) {
        // At the top level after the tree, like the Engine's renderTree().
        lua::rawgeti(m_state, lua::registryIndex, m_overlayRef);
        if (lua::istable(m_state, -1))
            luaui::renderProtected(m_state, 1,
                                   [this](lua::State* state) { m_renderer.renderChildren(luaui::Node{state, 1}); });
        lua::settop(m_state, top);
    }
    // A drag and drop's preview, over everything, and its end.
    m_renderer.finishFrame(m_state);
    // A Back press nothing in the tree took: a text field, a menu, else the app's onBack handlers, like the Engine.
    if (back::finishFrame()) {
        constexpr std::string_view back = R"(local back = require("imlui").__back; if back then back() end)";
        if (lua::loadbuffer(m_state, back, "=imlui.back") == lua::ok) luaui::safeCall(m_state, 0, 0);
        lua::settop(m_state, top);
    }
    keyboard::keepActiveInputInView(); // the field being typed in stays above the keyboard, as the Engine does it
    if (m_options.afterTree) m_options.afterTree();
    window_drag::publish(); // the frame's drag areas, as the Engine publishes them for the window's hit test
    ImGui::Render();
    imgui::alignClipRects(*ImGui::GetDrawData()); // as a window does before the backend draws (platform::SdlWindow)
    if (m_options.afterRender) m_options.afterRender();
    if (m_options.textureBackend) updateTextures();
    m_images.collect(); // after the frame, like the Engine: destroyed textures, the budget
    windows::collect(); // and the child windows of the elements that died
    ++m_frames;
}

void HeadlessFrame::renderFrames(std::string_view root, int count) {
    for (int i = 0; i < count; ++i)
        renderFrame(root);
}

void HeadlessFrame::click(std::string_view root, float x, float y, int framesAfter) {
    const std::string at = std::to_string(x) + ", " + std::to_string(y);
    for (const char* step : {")", ", true)", ", false)"}) {
        const std::string error = run("ui.native.injectMouse(" + at + step);
        if (!error.empty()) luaui::reportError("HeadlessFrame::click: " + error);
        renderFrame(root);
    }
    renderFrames(root, framesAfter - 1);
}

Element* HeadlessFrame::syncElement(std::string_view name) {
    Element* e = nullptr;
    if (pushName(name) == lua::Type::Table) e = m_types.sync(luaui::Node{m_state, -1});
    lua::pop(m_state);
    return e;
}

} // namespace imlui::testing
