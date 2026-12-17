// The window remembered between runs (`ApplicationWindow { persist = true }`): its normal size (the size a restore
// returns to), whether it is maximized or fullscreen, and the zoom, in a file of imlui's own in the app's storage
// folder, a Lua table of literals (imlui.lua.literal). The Engine reads it when the script first loads, before the
// window shows, and saves it saveDelaySeconds after the window last changed (a main timer: no frame for it), at quit,
// and when the app goes to the background or is told it is terminating (a SaveHook). Only what changed since the file
// was read or written is written. Not the position: a monitor that is gone would leave the window off-screen.
// Main thread only.
export module imlui.app.window_memory;

import std;

import lua;
import imlui.log;
import imlui.lua.literal;
import imlui.runtime.main_timers;
import imlui.runtime.save_hooks;
import imlui.storage;
import imlui.theme.dpi;

export namespace imlui {

/// The window as it is remembered.
struct SavedWindow {
    int width = 0; ///< the normal size, dp at 100 % zoom (as the root's `width`/`height`); 0: none
    int height = 0;
    bool maximized = false;
    bool fullscreen = false;
    float zoom = 1.0f;

    bool operator==(const SavedWindow&) const = default;
};

/// The size a saved window opens at: (`w`, `h`) in dp when both are finite and > 0 and neither is past `limit`;
/// nullopt otherwise. The monitor's work area shrinks it further as the window opens.
[[nodiscard]] std::optional<std::pair<int, int>> savedWindowSize(double w, double h, double limit);

/// The window `text` (the file's) holds; nullopt, with `error` set, when it isn't a table of literals. A field that is
/// missing or of another type keeps its default, a size savedWindowSize refuses is none (0 x 0), and the zoom is
/// clamped to minZoom..maxZoom (1 when it isn't a finite number). `state` is used for the parse and left as it was.
[[nodiscard]] std::optional<SavedWindow> readSavedWindow(lua::State* state, std::string_view text, double limit,
                                                         std::string& error);

/// The file's text for `window`.
[[nodiscard]] std::string writeSavedWindow(const SavedWindow& window);

/// Reads, and saves when it changed, the window of an app with `persist` (see the module comment).
class WindowMemory {
public:
    /// The storage name of the file: imlui's, apart from the app's own names.
    static constexpr std::string_view file = "imlui-window.lua";
    /// A change is saved once the window has been left alone this long (a drag ended, a zoom settled).
    static constexpr double saveDelaySeconds = 1.0;

    /// `storage` gives the app's storage now (null: none), asked whenever it reads or saves.
    explicit WindowMemory(std::function<Storage*()> storage);
    ~WindowMemory();
    WindowMemory(const WindowMemory&) = delete;
    WindowMemory& operator=(const WindowMemory&) = delete;

    /// The window saved the last time: nullopt without storage or without a file; a file that can't be read or is
    /// malformed is logged. Sizes past `limit` are none (readSavedWindow). What it read is what a save compares with.
    [[nodiscard]] std::optional<SavedWindow> restore(lua::State* state, double limit);
    /// Saves from now on, or not (the root's `persist`, at every load). Off drops a save that was waiting.
    void setEnabled(bool enabled);
    [[nodiscard]] bool enabled() const { return m_enabled; }
    /// The window as a frame has it (not minimized). Saved saveDelaySeconds after the last change; the first one, when
    /// nothing was read, is what the file is compared with.
    void note(const SavedWindow& now);
    /// Writes the last window noted now, when it differs from the file's; a write that fails is logged (and tried
    /// again at the next save).
    void save();
    /// Forgets the run: what was read and noted, the waiting save, enabled.
    void reset();

private:
    void cancelTimer();

    std::function<Storage*()> m_storage;
    bool m_enabled = false;
    std::optional<SavedWindow> m_saved; ///< what the file holds, as read or last written
    std::optional<SavedWindow> m_noted; ///< the window as the last frame had it
    MainTimerId m_timer = 0;            ///< the waiting save (0: none)
    SaveHook m_saveHook;                ///< save() when the app goes to the background, while enabled
};

} // namespace imlui

module :private;

namespace imlui {

std::optional<std::pair<int, int>> savedWindowSize(double w, double h, double limit) {
    const auto fits = [&](double v) { return std::isfinite(v) && v >= 1.0 && v <= limit; };
    if (!fits(w) || !fits(h)) return std::nullopt;
    return std::pair{static_cast<int>(w), static_cast<int>(h)};
}

std::optional<SavedWindow> readSavedWindow(lua::State* state, std::string_view text, double limit,
                                           std::string& error) {
    const int top = lua::gettop(state);
    if (!luaui::pushLiteral(state, text, error)) return std::nullopt;
    if (lua::type(state, -1) != lua::Type::Table) {
        error = "not a table";
        lua::settop(state, top);
        return std::nullopt;
    }
    const auto number = [&](const char* key) -> std::optional<double> {
        std::optional<double> v;
        if (lua::getfield(state, -1, key) == lua::Type::Number) v = lua::tonumber(state, -1);
        lua::pop(state, 1);
        return v;
    };
    const auto boolean = [&](const char* key) {
        const bool v = lua::getfield(state, -1, key) == lua::Type::Boolean && lua::toboolean(state, -1);
        lua::pop(state, 1);
        return v;
    };
    SavedWindow window;
    if (const auto size = savedWindowSize(number("width").value_or(0.0), number("height").value_or(0.0), limit))
        std::tie(window.width, window.height) = *size;
    window.maximized = boolean("maximized");
    window.fullscreen = boolean("fullscreen");
    if (const std::optional<double> z = number("zoom"); z && std::isfinite(*z))
        window.zoom = std::clamp(static_cast<float>(*z), minZoom, maxZoom);
    lua::settop(state, top);
    return window;
}

std::string writeSavedWindow(const SavedWindow& window) {
    return std::format("{{ width = {}, height = {}, maximized = {}, fullscreen = {}, zoom = {} }}\n", window.width,
                       window.height, window.maximized, window.fullscreen, window.zoom);
}

WindowMemory::WindowMemory(std::function<Storage*()> storage) : m_storage{std::move(storage)} {}

WindowMemory::~WindowMemory() { cancelTimer(); }

std::optional<SavedWindow> WindowMemory::restore(lua::State* state, double limit) {
    Storage* storage = m_storage();
    if (!storage || !storage->hasApp()) return std::nullopt;
    std::string error;
    const std::optional<std::string> text = storage->read(file, &error);
    if (!text) {
        if (!error.empty()) log::warn("ApplicationWindow: can't read the saved window \"{}\": {}", file, error);
        return std::nullopt;
    }
    std::optional<SavedWindow> window = readSavedWindow(state, *text, limit, error);
    if (!window) log::warn("ApplicationWindow: the saved window \"{}\" is malformed ({}): not used", file, error);
    m_saved = window;
    return window;
}

void WindowMemory::setEnabled(bool enabled) {
    m_enabled = enabled;
    if (!enabled) {
        cancelTimer();
        m_saveHook = {};
    } else if (!m_saveHook.active()) {
        m_saveHook = SaveHook{[this] { save(); }};
    }
}

void WindowMemory::note(const SavedWindow& now) {
    if (!m_enabled || m_noted == now) return;
    m_noted = now;
    if (!m_saved) m_saved = now; // the window as it first showed: no change yet
    cancelTimer();
    if (now != m_saved) m_timer = addMainTimer(saveDelaySeconds, [this] {
        m_timer = 0;
        save();
    });
}

void WindowMemory::save() {
    cancelTimer();
    if (!m_enabled || !m_noted || m_noted == m_saved) return;
    Storage* storage = m_storage();
    if (!storage || !storage->hasApp()) return;
    if (const std::string error = storage->write(file, writeSavedWindow(*m_noted)); !error.empty()) {
        log::warn("ApplicationWindow: can't save the window in \"{}\": {}", file, error);
        return;
    }
    m_saved = m_noted;
}

void WindowMemory::reset() {
    setEnabled(false);
    m_saved.reset();
    m_noted.reset();
}

void WindowMemory::cancelTimer() {
    if (m_timer != 0) removeMainTimer(std::exchange(m_timer, 0));
}

} // namespace imlui
