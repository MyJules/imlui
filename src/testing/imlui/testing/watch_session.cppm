// WatchSession: a run of UI tests in a window or the terminal (`--watch`), as its driver (imlui:/uitest/watch.lua) sees
// it: the singleton `__uitest_watch` the watch mode registers on the Engine (imlui.testing.ui_tests). It knows which
// test runs now and with what options, reports each test as the headless runner does (through the callbacks it was given),
// gives the driver the script errors and the hotkeys, and holds the real input off while a test runs
// (imlui.testing.watch_input). Part of imlui_testing: never in a shipped app.
//
// The driver runs once per test, in a new Lua state (a reload): begin() at its start, finish() when the test is over,
// then advance() to the next test (true: reload) or the end (false: quit).
export module imlui.testing.watch_session;

import std;

import imgui;
import imlui.input.drop_input;
import imlui.input.pointer_input;
import imlui.lua.errors;
import imlui.platform.clipboard;
import imlui.platform.window;
import imlui.runtime.clock;
import imlui.runtime.touch_scroll;
import imlui.storage;
import imlui.testing.expected_errors;
import imlui.testing.test_platform;
import imlui.testing.watch_input;
import imlui.types.script_object;
import imlui.types.type_builder;

export namespace imlui::testing {

/// Files of ui.storage a test starts with, by name (TestHost::store).
using StoredFiles = std::vector<std::pair<std::string, std::string>>;
/// Writes them into `folder`, the test's ui.storage. Returns what couldn't be written, "" for nothing.
std::string writeStored(const std::filesystem::path& folder, const StoredFiles& files);

class WatchSession final : public ScriptObject {
public:
    struct Test {
        std::string file;      ///< the test file's resource name (test:/a_test.lua)
        std::string id;        ///< `<file>::<name>`, or the file alone when it didn't load
        std::string name;      ///< the test's name; empty when the file didn't load
        std::string loadError; ///< why the file didn't load: reported without running
    };
    struct Options {
        std::string entry;                 ///< the app's entry script
        double slowMs = 300.0;             ///< how long each action is held before it runs
        double maxWaitMs = 2000.0;         ///< the longest a t:wait sleeps: the rest of a longer one is skipped
        bool step = false;                 ///< each action waits for the Next hotkey
        bool pause = true;                 ///< a failure is shown until the user continues
        int maxFrames = 100000;            ///< a test that renders more frames fails
        double width = 1280.0;             ///< the window's size (dp)
        double height = 800.0;
        double cellWidth = 0.0;            ///< a character's size (dp) in a terminal; 0: the window has pixels
        double cellHeight = 0.0;
        std::string platform;              ///< ui.platform for the app (--platform); empty: the build's own
        std::string language;              ///< the app's language (--language); empty: English
        std::filesystem::path storage;     ///< ui.storage's folder, emptied before each test
        std::filesystem::path gallery;     ///< what goes there in place of the user's gallery, removed before each test
        bool activate = true;              ///< the window takes the focus when it shows
        /// The terminal the run is in; null: a window.
        const platform::CharacterScreen* characters = nullptr;
    };
    struct Callbacks {
        std::function<void(const Test&)> started;
        std::function<void(const Test&, bool passed, const std::string& message, int frames)> finished;
        /// The next test's setUp, as its Lua state is made (scriptReloading(), after advance() moved on to it): after
        /// the last frame of the test before, so that test's state never sees the singletons it replaces.
        std::function<void()> next;
        /// The test asked the app to quit (t:quit): its end, as the Engine runs it, before the next frame. The window
        /// and the state stay.
        std::function<void()> quit;
        /// The test that ended (finish()) failed after all: script errors were reported after its verdict.
        std::function<void(const Test&, const std::string& message)> late;
        /// In the terminal, a frame was drawn: ImGui::GetDrawData() holds it.
        std::function<void()> drawn;
    };

    WatchSession(std::vector<Test> tests, Options options, Callbacks callbacks);
    ~WatchSession() override;
    WatchSession(const WatchSession&) = delete;
    WatchSession& operator=(const WatchSession&) = delete;
    WatchSession(WatchSession&&) = delete;
    WatchSession& operator=(WatchSession&&) = delete;

    static void declare(TypeBuilder<WatchSession>& type);

    // What the driver reads (read-only properties).
    [[nodiscard]] std::string testId() const;
    [[nodiscard]] std::string testFile() const;
    [[nodiscard]] std::string testName() const;
    [[nodiscard]] int index() const;  ///< 1-based, of count()
    [[nodiscard]] int count() const;
    [[nodiscard]] std::string entry() const { return m_options.entry; }
    [[nodiscard]] double slow() const { return m_options.slowMs; }
    [[nodiscard]] double maxWait() const { return m_options.maxWaitMs; }
    [[nodiscard]] bool step() const { return m_options.step; }
    [[nodiscard]] bool pause() const { return m_options.pause; }
    [[nodiscard]] int maxFrames() const { return m_options.maxFrames; }
    [[nodiscard]] double width() const { return m_options.width; }
    [[nodiscard]] double height() const { return m_options.height; }
    [[nodiscard]] double cellWidth() const { return m_options.cellWidth; }
    [[nodiscard]] double cellHeight() const { return m_options.cellHeight; }
    /// How much of the app the terminal shows (dp): less than all of it after resizeTerminal(). 0: all.
    [[nodiscard]] double shownWidth() const { return static_cast<double>(m_watch.shownWidth); }
    [[nodiscard]] double shownHeight() const { return static_cast<double>(m_watch.shownHeight); }
    [[nodiscard]] std::string platform() const { return m_options.platform; }
    [[nodiscard]] std::string language() const { return m_options.language; }
    [[nodiscard]] std::string gallery() const {
        const std::u8string folder = m_options.gallery.u8string();
        return {folder.begin(), folder.end()};
    }

    // What the driver calls (methods).
    /// The current test starts: reported, the storage folder emptied, ImGui's focus and active item cleared (the
    /// window, and with it the ImGui context, stays from test to test), the real input held off.
    void begin();
    /// What the current test's ui.storage holds when its app loads (its setUp's TestHost::store): begin() writes
    /// them into the emptied folder.
    void store(StoredFiles files) { m_stored = std::move(files); }
    /// The current test ended after `frames` frames: reported.
    void finish(bool passed, std::string message, int frames);
    /// Moves to the next test to run, reporting those that can't (a file that didn't load) on the way. False when
    /// there is none: the run is over.
    bool advance();
    /// The script errors reported so far, as the headless runner reports them ("script error:\n..."); "" for none.
    [[nodiscard]] std::string errors() const;
    /// The test that just ended (finish()) fails after all, with `message`: script errors reported after its verdict,
    /// on the frames it stayed on screen. Its id is in failed() once, however often this is called.
    void lateFailure(std::string message);
    /// A new Lua state for the next test is being made (the driver's reload): its setUp runs now (Callbacks::next).
    void scriptReloading() override;
    /// The hotkey not taken yet: "next", "stop", or "".
    std::string takeHotkey();
    /// "block": no real input reaches the app (a test runs); "pass": the mouse does (a failure is shown).
    void setInputMode(std::string mode);
    /// Keeps the OS pointer at the test's pointer (window pixels) while the window has the focus.
    void placeCursor(double x, double y);
    void releaseCursor();
    /// In the terminal, whose size a program can't change: lays the app out at that size (dp) until the next test.
    /// False in a window.
    bool resizeTerminal(double width, double height);
    /// The app quits, as far as its script can tell (t:quit, Callbacks::quit): done by the next frame.
    void quit();
    /// The user stopped the run (Escape).
    void stop();
    /// Moves the app clock `seconds` forward at once (imlui::advanceClock): the rest of a t:wait longer than
    /// maxWait, skipped. ui.time(), the pinned wall clock, the timers and frame requests see the time passed.
    void skipAhead(double seconds);

    // What the runner reads when the Engine is done.
    /// Whether a test is current (false when every test was reported before any could run).
    [[nodiscard]] bool hasTest() const;
    /// The tests reported, and how many of them failed.
    [[nodiscard]] int ran() const { return m_ran; }
    [[nodiscard]] const std::vector<std::string>& failed() const { return m_failed; }
    /// The tests that didn't run, the one stopped in the middle included (the window was closed, or Escape).
    [[nodiscard]] int notRun() const;
    /// The test that was running when the run was stopped, or nullptr.
    [[nodiscard]] const Test* interrupted() const;

private:
    /// From m_current on, reports the tests that can't run, up to the first that can (m_current) or the end.
    void skipUnrunnable();

    std::vector<Test> m_tests;
    Options m_options;
    Callbacks m_callbacks;
    std::size_t m_current = 0;
    bool m_running = false; ///< begin() was called for m_current, finish() not yet
    bool m_setUpPending = false; ///< advance() moved on: the next state's scriptReloading() runs its setUp
    bool m_inputInstalled = false;
    platform::CharacterWatch m_watch; ///< in the terminal
    int m_ran = 0;
    std::vector<std::string> m_failed;
    StoredFiles m_stored;
};

} // namespace imlui::testing

module :private;

namespace imlui::testing {

std::string writeStored(const std::filesystem::path& folder, const StoredFiles& files) {
    for (const auto& [name, contents] : files) {
        if (const std::string problem = Storage::nameProblem(name); !problem.empty())
            return std::format("setUp: TestHost::store: {}", problem);
        const std::filesystem::path file = folder / std::filesystem::path{std::u8string{name.begin(), name.end()}};
        std::ofstream out{file, std::ios::binary | std::ios::trunc};
        out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        out.close();
        if (!out) return std::format("setUp: TestHost::store: can't write \"{}\" into the test's storage", name);
    }
    return {};
}

WatchSession::WatchSession(std::vector<Test> tests, Options options, Callbacks callbacks)
    : m_tests{std::move(tests)}, m_options{std::move(options)}, m_callbacks{std::move(callbacks)} {
    platform::neverUseSystemClipboard(); // from before the window opens: what a test copies isn't the user's
    skipUnrunnable();
}

WatchSession::~WatchSession() {
    if (!m_inputInstalled) return;
    if (m_options.characters) m_options.characters->watch(nullptr);
    uninstallWatchInput();
}

void WatchSession::declare(TypeBuilder<WatchSession>& type) {
    type.doc("The UI tests' watch mode, for its driver (imlui:/uitest/watch.lua).")
        .property("testId", &WatchSession::testId)
        .property("testFile", &WatchSession::testFile)
        .property("testName", &WatchSession::testName)
        .property("index", &WatchSession::index)
        .property("count", &WatchSession::count)
        .property("entry", &WatchSession::entry)
        .property("slow", &WatchSession::slow)
        .property("maxWait", &WatchSession::maxWait)
        .property("step", &WatchSession::step)
        .property("pause", &WatchSession::pause)
        .property("maxFrames", &WatchSession::maxFrames)
        .property("width", &WatchSession::width)
        .property("height", &WatchSession::height)
        .property("cellWidth", &WatchSession::cellWidth)
        .property("cellHeight", &WatchSession::cellHeight)
        .property("shownWidth", &WatchSession::shownWidth)
        .property("shownHeight", &WatchSession::shownHeight)
        .property("platform", &WatchSession::platform)
        .property("language", &WatchSession::language)
        .property("gallery", &WatchSession::gallery)
        .method("begin", &WatchSession::begin)
        .method("finish", &WatchSession::finish, {"passed", "message", "frames"})
        .method("advance", &WatchSession::advance)
        .method("errors", &WatchSession::errors)
        .method("lateFailure", &WatchSession::lateFailure, {"message"})
        .method("takeHotkey", &WatchSession::takeHotkey)
        .method("setInputMode", &WatchSession::setInputMode, {"mode"})
        .method("placeCursor", &WatchSession::placeCursor, {"x", "y"})
        .method("releaseCursor", &WatchSession::releaseCursor)
        .method("resizeTerminal", &WatchSession::resizeTerminal, {"width", "height"})
        .method("quit", &WatchSession::quit)
        .method("stop", &WatchSession::stop)
        .method("skipAhead", &WatchSession::skipAhead, {"seconds"});
}

std::string WatchSession::testId() const { return hasTest() ? m_tests[m_current].id : std::string{}; }
std::string WatchSession::testFile() const { return hasTest() ? m_tests[m_current].file : std::string{}; }
std::string WatchSession::testName() const { return hasTest() ? m_tests[m_current].name : std::string{}; }
int WatchSession::index() const { return static_cast<int>(m_current) + 1; }
int WatchSession::count() const { return static_cast<int>(m_tests.size()); }
bool WatchSession::hasTest() const { return m_current < m_tests.size(); }

void WatchSession::skipUnrunnable() {
    while (hasTest() && !m_tests[m_current].loadError.empty()) {
        const Test& t = m_tests[m_current];
        if (m_callbacks.started) m_callbacks.started(t);
        if (m_callbacks.finished) m_callbacks.finished(t, false, t.loadError, 0);
        ++m_ran;
        m_failed.push_back(t.id);
        ++m_current;
    }
}

void WatchSession::begin() {
    if (!hasTest()) return;
    if (!m_running && m_callbacks.started) m_callbacks.started(m_tests[m_current]);
    m_running = true;
    resetExpectedErrors();
    // A fresh ui.storage folder, as the headless runner gives each test.
    std::error_code ec;
    std::filesystem::remove_all(m_options.gallery, ec);
    if (!m_options.storage.empty())
        for (const auto& entry : std::filesystem::directory_iterator{m_options.storage, ec})
            std::filesystem::remove_all(entry.path(), ec);
    if (const std::string problem = writeStored(m_options.storage, std::exchange(m_stored, {})); !problem.empty())
        luaui::reportError(problem);
    // The ImGui context outlives the reload: what the last test left focused or held goes. Between frames (a load).
    if (ImGui::GetCurrentContext() != nullptr) {
        ImGui::ClearActiveID();
        ImGui::FocusWindow(nullptr);
        ImGuiIO& io = ImGui::GetIO();
        io.ClearEventsQueue(); // a person's click on a failure's app may still wait there
        io.ClearInputKeys();
        io.ClearInputMouse();
        useTestPlatform(); // each test: the window's own opens the browser
    }
    // So do its fingers, its pen, its touch gesture and what it had dragged over the window, as headless. (An injected
    // keyboard goes with the Lua state; the platform's is the window's own.)
    pointer::reset();
    touch::reset();
    drop::reset();
    if (!m_inputInstalled) {
        if (m_options.characters) {
            installWatchInput(m_watch);
            m_watch.drawn = m_callbacks.drawn;
            m_options.characters->watch(&m_watch);
        } else {
            installWatchInput(m_options.activate);
        }
        m_inputInstalled = true;
    }
    m_watch.width = m_watch.height = 0;
    setWatchInputMode(WatchInputMode::Block);
}

void WatchSession::finish(bool passed, std::string message, int frames) {
    if (!hasTest() || !m_running) return;
    m_running = false;
    const Test& t = m_tests[m_current];
    ++m_ran;
    if (!passed) m_failed.push_back(t.id);
    if (m_callbacks.finished) m_callbacks.finished(t, passed, message, frames);
    luaui::clearErrors(); // in the verdict when they made it: what is reported from now on came after it
}

void WatchSession::lateFailure(std::string message) {
    if (!hasTest() || m_running) return;
    const Test& t = m_tests[m_current];
    if (std::ranges::find(m_failed, t.id) == m_failed.end()) m_failed.push_back(t.id);
    if (m_callbacks.late) m_callbacks.late(t, message);
    luaui::clearErrors();
}

void WatchSession::scriptReloading() {
    if (!m_setUpPending) return;
    m_setUpPending = false;
    if (m_callbacks.next) m_callbacks.next();
}

bool WatchSession::advance() {
    if (!hasTest()) return false;
    if (m_running) finish(false, "the test was left unfinished", 0);
    ++m_current;
    skipUnrunnable();
    if (!hasTest()) return false;
    m_setUpPending = true; // when the driver's reload makes the next test's state (scriptReloading)
    return true;
}

std::string WatchSession::errors() const {
    const std::vector<std::string>& errors = unexpectedErrors(); // less those the test expects (t:expectError)
    if (errors.empty()) return {};
    std::string out = "script error:";
    for (const std::string& e : errors)
        out += "\n" + e;
    return out;
}

std::string WatchSession::takeHotkey() {
    const std::optional<WatchHotkey> key = takeWatchHotkey();
    if (!key) return {};
    return *key == WatchHotkey::Stop ? "stop" : "next";
}

void WatchSession::setInputMode(std::string mode) {
    if (!m_inputInstalled) return;
    if (mode == "block")
        setWatchInputMode(WatchInputMode::Block);
    else if (mode == "pass")
        setWatchInputMode(WatchInputMode::Pass);
    else
        throw std::invalid_argument{"setInputMode: \"block\" or \"pass\", got \"" + mode + "\""};
}

void WatchSession::placeCursor(double x, double y) {
    if (m_inputInstalled) placeWatchCursor(static_cast<float>(x), static_cast<float>(y));
}

void WatchSession::releaseCursor() {
    if (m_inputInstalled) releaseWatchCursor();
}

bool WatchSession::resizeTerminal(double width, double height) {
    if (!m_options.characters) return false;
    m_watch.width = static_cast<int>(width);
    m_watch.height = static_cast<int>(height);
    return true;
}

void WatchSession::quit() {
    if (m_callbacks.quit) m_callbacks.quit();
}

void WatchSession::stop() { releaseCursor(); }

void WatchSession::skipAhead(double seconds) { advanceClock(seconds); }

int WatchSession::notRun() const { return static_cast<int>(m_tests.size()) - m_ran; }

const WatchSession::Test* WatchSession::interrupted() const { return hasTest() && m_running ? &m_tests[m_current] : nullptr; }

} // namespace imlui::testing
