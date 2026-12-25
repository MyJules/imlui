// Engine configuration and the standard config for an app host. Declarations only: the definitions are in the
// implementation units config.cpp and default_config.cpp (no private module fragment, which would forbid them).
export module imlui.app.config;

import std;

import imlui.platform.graphics_api;
import imlui.platform.window;
import imlui.resources;
import imlui.resources.package;

export namespace imlui {

struct EngineConfig {
    /// Where every file comes from: `imlui:/` (src/resources/imlui.lua), `imlui:/fonts/` (the linked skins' faces and
    /// the icon packs' fonts and codepoints) and `app:/` (the app's scripts and data). Must outlive the font atlas, which points
    /// into the font files; the Engine keeps it for its whole lifetime.
    Resources resources;
    std::string entry = "app:/main.lua"; ///< the main UI script, a full resource name
    /// `window.visible = false`: the window stays hidden until the host shows it (an app that starts in the background);
    /// the script and the frame loop run as always.
    platform::Window::Config window;
    /// With `window.vsync = false`, whether the frame rate is kept at the monitor's refresh rate. Off, an animating app
    /// renders as fast as the CPU and the GPU go: for benchmarks. No effect with vsync on.
    bool capFrameRate = true;
    /// Reload when a Lua file in a mutable mount (a directory) changes: scanned on the background pool every 400 ms,
    /// and not at all when no mount can change (Resources::mayChange: only embedded files and .pak archives).
    bool hotReload = true;
    /// Whether a hot reload carries the values of the script's `state {}` tables over to the new script (plain data,
    /// matched by name or order: docs/lua-api.md, "State across a hot reload"). Off: every reload starts them from
    /// their initial values, as `ui.reload{ fresh = true }` does once. It covers the UI states the elements with an `id` keep
    /// (`keepUiState`) too (scroll, open, tab: imlui.types.carried_ui_states): off, none is carried.
    bool keepState = true;
    /// Prefixes (`app`) whose folders hot reload doesn't walk for new `.lua` files: it watches only the files the
    /// script read, loaded or looked for (a `require` that found nothing, `ui.resource.exists`), so creating one of
    /// those still reloads. defaultConfig() puts `app` here for a script given on the command line, whose folder may be
    /// any folder (a home folder, a repository with `.git` and `node_modules`): walking it every 400 ms would cost
    /// more than the app, and a `.lua` file anywhere under it would reload the script.
    std::vector<std::string> unscannedPrefixes;
    /// What native.injectLifecycle does. Off (apps): the event goes through the window as a phone's would, so an
    /// injected "background" renders nothing until a "foreground" comes. On (the UI tests' watch mode): only the app's
    /// part runs (imlui.app.lifecycle's handleLifecycle: the hooks, the saves, the trims) and frames go on, as in the
    /// headless test harness, so a test renders frames between a background and a foreground. The OS's own events are
    /// handled as always.
    bool injectedLifecycleKeepsFrames = false;
    /// When > 0, quit after this many rendered frames and exit with 1 if a script error was reported (smoke
    /// tests). defaultConfig() reads it from the environment variable IMLUI_EXIT_AFTER_FRAMES.
    int exitAfterFrames = 0;
    /// When set, the renderer the window opens with, whatever the root ApplicationWindow's `renderer` prop says: a
    /// switch for tests and for a user whose GPU driver misbehaves, not app configuration (that's the prop). Read
    /// once, when the window opens. defaultConfig() reads it from the environment variable IMLUI_RENDERER (a value of
    /// the prop: `opengl`, `gpu`, ...; an unknown one is logged and ignored).
    std::optional<platform::GraphicsApi> renderer;
    /// The backend the app is shown in, of those the program links (its BACKENDS: `gui`, `tui`); empty: the first
    /// one it names. defaultConfig() takes it from `--backend <name>` or the environment variable IMLUI_BACKEND.
    std::string backend;
    /// When set, run() writes the Lua language-server definitions of the registered types into this folder
    /// (Engine::writeLuaDefinitions) and returns, without opening a window: 0 when written, 1 when not. defaultConfig()
    /// takes it from the command-line option `--lua-defs <dir>` (or `--lua-defs=<dir>`) or the environment variable
    /// IMLUI_LUA_DEFS.
    std::filesystem::path luaDefinitions;
    /// What scripts get as `args` (docs/lua-api.md, "Command line"), in UTF-8. defaultConfig() gives them the program's
    /// arguments after argv[0] that aren't imlui's (the script, `--lua-defs`, `--screenshot`...), and every one after
    /// `--`.
    std::vector<std::string> scriptArguments;
    /// When set, run() saves the window as a PNG here once the UI has settled (or after screenshotAfter seconds) and
    /// then quits, with 1 when it couldn't: for tools and docs. The window doesn't take the focus.
    /// defaultConfig() takes it from `--screenshot <png>`.
    std::filesystem::path screenshot;
    /// With `screenshot`: the seconds after the window opens at which it's taken, instead of once the UI has settled
    /// (no frame asked for; 5 seconds at most: a spinner never settles). defaultConfig() takes it from
    /// `--screenshot-after <seconds>`.
    std::optional<double> screenshotAfter;
    /// Whether scripts get the whole Lua `debug` library (the registry, upvalues, hidden metatables). Off: only
    /// `debug.traceback` (also as `require "debug"`), as shipped. defaultConfig() turns it on in a dev build of the
    /// library's files (the build tree's `imlui` with IMLUI_DEV_PATHS=ON), never with an installed imlui; an app may
    /// set it itself.
    bool fullDebugLibrary = false;
    /// When set, `ui.storage` (and `DockSpace { persist }`) keep the app's files in this folder (created when missing)
    /// instead of the per-user folder the OS gives the app named by `ApplicationWindow { org, app }`; `app` is still
    /// required. For tests and CI, and to try an app with fresh settings. defaultConfig() reads it from the environment
    /// variable IMLUI_STORAGE_DIR.
    std::filesystem::path storageDir;
    /// Memory tooling for development (docs/development.md, "Memory stats and the overlay"): the memory overlay, which
    /// memoryOverlayHotkey toggles, and "possible leak" warnings in the log when a counter passes its threshold.
    /// Off by default; defaultConfig() turns it on in a dev build of the library's files (like fullDebugLibrary), and
    /// the environment variable IMLUI_MEMORY_OVERLAY overrides that (applyMemoryOverlayEnvironment()).
    bool memoryDiagnostics = false;
    /// The key chord that toggles the memory overlay while memoryDiagnostics is on ("Ctrl+Shift+M": modifiers Ctrl,
    /// Shift, Alt, Super and an ImGui key name); empty: no hotkey (the warnings still run).
    std::string memoryOverlayHotkey = "Ctrl+Shift+M";
    /// Whether the memory overlay is open from the start (IMLUI_MEMORY_OVERLAY=open).
    bool memoryOverlayOpen = false;
    /// Whether an icon name no linked icon pack draws (a typo, a pack the build left out) is logged, once per name
    /// (setMissingIconWarnings()). It draws a placeholder box either way. Off by default; defaultConfig() turns it on
    /// in a dev build of the library's files (like fullDebugLibrary).
    bool missingIconWarnings = false;
    /// Whether a prop an element's type doesn't take (a typo, `Button { onClick = f }`) is logged, with its line and the
    /// closest name; it does nothing either way. Off by default; defaultConfig() turns it on in a dev build of the
    /// library's files (like fullDebugLibrary). An app that runs scripts people write (a playground) may set it itself.
    bool unknownPropWarnings = false;
    /// The key chord that reloads the script with every `state {}` at its initial values (as `ui.reload{ fresh = true }`
    /// and the error overlay's "Reload fresh" do), written like memoryOverlayHotkey. Empty (the default): no hotkey, so
    /// a shipped app's users can't reset it by accident; defaultConfig() sets "Ctrl+Shift+R" in a dev build of the
    /// library's files (like fullDebugLibrary).
    std::string freshReloadHotkey;
};

/// Applies the environment variable IMLUI_MEMORY_OVERLAY to `config`: `0` turns memoryDiagnostics off, `1` on, `open`
/// on with the overlay open from the start; unset or anything else leaves `config` as it is (logged when unknown).
/// defaultConfig() calls it; a host that builds its own EngineConfig may too.
void applyMemoryOverlayEnvironment(EngineConfig& config);

/// Mounts every `*.pak` archive in `folder` (the extension in any case), in file name order, each at the mount point
/// stored in it. Archives that can't be read or aren't valid (logged: junk, a truncated or oversized file) are
/// skipped, and so are those whose mount point is in prefix `skipPrefix`, which are read no further than their
/// header; never throws. An add-on skin's archive (`imlui_skin_*.pak`, any case) is skipped too unless one of the
/// program's linked skins (imlui.skin.linked) names it, and an icon pack's (`imlui_icons_*.pak`) unless one of its
/// linked packs (imlui.theme.linked_icons) does: a program built without a skin or a pack doesn't mount its files when
/// another program's build put them next to it. Returns how many were mounted, and adds their mount points to
/// `mountPoints` and their file names to `archives` when given.
int mountPaks(Resources& resources, const std::filesystem::path& folder, std::string_view skipPrefix = {},
              std::vector<std::string>* mountPoints = nullptr, std::vector<std::string>* archives = nullptr);

/// mountPaks() for the app's assets (platform::listAppAssets(): on Android every `*.pak` at the root of the APK's
/// assets/, where imlui_add_app puts them), in file name order, each used in place (PakMount::openAppAsset()). Does
/// nothing on a platform without app assets.
int mountAssetPaks(Resources& resources, std::string_view skipPrefix = {},
                   std::vector<std::string>* mountPoints = nullptr, std::vector<std::string>* archives = nullptr);

/// defaultConfig() with the library's own packages given: `library` and then `app`. defaultConfig() passes
/// `imlui::embedded::imlui::packages()`. It's defined (default_config.cpp, an implementation unit of this module) by
/// the target that holds that generated module, `imlui`, not by imlui_core with the rest of this module: the library's
/// files then come in two variants (src/CMakeLists.txt: the build tree's and an install's) that share one compiled
/// imlui_core, and editing them rebuilds nothing that links imlui.
[[nodiscard]] EngineConfig defaultConfigWith(int argc, char** argv, std::vector<ResourcePackage> library,
                                             std::vector<ResourcePackage> app);

/// Mounts the library's own files (`imlui:/`, `imlui:/fonts/`: the embedded copy, or the source folders in a dev
/// build, as the generated module imlui.embedded.imlui's mount() does), then those of the linked skins, icon packs and
/// features (mountLinkedSkins(), mountLinkedIconPacks(), mountLinkedFeatures()): what a harness without an Engine needs
/// (imlui_testing's HeadlessFrame and UI test runner). Defined in default_config.cpp, like defaultConfig(), so
/// imlui_core never refers to the files.
void mountLibraryFiles(Resources& resources);

/// Standard config for an app host: `imlui::Engine engine{imlui::defaultConfig(argc, argv, my_app::packages())};`
/// `app` lists the app's embedded files: `imlui::embedded::<name>::packages()`, generated by imlui_add_resources
/// from a resource manifest, one package per group of the manifest. The library's own (`imlui:/`, `imlui:/fonts/`)
/// always come first. Mounts, from the bottom of the stack (overridden) to the top (wins):
///
///  1. the embedded files of every package (none for a package built with IMLUI_EMBED_RESOURCES=OFF);
///  2. every `*.pak` next to the executable (mountPaks()), then on Android every `*.pak` in the APK's assets
///     (mountAssetPaks()). The executable's folder is where the OS says it runs from
///     when argv is the process's own command line (not argv[0], which may be a bare name found through PATH), or
///     the folder of argv[0] when the host passes a list of its own. A package built with IMLUI_PACK_RESOURCES=ON
///     (no files, no source folder) has its files in one of them, its own (ResourcePackage::archive); when that
///     archive isn't there, an error names the package. An add-on skin's or icon pack's archive is mounted only when
///     the skin or the pack is linked (mountPaks());
///  3. override folders next to the executable, named after a prefix, where they exist: `<exe folder>/app/` at
///     `app:/`, `<exe folder>/imlui/` at `imlui:/`, and likewise for the prefix of every package;
///  4. dev builds (IMLUI_DEV_PATHS=ON): each package's source folder at its mount point, where it exists, so editing
///     the sources hot-reloads. The folder serves only the files the package's manifest group selects (its
///     ResourceSelection), like the embedded copy. The environment variable IMLUI_DEV_PATHS=0 skips them, except for
///     packages without embedded files, whose folder is their only copy; when such a folder doesn't exist (the
///     executable runs on another machine), an error names it.
///
/// The entry is `app:/main.lua`. imlui's options, anywhere after argv[0] and before a `--`, are taken out of the
/// arguments: `--lua-defs <dir>` (or `--lua-defs=<dir>`) sets EngineConfig::luaDefinitions (without it the
/// environment variable IMLUI_LUA_DEFS=<dir> does), `--screenshot <png>` EngineConfig::screenshot and
/// `--screenshot-after <seconds>` EngineConfig::screenshotAfter. The first other argument that doesn't start with `-`
/// and ends in `.lua` (any case; `./-x.lua` names a script starting with `-`) is a script that replaces the app:
/// nothing above is mounted
/// at `app:/`, the script's folder is mounted there instead, and the entry is `app:/<file name>` (hot reload doesn't
/// walk that folder: `app` goes into EngineConfig::unscannedPrefixes). A relative script is
/// resolved against the current folder, or the executable's folder when it doesn't exist there (so scripts shipped
/// next to the executable, `my_app scripts/tool.lua`, run from anywhere). On Windows it's read from the UTF-16 command
/// line, so a file name outside the ANSI code page works. Every other argument, and every one after `--`, is the
/// scripts' (EngineConfig::scriptArguments, UTF-8).
///
/// Defined in default_config.cpp, not here, like the overload below: see defaultConfigWith().
[[nodiscard]] EngineConfig defaultConfig(int argc, char** argv, std::vector<ResourcePackage> app = {});

/// defaultConfig() with the packages of several embedded modules, in order:
/// `defaultConfig(argc, argv, {my_app::packages(), charts::packages()})`.
[[nodiscard]] EngineConfig defaultConfig(int argc, char** argv,
                                         std::initializer_list<std::vector<ResourcePackage>> apps);

} // namespace imlui
