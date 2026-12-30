// UiTests: runs an app's scripted UI tests headless, the way imlui::Engine runs the app, without a window.
//
// A UI test executable (linked to imlui::testing by imlui_add_ui_tests, cmake/ImluiUiTests.cmake) carries the app's
// files and its test scripts, each embedded from a resource manifest like an app's:
//
//   import imlui.testing;
//   int main(int argc, char** argv) {
//       imlui::testing::UiTests tests{imlui::testing::defaultConfig(argc, argv,
//           imlui::embedded::myapp::packages(),          // the app's own files (app:/...)
//           imlui::embedded::myapp_uitests::packages())}; // the test scripts (test:/...)
//       tests.registerType<MyElement>("MyElement");      // the app's C++ types, as with the Engine
//       return tests.run();
//   }
//
// Every file under test:/ whose name ends in `_test.lua` is a test file; each test it registers (`test(name, fn)`, the
// Lua library `require "uitest"`, imlui:/uitest/) has the id `<file>::<name>`, the file relative to test:/.
//
// Each test runs alone, in a harness of its own (imlui::testing::HeadlessFrame: an ImGui context, a Lua state, a
// simulated clock), so no test sees what another left: the built-in types and the app's registered, ui.storage in a
// new temporary folder (removed afterwards), the app's and the tests' packages mounted. The app's entry script runs as
// the Engine runs it (`ui.__load`) and its root is rendered every frame, with ui.__overlays after it (the snackbar).
// Then the test file is loaded and the test started; the runner steps it (uitest.step()), rendering the frames it asks
// for and advancing the clock while it idles, until it passes or fails. A script error reported while the test runs
// (luaui::errors(), the Engine's error overlay) fails it too.
//
// With UiTestsConfig::watch (`--watch`) the selected tests run in a window, or in the terminal itself (`--backend
// tui`), through the Engine, so a person can watch them: see runWatched() and imlui:/uitest/watch.lua, the
// driver the Engine runs as its entry script.
export module imlui.testing.ui_tests;

import std;

import imgui;
import lua;
import imlui.app.config;
import imlui.app.engine;
import imlui.app.lifecycle;
import imlui.log;
import imlui.lua.design_table;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.features.linked;
import imlui.platform.graphics_api;
import imlui.platform.process;
import imlui.platform.window;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.resources.package;
import imlui.resources.pak_mount;
import imlui.testing.files;
import imlui.testing.expected_errors;
import imlui.testing.runner_host;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;
import imlui.testing.snapshots;
import imlui.testing.watch_overlay;
import imlui.testing.watch_session;
import imlui.types.element;
import imlui.types.registry;
import imlui.types.script_object;
import imlui.types.type_info;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.skin.linked;
import imlui.skin.registry;
import imlui.theme.linked_icons;
import imlui.theme.theme;
import imlui.theme.theme_for;

export namespace imlui::testing {

/// What UiTests runs and how. defaultConfig() makes one from the command line.
struct UiTestsConfig {
    std::vector<ResourcePackage> app;    ///< the app's files (`imlui::embedded::<app>::packages()`, app:/...)
    std::vector<ResourcePackage> tests;  ///< the test scripts (test:/..., their files ending in `_test.lua`)
    std::string entry = "app:/main.lua"; ///< the app's main script, which returns the root element
    /// What the app runs in, of the backends the program links (`--backend <name>`). Empty: the first one, as the app
    /// starts. In `tui` a test sees the app as its users do there: in the terminal's cells and its skin, its frames
    /// text (t:screen, t:snapshot).
    std::string backend;
    /// The display size (the dp scale is 1), in pixels, or in the terminal's cells. 0: 1280 x 800, or 80 x 24 cells.
    /// Not used with `watch` in the terminal, which has a size of its own.
    float width = 0.0f;
    float height = 0.0f;
    /// The platform the app is loaded as (`--platform <name>`): `ui.platform` is set to it before the app's entry
    /// script runs, so the app builds that platform's UI. Empty: the build's own (`native.platform()`).
    std::string platform;
    /// The language the app is loaded in (`--language <tag>`), as setLanguage(tag) would. Empty: the system's, which is
    /// English for a test.
    std::string language;
    /// Which tests run: a test whose id (`<file>::<name>`) is the filter; when no id is, those whose id contains it,
    /// or matches it as a glob when it has `*` or `?` (`*` any characters, `?` one). Empty: all.
    std::string filter;
    bool list = false; ///< print the ids of the tests the filter selects, one per line, instead of running them
    /// The folder in which each test gets a new folder of its own for ui.storage (removed after the test). Empty: the
    /// system's temporary folder. Never the app's real per-user folder.
    std::filesystem::path storageRoot;
    int maxFrames = 100000; ///< a test that renders more frames fails (a wait that never ends)
    /// Runs every selected test this many times (headless only): a test that passed on some runs and failed on others
    /// is reported FLAKY (with its first failure) and counts as failed.
    int repeatCount = 1;
    /// Runs the tests in a window or in the terminal (`backend`), through the Engine on the real clock, one after
    /// another, so a person can watch them (docs/ui-tests.md, "Watching tests"). The same tests, report and exit code
    /// as headless.
    bool watch = false;
    /// With `watch`: how long each action (a click, a key, typing, ...) is held, its target outlined and the pointer
    /// gliding there, before it runs; and how long a passed test stays on screen. 0: full speed.
    int slowMs = 300;
    /// With `watch`: the longest a `t:wait(ms)` sleeps for real. A longer wait sleeps this long, then the app's clock
    /// skips ahead by the rest (the timers due by then fire, as headless), so a test that waits 15 minutes for a timer
    /// doesn't take 15 minutes to watch. 0: every wait skips at once; a large value: every wait sleeps in full.
    int maxWaitMs = 2000;
    /// With `watch`: each action waits for the user (Space or Enter) before it runs.
    bool step = false;
    /// With `watch`: a failed test stays on screen with its message until the user continues (Enter, or the panel's
    /// button) or closes the window. Off for unattended runs, whose window then doesn't take the focus either.
    bool pauseOnFailure = true;
    /// Where t:snapshot's golden images are (`--snapshots <dir>`): read from, and written to with `updateSnapshots`.
    /// Empty: `__snapshots__` in the source folder of the test files' package (a build with IMLUI_DEV_PATHS; without
    /// one, t:snapshot fails saying so).
    std::filesystem::path snapshotDir;
    /// Writes the golden images t:snapshot compares with instead of comparing (`--update-snapshots`): a missing one, or
    /// one that doesn't match; the snapshots pass.
    bool updateSnapshots = false;
    /// Where a snapshot that doesn't match writes the image taken and the difference. Empty: the folder
    /// `<executable name>-snapshots` next to the executable (the build tree).
    std::filesystem::path snapshotOutputDir;
    std::string usageError; ///< what defaultConfig() couldn't parse: run() prints it and the usage and returns 2
};

/// A config for `tests` of `app` from the command line: `--list`, `--filter <pattern>` (or `--filter=<pattern>`),
/// `--size <width>x<height>` (or `--size=...`), `--backend <name>` (or `--backend=<name>`), `--platform <name>` (or `--platform=<name>`),
/// `--language <tag>` (or `--language=<tag>`), `--snapshots <dir>` (or `--snapshots=<dir>`), `--update-snapshots`,
/// and the watch mode's `--watch`, `--slow <ms>` (or `--slow=<ms>`), `--max-wait <ms>` (or `--max-wait=<ms>`),
/// `--step` and `--no-pause`, which need `--watch`. Anything else is a usage error (UiTestsConfig::usageError).
[[nodiscard]] UiTestsConfig defaultConfig(int argc, char** argv, std::vector<ResourcePackage> app,
                                          std::vector<ResourcePackage> tests);

/// What a UiTests::setUp() function gets for a test: the resources and the types of what the test runs in (its own
/// harness; in watch mode, the Engine), under the Engine's names, so an app's install code can take either one (a
/// template on the host: `template <class Host> void install(Host& host)`).
class TestHost {
public:
    TestHost(Resources& resources, TypeRegistry& types, std::string test)
        : m_resources{resources}, m_types{types}, m_test{std::move(test)} {}

    /// The test being set up, `<file>::<name>` as `--list` prints it (`search_test.lua::clears the search`): a setUp
    /// can prepare some tests differently (another data folder for the tests of one file).
    [[nodiscard]] const std::string& test() const { return m_test; }

    /// The resources the app's scripts read: mount more (`host.resources().mount("data:/", ...)`).
    [[nodiscard]] Resources& resources() { return m_resources; }
    [[nodiscard]] TypeRegistry& types() { return m_types; }
    /// A file `ui.storage` holds when the app loads, as an earlier run of the app left it: the test sees the app's
    /// next run (a `savedState` with what was saved), not its first. `file` is a name as `ui.storage.write` takes
    /// it; one it would refuse fails the test.
    void store(std::string file, std::string contents) { m_stored.emplace_back(std::move(file), std::move(contents)); }
    /// What store() was given, which is then forgotten.
    [[nodiscard]] StoredFiles takeStored() { return std::exchange(m_stored, {}); }
    template <class T>
        requires std::derived_from<T, Element> && std::default_initializable<T>
    TypeInfo& registerType(std::string name) {
        return m_types.registerType<T>(std::move(name));
    }
    template <class T>
        requires std::derived_from<T, ScriptObject>
    TypeInfo& registerSingleton(std::string name, T& object) {
        return m_types.registerSingleton<T>(std::move(name), object);
    }
    template <class T>
        requires std::derived_from<T, ScriptObject>
    TypeInfo& registerSingleton(std::string name, std::shared_ptr<T> object) {
        return m_types.registerSingleton<T>(std::move(name), std::move(object));
    }

private:
    Resources& m_resources;
    TypeRegistry& m_types;
    std::string m_test;
    StoredFiles m_stored;
};

class UiTests {
public:
    explicit UiTests(UiTestsConfig config);

    /// Registers element type T as `name` in every test's Lua state, like Engine::registerType. Call before run().
    template <class T>
        requires std::derived_from<T, Element> && std::default_initializable<T>
    void registerType(std::string name) {
        m_registrars.emplace_back([name = std::move(name)](TypeRegistry& types) { types.registerType<T>(name); });
    }

    /// Exposes `object` as the global `name` in every test's Lua state, like Engine::registerSingleton. Not owned: it
    /// must outlive run(). The same object serves every test, so what one test leaves in it the next one sees.
    template <class T>
        requires std::derived_from<T, ScriptObject>
    void registerSingleton(std::string name, T& object) {
        m_registrars.emplace_back(
            [name = std::move(name), &object](TypeRegistry& types) { types.registerSingleton<T>(name, object); });
    }

    /// The same, kept alive as long as the UiTests.
    template <class T>
        requires std::derived_from<T, ScriptObject>
    void registerSingleton(std::string name, std::shared_ptr<T> object) {
        m_registrars.emplace_back([name = std::move(name), object = std::move(object)](TypeRegistry& types) {
            types.registerSingleton<T>(name, object);
        });
    }

    /// Calls `fn` for every test, before the app loads: what an app's host does besides registering types, such as
    /// mounting resources of its own or creating its backend. A singleton registered here is a new object for every
    /// test, so no test sees what another left in it; in watch mode too, where the tests share one Engine. There, the
    /// resources the first call mounts stay for every test, and later calls' mounts are dropped (mounting while the
    /// window loads images on the background pool would race those reads).
    void setUp(std::function<void(TestHost&)> fn) { m_setUps.push_back(std::move(fn)); }

    /// Lists or runs the tests the config selects, printing gtest-style lines to stdout. Returns 0 when every test
    /// ran passed (or was listed); 1 when one failed or a non-empty filter selected none; 2 on a usage error.
    int run();

private:
    struct Test {
        std::string file; ///< the test file's resource name (test:/a/b_test.lua)
        std::string id;   ///< `<file>::<name>` (the file relative to test:/), or the file alone when it didn't load
        std::string name; ///< the test's name; empty when the file didn't load
        std::string loadError;
    };
    struct Outcome {
        bool passed = false;
        std::string message;
        int frames = 0;
    };

    /// The tests of every test file the filter may select, in file and definition order.
    [[nodiscard]] std::vector<Test> discover();
    [[nodiscard]] Outcome runTest(const Test& test);
    /// The settings of `test`'s screenshots (Snapshots): the folders from the config, the test's file and name.
    /// The screen of the backend the tests run in, when it shows characters; null: a window.
    [[nodiscard]] const platform::CharacterScreen* characterScreen() const;
    [[nodiscard]] Snapshots::Settings snapshotSettings(const Test& test) const;
    /// Runs `tests` in a window or the terminal (UiTestsConfig::watch), printing as run() does; in the terminal once
    /// the app has left it. Returns run()'s exit code.
    [[nodiscard]] int runWatched(const std::vector<Test>& tests);

    UiTestsConfig m_config;
    std::set<std::string> m_warned; ///< the warnings about props said in this run: every test loads the app again
    std::vector<std::function<void(TypeRegistry&)>> m_registrars;
    std::vector<std::function<void(TestHost&)>> m_setUps;
    /// The golden images the run compared so far: two tests never share one.
    std::shared_ptr<Snapshots::Taken> m_snapshotsTaken = std::make_shared<Snapshots::Taken>();
};

} // namespace imlui::testing

module :private;

namespace imlui::testing {

namespace {

namespace fs = std::filesystem;

/// What the test files' names end in.
constexpr std::string_view testFileSuffix = "_test.lua";
constexpr std::string_view testRoot = "test:/";
/// The names the runner keeps in the UI script environment.
constexpr std::string_view rootName = "__uitest_root";
constexpr std::string_view libraryName = "__uitest";
/// The watch mode's driver, the Engine's entry script (src/testing/resources/uitest/watch.lua), and the global the
/// session is registered as for it.
constexpr std::string_view watchEntry = "imlui:/uitest/watch.lua";
/// The shortest time between two frames of a watched run, in seconds: below a 60 Hz display's, which paces them itself.
constexpr double watchFrameInterval = 0.01;
constexpr std::string_view sessionName = "__uitest_watch";
/// The Lua global of t:expectError's side (ExpectedErrors), registered in every test's state.
constexpr std::string_view expectedErrorsName = "__uitest_errors";
/// The Lua global of the headless runner's RunnerHost (the real clock).
constexpr std::string_view hostName = "__uitest_host";

/// What every test's Lua state runs before the app loads, headless and in watch mode (imlui:/uitest/watch.lua does the
/// same): openAppSettings() only records what it is asked for and the file dialogs (when the program links the
/// filedialogs feature) wait for the test's answer, so nothing in a test opens the OS's settings or a dialog; the
/// clipboard is the test's own, not the user's; sounds (with the audio feature) play unheard, on the app's clock; no
/// microphone and no camera is turned on (there are none, with the microphone and the camera feature); what is saved to
/// the user's gallery (with the gallery feature) goes to a temporary folder (runTest() names it);
/// os.time() and os.date() are pinned to a date that moves with the app's clock (docs/ui-tests.md, "How it runs").
constexpr std::string_view testDefaults = "native.injectOpenAppSettings(true); "
                                          "if native.injectFileDialogs then native.injectFileDialogs(true) end; "
                                          "native.injectClipboard(true); "
                                          "if native.audioFollowClock then native.audioFollowClock() end; "
                                          "if native.microphoneNone then native.microphoneNone() end; "
                                          "if native.cameraNone then native.cameraNone() end; "
                                          "require('uitest.clock').install()";

/// The designs as a new process has them, before an app loads: the ones registered in C++, none from Lua, as the
/// host's reload clears them (HostSettings::reload). The runner loads the app once to list a file's tests and again for
/// every test, in one process; designs an earlier load registered (registerDesign) would still be there, so a later
/// load couldn't tell the designs it adds. The theme is the default already: a harness puts it back when its test
/// changed it (HeadlessFrame), and the Engine starts from it.
void freshDesignState() { luaui::clearLuaDesigns(); }

/// The Lua global of t:snapshot's and t:screen's side (Snapshots), registered in every test's state: headless, and
/// for t:screen in a watched terminal.
constexpr std::string_view snapshotsName = "__uitest_snapshots";
/// The folder of the golden images in the test files' source folder.
constexpr std::string_view snapshotFolder = "__snapshots__";
/// What `--platform` takes: the platforms of `ui.PLATFORMS`.
constexpr std::array<std::string_view, 6> platformNames{"windows", "macos", "linux", "android", "ios", "web"};

void printUsage(std::ostream& out) {
    out << "usage: <ui tests> [--list] [--filter <pattern>] [--size <width>x<height>] [--repeat <n>]\n"
           "                  [--backend <name>] [--platform <name>] [--language <tag>]\n"
           "                  [--snapshots <dir>] [--update-snapshots]\n"
           "                  [--watch [--slow <ms>] [--max-wait <ms>] [--step] [--no-pause]]\n"
           "  --list               print the test ids (<file>::<name>), one per line\n"
           "  --filter <pattern>   run the test with that id, else those whose id contains it or matches it as a\n"
           "                       glob (* and ?)\n"
           "  --size <w>x<h>       the display size in pixels (default 1280x800); with --watch, the window's in dp;\n"
           "                       in the terminal, in its cells (default 80x24; not with --watch: it has its own)\n"
           "  --repeat <n>         run every test n times; one that passes and fails is reported FLAKY\n"
           "  --backend <name>     run the app in a window or in the terminal (gui, tui; default: the first\n"
           "                       the program links)\n"
           "  --platform <name>    load the app as windows, macos, linux, android or ios (ui.platform; default:\n"
           "                       the build's own)\n"
           "  --language <tag>     load the app in that language, as setLanguage(tag) (default: en)\n"
           "  --snapshots <dir>    the folder of t:snapshot's golden images (default: __snapshots__ in the test\n"
           "                       files' source folder)\n"
           "  --update-snapshots   write t:snapshot's golden images instead of comparing (new or changed ones)\n"
           "  --watch              run the tests in a window, or in this terminal (--backend tui), to watch them\n"
           "                       (Esc stops the run, in the terminal Ctrl+C too)\n"
           "  --slow <ms>          with --watch: hold each action this long first (default 300; 0: full speed)\n"
           "  --max-wait <ms>      with --watch: the longest a t:wait sleeps; a longer one skips the clock ahead\n"
           "                       by the rest (default 2000; 0: every wait skips at once)\n"
           "  --step               with --watch: wait for Space or Enter before each action\n"
           "  --no-pause           with --watch: don't stop at a failure (for unattended runs)\n";
}

/// The lines run() prints for a test: before it, and its outcome.
void printStarted(std::ostream& out, const std::string& id) { out << "[ RUN      ] " << id << std::endl; }
void printFinished(std::ostream& out, const std::string& id, bool passed, const std::string& message, int frames) {
    if (passed) {
        out << std::format("[       OK ] {} ({} frames)", id, frames) << std::endl;
    } else {
        out << message << '\n';
        out << std::format("[  FAILED  ] {} ({} frames)", id, frames) << std::endl;
    }
}

/// The summary after the tests: `ran` of them ran, `failed` failed.
void printSummary(std::ostream& out, std::size_t ran, const std::vector<std::string>& failed) {
    out << std::format("[==========] {} UI test{} ran.", ran, ran == 1 ? "" : "s") << '\n';
    out << std::format("[  PASSED  ] {} test{}.", ran - failed.size(), ran - failed.size() == 1 ? "" : "s") << '\n';
    if (!failed.empty()) {
        out << std::format("[  FAILED  ] {} test{}, listed below:", failed.size(), failed.size() == 1 ? "" : "s")
            << '\n';
        for (const std::string& id : failed)
            out << "[  FAILED  ] " << id << '\n';
    }
    out << std::flush;
}

/// stdout, for a watched run's report. In the terminal the app's picture is there until the run is over: the report is
/// kept, and printed when this goes, so after an exception too. A process that dies (a crash) loses it: the terminal's
/// window then says which test ran (CharacterScreen::lastWords).
class WatchReport {
public:
    explicit WatchReport(bool inTerminal) : m_out{inTerminal ? m_kept : std::cout} {}
    ~WatchReport() { std::cout << m_kept.view() << std::flush; }
    WatchReport(const WatchReport&) = delete;
    WatchReport& operator=(const WatchReport&) = delete;

    [[nodiscard]] std::ostream& out() { return m_out; }

private:
    std::ostringstream m_kept;
    std::ostream& m_out;
};

/// The frame in ImGui::GetDrawData(), in characters.
TextFrame characterFrame(const platform::CharacterScreen& characters) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    TextFrame text{.columns = static_cast<int>(display.x / characters.cellWidth),
                   .rows = static_cast<int>(display.y / characters.cellHeight),
                   .cellWidth = characters.cellWidth,
                   .cellHeight = characters.cellHeight,
                   .cells = {}};
    text.cells = characters.cells(text.columns, text.rows);
    return text;
}
/// The same without what the watch mode's overlay drew in ImGui's foreground list, where the app may draw too.
TextFrame characterFrameWithoutOverlay(const platform::CharacterScreen& characters) {
    ImDrawList& list = *ImGui::GetForegroundDrawList(ImGui::GetMainViewport());
    const auto [first, last] = overlayIndices();
    const auto all = list.CmdBuffer;
    list.CmdBuffer.resize(0);
    for (const ImDrawCmd& cmd : all) {
        const auto keep = [&](unsigned from, unsigned to) {
            if (from >= to) return;
            ImDrawCmd part = cmd;
            part.IdxOffset = from;
            part.ElemCount = to - from;
            list.CmdBuffer.push_back(part);
        };
        const unsigned end = cmd.IdxOffset + cmd.ElemCount;
        keep(cmd.IdxOffset, std::min(end, first));
        keep(std::max(cmd.IdxOffset, last), end);
    }
    TextFrame text = characterFrame(characters);
    list.CmdBuffer = all;
    return text;
}

/// The environment variable `name`, "" when unset.
std::string environment(const char* name) {
    // MSVC's CRT deprecates getenv in favor of _dupenv_s; read once, before the Engine starts (the CRT's copy of the
    // environment is then made before a debug build's leak report takes its checkpoint, not shown as left behind).
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* value = std::getenv(name);
#pragma clang diagnostic pop
    return value ? std::string{value} : std::string{};
}

/// `s` as a Lua string literal.
std::string quote(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (byte < 0x20 || byte == 0x7f) {
            out += std::format("\\{:03d}", byte);
        } else {
            out += c;
        }
    }
    return out + "\"";
}

/// Whether `text` matches glob `pattern` (`*` any characters, `?` one).
bool globMatch(std::string_view pattern, std::string_view text) {
    std::size_t p = 0;
    std::size_t t = 0;
    std::size_t star = std::string_view::npos;
    std::size_t resume = 0;
    while (t < text.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == text[t])) {
            ++p;
            ++t;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            resume = t;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            t = ++resume;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*')
        ++p;
    return p == pattern.size();
}

bool isGlob(std::string_view pattern) { return pattern.find_first_of("*?") != std::string_view::npos; }

/// The value of option `name` at args[i] (`--name value` or `--name=value`), advancing i past it; nullopt when args[i]
/// isn't that option. `missing` is set when the value is.
std::optional<std::string> optionValue(const std::vector<std::string>& args, std::size_t& i, std::string_view name,
                                       bool& missing) {
    const std::string& arg = args[i];
    if (arg == name) {
        if (i + 1 >= args.size()) {
            missing = true;
            return std::string{};
        }
        return args[++i];
    }
    if (arg.starts_with(name) && arg.size() > name.size() && arg[name.size()] == '=')
        return arg.substr(name.size() + 1);
    return std::nullopt;
}

/// Mounts `packages` as an app's: the embedded files, a packed package's own archive (no files, no source folder:
/// ResourcePackage::archive, next to the executable), and a dev build's source folders over them where they exist.
/// Only those archives: other programs' builds put theirs in the same folder (another app's, a test app's that fails
/// on purpose). The library's, the linked skins' and packs' and the test library's are mounted by their own mount().
void mountPackages(Resources& resources, const std::vector<ResourcePackage>& packages) {
    std::vector<std::string> archives; // one manifest's packages share an archive: mounted once
    for (const ResourcePackage& p : packages) {
        if (p.files) resources.mount(p.mountPoint, p.files);
        if (!p.files && p.sourceDir.empty() && !p.archive.empty() && !std::ranges::contains(archives, p.archive))
            archives.push_back(p.archive);
    }
    if (!archives.empty()) {
        const std::optional<fs::path> exe = platform::executablePath();
        for (const std::string& archive : archives) {
            std::string error = "the executable's folder is unknown";
            std::shared_ptr<PakMount> pak = exe ? PakMount::open(exe->parent_path() / archive, &error) : nullptr;
            if (!pak) {
                log::error("can't mount {}: {}", archive, error);
                continue;
            }
            const std::string at = pak->mountPoint(); // before the move below: argument order is unspecified
            resources.mount(at, std::move(pak));
        }
    }
    for (const ResourcePackage& p : packages) {
        if (p.sourceDir.empty()) continue;
        const fs::path dir{std::u8string{p.sourceDir.begin(), p.sourceDir.end()}};
        std::error_code ec;
        if (fs::is_directory(dir, ec))
            resources.mount(p.mountPoint, std::make_shared<DirectoryMount>(dir, p.selection));
    }
}

/// A new folder under `root` (the system's temporary folder when empty), removed by the destructor, with an empty one in it
/// for ui.storage, path(), and a name for the gallery's, gallery(), which is made when something is saved.
class StorageFolder {
public:
    explicit StorageFolder(const fs::path& root) {
        std::error_code ec;
        const fs::path base = root.empty() ? fs::temp_directory_path(ec) : root;
        std::random_device random;
        for (int attempt = 0; attempt < 100 && m_path.empty(); ++attempt) {
            const fs::path candidate = base / std::format("imlui-uitest-{:08x}{:08x}", random(), random());
            if (fs::create_directories(candidate / "storage", ec)) m_path = candidate;
        }
    }
    ~StorageFolder() {
        std::error_code ec;
        if (!m_path.empty()) fs::remove_all(m_path, ec);
    }
    StorageFolder(const StorageFolder&) = delete;
    StorageFolder& operator=(const StorageFolder&) = delete;
    StorageFolder(StorageFolder&&) = delete;
    StorageFolder& operator=(StorageFolder&&) = delete;

    /// Empty when no folder could be made.
    [[nodiscard]] fs::path path() const { return m_path.empty() ? fs::path{} : m_path / "storage"; }
    [[nodiscard]] fs::path gallery() const { return m_path / "gallery"; }

private:
    fs::path m_path;
};

/// The errors reported so far (luaui::errors()), one per line.
std::string reportedErrors() {
    std::string out = "script error:";
    for (const std::string& e : luaui::errors())
        out += "\n" + e;
    return out;
}

/// What uitest.step() returned: the step, and its argument as a number (when it is one) and as text.
struct Step {
    std::string what;
    std::optional<double> number;
    std::string text;
    std::string error; ///< the error step() raised
};
Step callStep(HeadlessFrame& h) {
    Step out;
    lua::State* state = h.state();
    const int top = lua::gettop(state);
    if (h.pushName(libraryName) != lua::Type::Table) {
        lua::settop(state, top);
        out.error = "the UI test library isn't loaded";
        return out;
    }
    lua::getfield(state, -1, "step");
    if (lua::pcall(state, 0, 2, 0) != lua::ok) {
        out.error = lua::toStringAny(state, -1);
    } else {
        out.what = lua::toStringAny(state, -2);
        if (lua::type(state, -1) == lua::Type::Number) out.number = lua::tonumber(state, -1);
        if (lua::type(state, -1) != lua::Type::Nil) out.text = lua::toStringAny(state, -1);
    }
    lua::settop(state, top);
    return out;
}

/// The arguments after the program's name in UTF-8, as the tests' ids are: on Windows `argv` is in the ANSI code page,
/// so the process's own arguments come from the OS. A list a host made up is taken as it is.
std::vector<std::string> argumentsInUtf8(int argc, char** argv) {
    const platform::ProcessArguments own = platform::processArguments(argc, argv);
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
        if (!own.ofThisProcess) continue;
        try {
            const std::u8string utf8 = own.args[static_cast<std::size_t>(i)].u8string();
            args.back().assign(utf8.begin(), utf8.end());
        } catch (const std::system_error&) { // NOLINT(bugprone-empty-catch): not valid UTF-16: no id, left as it is
        }
    }
    return args;
}

} // namespace

UiTestsConfig defaultConfig(int argc, char** argv, std::vector<ResourcePackage> app,
                            std::vector<ResourcePackage> tests) {
    UiTestsConfig config;
    config.app = std::move(app);
    config.tests = std::move(tests);
    const std::vector<std::string> args = argumentsInUtf8(argc, argv);
    bool slowGiven = false;
    bool maxWaitGiven = false;
    bool stepGiven = false;
    bool noPauseGiven = false;
    bool repeatGiven = false;
    bool sizeGiven = false;
    for (std::size_t i = 0; i < args.size() && config.usageError.empty(); ++i) {
        bool missing = false;
        if (args[i] == "--list") {
            config.list = true;
        } else if (args[i] == "--watch") {
            config.watch = true;
        } else if (args[i] == "--update-snapshots") {
            config.updateSnapshots = true;
        } else if (auto snapshots = optionValue(args, i, "--snapshots", missing)) {
            if (missing || snapshots->empty()) config.usageError = "--snapshots needs a folder";
            config.snapshotDir = fs::path{std::u8string{snapshots->begin(), snapshots->end()}};
        } else if (args[i] == "--step") {
            config.step = true;
            stepGiven = true;
        } else if (args[i] == "--no-pause") {
            config.pauseOnFailure = false;
            noPauseGiven = true;
        } else if (auto slow = optionValue(args, i, "--slow", missing)) {
            int ms = -1;
            const char* end = slow->data() + slow->size();
            if (const auto r = std::from_chars(slow->data(), end, ms); missing || r.ec != std::errc{} || r.ptr != end)
                ms = -1;
            if (ms < 0) config.usageError = "--slow needs a number of milliseconds >= 0";
            config.slowMs = ms;
            slowGiven = true;
        } else if (auto maxWait = optionValue(args, i, "--max-wait", missing)) {
            int ms = -1;
            const char* end = maxWait->data() + maxWait->size();
            if (const auto r = std::from_chars(maxWait->data(), end, ms);
                missing || r.ec != std::errc{} || r.ptr != end)
                ms = -1;
            if (ms < 0) config.usageError = "--max-wait needs a number of milliseconds >= 0";
            config.maxWaitMs = ms;
            maxWaitGiven = true;
        } else if (auto count = optionValue(args, i, "--repeat", missing)) {
            int n = 0;
            const char* end = count->data() + count->size();
            if (const auto r = std::from_chars(count->data(), end, n); missing || r.ec != std::errc{} || r.ptr != end)
                n = 0;
            if (n < 1) config.usageError = "--repeat needs a number of runs >= 1";
            config.repeatCount = std::max(n, 1);
            repeatGiven = true;
        } else if (auto backend = optionValue(args, i, "--backend", missing)) {
            const auto links = [](const platform::Backend& b) { return std::string{b.name}; };
            if (missing || backend->empty() || !linkedBackend(*backend))
                config.usageError = std::format("--backend needs one this program links: {}",
                                                linkedBackends() | std::views::transform(links) |
                                                    std::views::join_with(std::string{", "}) |
                                                    std::ranges::to<std::string>());
            config.backend = std::move(*backend);
        } else if (auto name = optionValue(args, i, "--platform", missing)) {
            if (missing || std::ranges::find(platformNames, std::string_view{*name}) == platformNames.end())
                config.usageError = "--platform needs one of windows, macos, linux, android, ios, web";
            config.platform = std::move(*name);
        } else if (auto tag = optionValue(args, i, "--language", missing)) {
            if (missing || tag->empty()) config.usageError = "--language needs a language's tag (uk, pt-BR)";
            config.language = std::move(*tag);
        } else if (auto filter = optionValue(args, i, "--filter", missing)) {
            if (missing) config.usageError = "--filter needs a pattern";
            config.filter = std::move(*filter);
        } else if (auto size = optionValue(args, i, "--size", missing)) {
            sizeGiven = true;
            int width = 0;
            int height = 0;
            const std::size_t x = size->find('x');
            if (!missing && x != std::string::npos) {
                const char* first = size->data();
                const char* end = size->data() + size->size();
                const auto w = std::from_chars(first, first + x, width);
                const auto h = std::from_chars(first + x + 1, end, height);
                if (w.ec != std::errc{} || w.ptr != first + x || h.ec != std::errc{} || h.ptr != end) width = 0;
            }
            if (width <= 0 || height <= 0) config.usageError = "--size needs <width>x<height>, e.g. 1280x800";
            config.width = static_cast<float>(width);
            config.height = static_cast<float>(height);
        } else {
            config.usageError = "unknown argument '" + args[i] + "'";
        }
    }
    if (config.usageError.empty() && config.watch && repeatGiven) config.usageError = "--repeat doesn't go with --watch";
    if (config.usageError.empty() && config.watch && config.updateSnapshots)
        config.usageError = "--update-snapshots doesn't go with --watch (it takes no screenshots)";
    if (config.usageError.empty() && !config.watch && (slowGiven || maxWaitGiven || stepGiven || noPauseGiven))
        config.usageError = std::string{slowGiven      ? "--slow"
                                        : maxWaitGiven ? "--max-wait"
                                        : stepGiven    ? "--step"
                                                       : "--no-pause"} +
                            " needs --watch";
    if (const platform::Backend* backend = linkedBackend(config.backend);
        config.usageError.empty() && config.watch && sizeGiven && backend && backend->characters)
        config.usageError = "--size doesn't go with --watch in the terminal: the tests run at the terminal's size";
    return config;
}

UiTests::UiTests(UiTestsConfig config) : m_config{std::move(config)} {
    if (m_config.width > 0.0f && m_config.height > 0.0f) return;
    const platform::CharacterScreen* characters = characterScreen();
    m_config.width = characters ? static_cast<float>(characters->columns) : 1280.0f;
    m_config.height = characters ? static_cast<float>(characters->rows) : 800.0f;
}

const platform::CharacterScreen* UiTests::characterScreen() const {
    const platform::Backend* backend = linkedBackend(m_config.backend);
    return backend ? backend->characters : nullptr;
}

std::vector<UiTests::Test> UiTests::discover() {
    // Only the file a test id names, when the filter is one: each CTest runs its test by id.
    std::string onlyFile;
    if (!isGlob(m_config.filter))
        if (const std::size_t sep = m_config.filter.find("::"); sep != std::string::npos)
            onlyFile = std::string{testRoot} + m_config.filter.substr(0, sep);

    std::vector<std::string> files;
    {
        Resources resources;
        mountPackages(resources, m_config.tests);
        for (std::string& name : resources.listRecursive(testRoot))
            if (name.ends_with(testFileSuffix) && (onlyFile.empty() || name == onlyFile))
                files.push_back(std::move(name));
    }

    std::vector<Test> tests;
    for (const std::string& file : files) {
        const std::string relative = file.substr(testRoot.size());
        // The file's tests, as its test() calls register them: loaded as for a run, with the app loaded first, so the
        // file's top level sees what a test does.
        Outcome load = runTest({.file = file, .id = relative, .name = {}, .loadError = {}});
        if (!load.passed) {
            tests.push_back({.file = file, .id = relative, .name = {}, .loadError = std::move(load.message)});
            continue;
        }
        std::istringstream names{load.message};
        for (std::string name; std::getline(names, name);)
            tests.push_back({.file = file, .id = relative + "::" + name, .name = name, .loadError = {}});
    }

    const std::string& filter = m_config.filter;
    if (filter.empty()) return tests;
    std::vector<Test> selected;
    if (std::ranges::any_of(tests, [&](const Test& t) { return t.id == filter; })) {
        std::ranges::copy_if(tests, std::back_inserter(selected), [&](const Test& t) { return t.id == filter; });
    } else {
        std::ranges::copy_if(tests, std::back_inserter(selected), [&](const Test& t) {
            return isGlob(filter) ? globMatch(filter, t.id) : t.id.find(filter) != std::string::npos;
        });
    }
    return selected;
}

Snapshots::Settings UiTests::snapshotSettings(const Test& test) const {
    Snapshots::Settings settings;
    settings.goldenDir = m_config.snapshotDir;
    if (settings.goldenDir.empty())
        for (const ResourcePackage& p : m_config.tests)
            if (p.mountPoint == testRoot && !p.sourceDir.empty()) {
                settings.goldenDir = fs::path{std::u8string{p.sourceDir.begin(), p.sourceDir.end()}} / snapshotFolder;
                break;
            }
    settings.outputDir = m_config.snapshotOutputDir;
    if (settings.outputDir.empty()) {
        if (const std::optional<fs::path> exe = platform::executablePath()) {
            settings.outputDir = exe->parent_path() / fs::path{exe->stem()}.concat("-snapshots");
        } else {
            std::error_code ec;
            settings.outputDir = fs::temp_directory_path(ec) / "imlui-uitest-snapshots";
        }
    }
    settings.update = m_config.updateSnapshots;
    settings.testFile = test.file.substr(testRoot.size());
    settings.testName = test.name;
    settings.taken = m_snapshotsTaken;
    settings.characters = characterScreen() != nullptr;
    return settings;
}

UiTests::Outcome UiTests::runTest(const Test& test) {
    Outcome out;
    const StorageFolder storage{m_config.storageRoot};
    if (storage.path().empty()) {
        out.message = "can't create a storage folder for the test";
        return out;
    }
    freshDesignState();
    // t:snapshot's side (imlui.testing.snapshots): the frame it asks for is drawn on the CPU right after its Render.
    const auto snapshots = std::make_shared<Snapshots>(snapshotSettings(test));
    HeadlessFrame* frame = nullptr;
    const platform::CharacterScreen* characters = characterScreen();
    HeadlessFrame h{{
        .width = m_config.width * (characters ? characters->cellWidth : 1.0f),
        .height = m_config.height * (characters ? characters->cellHeight : 1.0f),
        .builtins = true,
        .checkProps = true,
        .firstWarning = [this](std::string_view warning) { return m_warned.emplace(warning).second; },
        // The terminal's fonts from the start, as its window sets them before the Engine loads any: faces loaded with
        // ImGui's loader would keep what they have only in a window (the emoji font, color glyphs).
        .useFonts = characters ? characters->useFonts : nullptr,
        .storageDir = storage.path(),
        .rootWindow = false, // the app's root opens its own window, as in the Engine
        .overlays = true,
        .afterRender =
            [&] {
                if (!frame || !snapshots->wantsCapture()) return;
                if (characters)
                    snapshots->captured(characterFrame(*characters));
                else
                    snapshots->captured(rasterize(*ImGui::GetDrawData(), frame->textures()));
            },
    }};
    frame = &h;
    const platform::Backend* backend = linkedBackend(m_config.backend);
    if (characters) { // as the Engine with that backend: its skin when the program links it
        h.renderer().setCharacters(true);
        if (const std::string design{backend->design}; hasDesign(design)) setDefaultDesign(design);
        setTheme(defaultTheme());
        applyPendingTheme();
    }
    for (const auto& registrar : m_registrars)
        registrar(h.types());
    // t:expectError's side (imlui.testing.expected_errors), fresh for every test.
    resetExpectedErrors();
    h.types().registerSingleton(std::string{expectedErrorsName}, std::make_shared<ExpectedErrors>());
    h.types().registerSingleton(std::string{hostName}, std::make_shared<RunnerHost>()); // the real clock
    h.types().registerSingleton(std::string{snapshotsName}, snapshots);
    mountPackages(h.resources(), m_config.app);
    mountPackages(h.resources(), m_config.tests);
    {
        TestHost host{h.resources(), h.types(), test.id};
        for (const auto& setUp : m_setUps)
            setUp(host);
        if (std::string problem = writeStored(storage.path(), host.takeStored()); !problem.empty()) {
            out.message = std::move(problem);
            return out;
        }
    }

    const auto fail = [&](std::string message) {
        out.passed = false;
        out.message = std::move(message);
        return out;
    };
    // What every test gets before the app loads (as watch.lua does): openAppSettings() recorded, not opened
    // (native.injectOpenAppSettings), and the wall clock pinned (imlui:/uitest/clock.lua).
    if (std::string error = h.run(std::string{testDefaults}); !error.empty())
        return fail("setting the test up: " + error);
    if (linkedFeature("gallery")) {
        const std::u8string folder = storage.gallery().u8string();
        if (std::string error =
                h.run(std::format("native.injectGallery({})", quote(std::string{folder.begin(), folder.end()})));
            !error.empty())
            return fail("setting the gallery up: " + error);
    }
    // The platform asked for, before the app builds its UI; then the app as the Engine loads it, the test file and
    // the test.
    if (!m_config.platform.empty())
        if (std::string error = h.run(std::format("ui.platform = {}", quote(m_config.platform))); !error.empty())
            return fail("setting the platform: " + error);
    if (!m_config.language.empty())
        if (std::string error = h.run(std::format("ui.native.setLanguageChoice({}, true)", quote(m_config.language))); !error.empty())
            return fail("setting the language: " + error);
    if (std::string error = h.run(std::format("{} = ui.__load({})", rootName, quote(m_config.entry))); !error.empty())
        return fail("loading " + m_config.entry + ": " + error);
    {
        const lua::Type root = h.pushName(rootName);
        // As the Engine does before the app's first frame; without the feature, what uses the docking tells.
        if (root == lua::Type::Table && linkedFeature("docking"))
            luaui::protectedCall(h.state(), "the root window's docking", [&] {
                h.pushName(rootName);
                if (luaui::Node{h.state(), -1}.boolean("docking", false))
                    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
            });
        lua::pop(h.state());
        if (root != lua::Type::Table)
            return fail(m_config.entry + ": the script must return a root element, e.g. `return ApplicationWindow "
                                         "{ ... }`");
    }
    if (std::string error =
            // uitest.root: the app's root, where the tests' queries (t:find) start their walk.
            h.run(std::format("{} = require 'uitest'; {}.root = {}; {}.loadFile({})", libraryName, libraryName,
                              rootName, libraryName, quote(test.file)));
        !error.empty())
        return fail("loading " + test.file + ": " + error);
    if (!luaui::errors().empty()) return fail(reportedErrors());
    if (test.name.empty()) {
        // Discovery: the names, one per line, in the message.
        if (std::string error = h.run(std::format("__uitest_names = table.concat({}.names(), '\\n')", libraryName));
            !error.empty())
            return fail("listing the tests of " + test.file + ": " + error);
        lua::State* state = h.state();
        h.pushName("__uitest_names");
        out.message = lua::isstring(state, -1) ? std::string{lua::tostring(state, -1)} : std::string{};
        lua::pop(state);
        out.passed = true;
        return out;
    }
    if (std::string error = h.run(std::format("{}.start({})", libraryName, quote(test.name))); !error.empty())
        return fail(error);

    const auto renderFrame = [&]() -> bool {
        runPosted(); // what worker threads handed to the main thread, as the Engine's loop runs it between frames
        h.renderFrame(rootName);
        ++out.frames;
        return unexpectedErrors().empty() && out.frames <= m_config.maxFrames;
    };
    const auto frameFailure = [&] {
        if (!unexpectedErrors().empty()) return fail(reportedErrors());
        return fail(std::format("the test rendered more than {} frames (a wait that never ends?)", m_config.maxFrames));
    };
    for (;;) {
        const Step step = callStep(h);
        if (!step.error.empty()) return fail("uitest.step: " + step.error);
        const std::string& what = step.what;
        if (what == "pass") {
            // One more frame, as the app goes on after the test (and the watch mode shows it): what the test left
            // behind (a binding that now raises) still fails it.
            if (!renderFrame()) {
                if (!unexpectedErrors().empty())
                    return fail("script errors after the test ended: " + reportedErrors());
                return frameFailure();
            }
            out.passed = true;
            return out;
        }
        if (what == "fail") return fail(step.text.empty() ? "failed" : step.text);
        const double amount = step.number.value_or(-1.0);
        if (what == "frames") {
            if (amount < 1.0 || amount != std::floor(amount))
                return fail("uitest.step: \"frames\" needs a whole number of frames >= 1, got '" + step.text + "'");
            for (double i = 0; i < amount; ++i)
                if (!renderFrame()) return frameFailure();
        } else if (what == "sleep") {
            // A wait past its budget of the simulated clock, for background work: real time passes (the posted
            // results run before the next frame), then a frame.
            if (!(amount >= 0.0 && amount <= 1.0))
                return fail("uitest.step: \"sleep\" needs a number of seconds from 0 to 1, got '" + step.text + "'");
            std::this_thread::sleep_for(std::chrono::duration<double>(amount));
            if (!renderFrame()) return frameFailure();
        } else if (what == "idle") {
            if (!(amount >= 0.0))
                return fail("uitest.step: \"idle\" needs a number of seconds >= 0, got '" + step.text + "'");
            // A frame the app asked for as soon as possible (a handler changed its state, input's settle period, a
            // moving animation) is rendered first, at the frame rate, as the Engine's loop renders it before it
            // sleeps; the idle is what is left of the wait. Idling over it made the long frame after the idle the
            // one a transition starts in, which steps a value at rest by at most imlui.runtime.animation's
            // idleStepCap: a BottomSheet its own button closed then slid out over 30 more frames, its scrim taking
            // the clicks meant for the page. A wait shorter than a frame has no room for it: it idles, as before,
            // so the clock moves by the wait and a frame either way.
            if (amount >= static_cast<double>(h.deltaTime()) && frameRequested()) {
                const double before = h.time();
                if (!renderFrame()) return frameFailure();
                h.advanceTime(std::max(0.0, amount - (h.time() - before)));
            } else {
                h.advanceTime(amount);
            }
            if (!renderFrame()) return frameFailure();
        } else if (what == "quit") {
            // t:quit: what the Engine runs when its loop ends, between two frames as there. No frame of its own.
            runQuitHooks(h.state());
            if (!unexpectedErrors().empty()) return frameFailure();
        } else {
            return fail("uitest.step: unknown step '" + what + "'");
        }
    }
}

int UiTests::run() {
    if (!m_config.usageError.empty()) {
        std::cerr << m_config.usageError << '\n';
        printUsage(std::cerr);
        return 2;
    }
    const std::vector<Test> tests = discover();
    if (m_config.list) {
        for (const Test& t : tests)
            std::cout << t.id << '\n';
        std::cout << std::flush;
        return tests.empty() && !m_config.filter.empty() ? 1 : 0;
    }
    if (tests.empty()) {
        if (m_config.filter.empty()) {
            std::cout << "[==========] No UI tests (no test:/**/*" << testFileSuffix << " file)." << std::endl;
            return 0;
        }
        std::cout << "[==========] No UI test matches the filter '" << m_config.filter << "'." << std::endl;
        return 1;
    }

    std::cout << std::format("[==========] Running {} UI test{}.", tests.size(), tests.size() == 1 ? "" : "s")
              << std::endl;
    if (m_config.watch) return runWatched(tests);
    std::vector<std::string> failed;
    const int runs = std::max(m_config.repeatCount, 1);
    for (const Test& t : tests) {
        printStarted(std::cout, t.id);
        if (!t.loadError.empty()) {
            printFinished(std::cout, t.id, false, t.loadError, 0);
            failed.push_back(t.id);
            continue;
        }
        // Every run in a fresh harness (runTest): the first failure is the one reported.
        int failures = 0;
        Outcome first;
        Outcome outcome;
        for (int run = 0; run < runs; ++run) {
            outcome = runTest(t);
            if (!outcome.passed && failures++ == 0) first = outcome;
        }
        if (failures == 0) {
            printFinished(std::cout, t.id, true, {}, outcome.frames);
        } else if (failures < runs) {
            std::cout << first.message << '\n';
            std::cout << std::format("[  FLAKY   ] {} (failed {} of {} runs)", t.id, failures, runs) << std::endl;
            failed.push_back(t.id);
        } else {
            printFinished(std::cout, t.id, false, first.message, first.frames);
            failed.push_back(t.id);
        }
    }
    featuresShutdown(); // as the Engine at its end: what a test turned on for real (a sound device)
    printSummary(std::cout, tests.size(), failed);
    return failed.empty() ? 0 : 1;
}

int UiTests::runWatched(const std::vector<Test>& tests) {
    const StorageFolder storage{m_config.storageRoot};
    if (storage.path().empty()) {
        std::cout << "can't create a storage folder for the tests" << std::endl;
        return 1;
    }
    const platform::CharacterScreen* characters = characterScreen();
    WatchReport report{characters != nullptr}; // before the Engine: the terminal is given back first
    std::ostream& out = report.out();
    std::shared_ptr<Snapshots> screen; // t:screen's side: t:snapshot is skipped, so it needs no folders
    if (characters) {
        Snapshots::Settings settings;
        settings.characters = true;
        screen = std::make_shared<Snapshots>(std::move(settings));
    }
    std::vector<WatchSession::Test> list;
    for (const Test& t : tests)
        list.push_back({.file = t.file, .id = t.id, .name = t.name, .loadError = t.loadError});
    Engine* engine = nullptr; // set while the Engine below runs: the session's `next` sets the next test up on it
    bool warnedLateMount = false; // a later setUp's mount that isn't applied, reported once
    WatchSession session{std::move(list),
                         {
                             .entry = m_config.entry,
                             .slowMs = static_cast<double>(m_config.slowMs),
                             .maxWaitMs = static_cast<double>(m_config.maxWaitMs),
                             .step = m_config.step,
                             .pause = m_config.pauseOnFailure,
                             .maxFrames = m_config.maxFrames,
                             .width = static_cast<double>(m_config.width),
                             .height = static_cast<double>(m_config.height),
                             .cellWidth = characters ? static_cast<double>(characters->cellWidth) : 0.0,
                             .cellHeight = characters ? static_cast<double>(characters->cellHeight) : 0.0,
                             .platform = m_config.platform,
                             .language = m_config.language,
                             .storage = storage.path(),
                             .gallery = storage.gallery(),
                             .activate = m_config.pauseOnFailure,
                             .characters = characters,
                         },
                         {
                             .started =
                                 [&out, characters](const WatchSession::Test& t) {
                                     printStarted(out, t.id);
                                     if (characters)
                                         characters->lastWords(std::format(
                                             "The program ended in the middle of {}: the report is lost.\n", t.id));
                                 },
                             .finished = [&out](const WatchSession::Test& t, bool passed, const std::string& message,
                                                int frames) { printFinished(out, t.id, passed, message, frames); },
                             // A new set of the host's singletons for every test, as headless, made as the test's Lua
                             // state is (after the last frame of the test before). The host's resources are a copy of
                             // the Engine's (copies share the mounts): a setUp reads what the first test mounted (the
                             // app's files, the tests', its own mounts), but what it mounts stays in the copy (mounting
                             // into the Engine's while the window's image loads read them on the background pool would
                             // race those reads). A mount the first test didn't make is reported once.
                             .next =
                                 [&] {
                                     if (!engine) return;
                                     Resources view = engine->resources();
                                     TestHost host{view, engine->types(), session.testId()};
                                     for (const auto& setUp : m_setUps)
                                         setUp(host);
                                     session.store(host.takeStored());
                                     if (warnedLateMount) return;
                                     const std::vector<std::string> kept = engine->resources().describe();
                                     for (const std::string& mount : view.describe()) {
                                         if (std::ranges::find(kept, mount) != kept.end()) continue;
                                         log::warn(
                                             "watch mode: setUp mounted {} for {}, which isn't applied: the tests "
                                             "share one window, which keeps the mounts the first test's setUp "
                                             "made (docs/ui-tests.md, \"Setting it up in an app\")",
                                             mount, session.testId());
                                         warnedLateMount = true;
                                         break;
                                     }
                                 },
                             // t:quit: the Engine's own end of the loop, once the frame the driver runs in is over.
                             .quit =
                                 [&] {
                                     if (engine) engine->post([engine] { engine->runQuitCallbacks(); });
                                 },
                             .late =
                                 [&out](const WatchSession::Test& t, const std::string& message) {
                                     out << message << '\n';
                                     out << std::format("[  FAILED  ] {} (script errors after it ended)", t.id)
                                         << std::endl;
                                 },
                             .drawn =
                                 [&] {
                                     if (screen && screen->wantsCapture())
                                         screen->captured(characterFrameWithoutOverlay(*characters));
                                 },
                         }};
    int windowError = 0;
    std::string thrown; // by the app's own C++ code, outside a script's call
    if (session.hasTest()) {
        // Listing the tests loaded the app headless; the window's first load starts as a new process's (the driver's
        // reloads clear them for the tests after, HostSettings::reload).
        freshDesignState();
        // The Engine as an app's host makes it, with the watch mode's driver for its entry script: the library's files
        // and the linked skins' (and the test library's, with the driver), the app's and the tests'. No hot reload:
        // the driver reloads.
        EngineConfig engineConfig;
        mountLibraryFiles(engineConfig.resources);
        mountTestingFiles(engineConfig.resources);
        mountPackages(engineConfig.resources, m_config.app);
        mountPackages(engineConfig.resources, m_config.tests);
        engineConfig.entry = std::string{watchEntry};
        engineConfig.backend = m_config.backend;
        engineConfig.window.title = "UI tests";
        engineConfig.hotReload = false;
        engineConfig.keepState = false; // each test starts from the app's initial state, not the last test's
        // native.injectLifecycle runs the app's part and the frames go on, as headless: a test renders frames
        // between an injected background and foreground (the window going to the background renders none).
        engineConfig.injectedLifecycleKeepsFrames = true;
        // Nor does the window have to show: minimized by someone meanwhile, the tests still need every frame (without
        // the app's, no element is on screen and no binding is read).
        engineConfig.window.drawMinimized = true;
        engineConfig.storageDir = storage.path();
        // As an app's host: IMLUI_RENDERER picks the renderer (what the app's root asks for otherwise).
        if (const std::string renderer = environment("IMLUI_RENDERER"); !renderer.empty()) {
            engineConfig.renderer = platform::parseGraphicsApi(renderer);
            if (!engineConfig.renderer) log::warn("IMLUI_RENDERER: unknown renderer '{}' (ignored)", renderer);
        }
        Engine window{std::move(engineConfig)};
        engine = &window;
        for (const auto& registrar : m_registrars)
            registrar(window.types());
        {
            TestHost host{window.resources(), window.types(), session.testId()};
            for (const auto& setUp : m_setUps)
                setUp(host);
            session.store(host.takeStored());
        }
        window.registerType<WatchOverlay>("UiTestOverlay");
        window.registerSingleton(std::string{expectedErrorsName}, std::make_shared<ExpectedErrors>());
        window.registerSingleton(std::string{sessionName}, session);
        if (screen) window.registerSingleton(std::string{snapshotsName}, screen);
        // The display paces the frames, unless it shows none (a locked session, a minimized window) or there is no
        // vsync (a software renderer): then this does, so a wait's time is over before its frames pass the limit.
        setMinFrameInterval(watchFrameInterval);
        try {
            windowError = window.run();
        } catch (const std::exception& e) {
            thrown = e.what();
            if (thrown.empty()) thrown = "an exception";
        } catch (...) {
            thrown = "not a std::exception";
        }
        engine = nullptr;
    }
    if (!thrown.empty()) out << "an exception ended the run: " << thrown << '\n';
    if (const WatchSession::Test* t = session.interrupted())
        out << std::format("[ STOPPED  ] {}", t->id) << std::endl;
    const std::vector<std::string>& failed = session.failed();
    printSummary(out, static_cast<std::size_t>(session.ran()), failed);
    if (session.notRun() > 0) {
        out << std::format("[==========] Stopped: {} UI test{} didn't run.", session.notRun(),
                           session.notRun() == 1 ? "" : "s")
            << std::endl;
        return 1;
    }
    if (!thrown.empty()) return 1;
    if (windowError != 0) {
        out << "the window didn't open (see the log)" << std::endl;
        return 1;
    }
    return failed.empty() ? 0 : 1;
}

} // namespace imlui::testing
