// The file dialogs, behind the Lua functions pickFile(), pickFiles(), pickSaveFile() and pickFolder():
//
//  * pickPath(request), pickPaths(request): a future of what the user chose, nullopt when they cancelled; it fails,
//    with a message, when the system couldn't show the dialog.
//  * One dialog at a time. A request while one is open settles at once as cancelled, and shows nothing: it is a second
//    press on the button that opened the first.
//
// Who shows it (Mode), decided as it opens:
//
//  * System: the backend's dialog (setBackend: the gui backend's part, imlui.features.filedialogs.backends.gui). Its
//    answer comes on any thread and is posted to the main thread. A future cancelled by the script, or one whose Lua
//    state a hot reload closed, doesn't close it (no platform can): the answer is dropped when it comes, and until then
//    the dialog counts as open. After shutdown() (the Engine's loop ended) nobody hears it.
//    Without a backend's dialogs and without the picker (the headless tests of a program for gui alone) there is no
//    window, and the future fails saying so.
//  * Picker: imlui's own, in a program with the tui backend's part (imlui.features.filedialogs.backends.tui) while no
//    system's dialogs are in use: shownDialog() is what the feature's Lua part draws, closeShown() the user's answer.
//    Nothing of it outlives its future: cancelled by the script, dropped by a new Lua state or by the app's end, it is
//    closed.
//  * Injected: shown nowhere, for UI tests (setInjected: native.injectFileDialogs): openRequest() is what the dialog
//    would show, answer() what the user does with it. A new Lua state drops it.
//
// Main thread only.
export module imlui.features.filedialogs.dialogs;

import std;

import imlui.diag.cache_registry;
import imlui.features.linked;
import imlui.log;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.types.future;

export namespace imlui::file_dialogs {

/// What a dialog asks for.
enum class Kind { OpenFile, OpenFiles, SaveFile, OpenFolder };

/// One entry of a dialog's file type list.
struct Filter {
    std::string name;                    ///< what the user reads ("Images")
    std::vector<std::string> extensions; ///< without the dot; "*" for every file
};

struct Request {
    Kind kind = Kind::OpenFile;
    std::vector<Filter> filters; ///< empty: every file. Not for OpenFolder
    std::string folder; ///< where it starts (UTF-8); empty, or no folder there: the system (or the picker) decides
    std::string name;   ///< SaveFile: the name suggested
    std::string title;  ///< empty: the system's (the picker's)
};

/// The paths chosen (UTF-8; content:// URIs on Android, copies in memory in a browser), none when the user cancelled;
/// or why there was no dialog.
using Result = std::expected<std::vector<std::string>, std::string>;

/// The system's dialogs. `done` is called once, on any thread, also inside show(), and never after abandon().
struct Backend {
    std::function<void(const Request& request, std::function<void(Result)> done)> show;
    std::function<void()> abandon;
};

/// Dialogs are the system's from now on (the app's backend has them), or no system's (nullopt, the start): the picker's
/// where it is linked. One that is open is abandoned and its future cancelled.
void setBackend(std::optional<Backend> backend);

/// Shows the dialog for `request`: the path chosen, nullopt for a cancel. Not for Kind::OpenFiles.
[[nodiscard]] Future<std::optional<std::string>> pickPath(const Request& request);
/// The same for every path chosen (Kind::OpenFiles).
[[nodiscard]] Future<std::optional<std::vector<std::string>>> pickPaths(const Request& request);
/// Whether a dialog is open.
[[nodiscard]] bool isOpen();

/// While on, a dialog is shown nowhere and stays open until answer() (UI tests). A dialog open when this changes is
/// abandoned and its future cancelled.
void setInjected(bool injected);
/// A new Lua state: setInjected(false), and the picker's dialog is closed, its future cancelled. A system's stays open.
void newLuaState();
/// The injected dialog that is open, nullptr when none is.
[[nodiscard]] const Request* openRequest();
/// Closes the injected dialog with `result`. False when none is open.
bool answer(Result result);

/// The dialog the picker has to show.
struct Shown {
    std::uint64_t number = 0; ///< its own, never used again
    const Request* request = nullptr;
};
/// The picker's dialog that is open, nullopt when none is.
[[nodiscard]] std::optional<Shown> shownDialog();
/// Closes the picker's dialog `number` with the user's answer. False when that one isn't open any more.
bool closeShown(std::uint64_t number, std::vector<std::string> paths);
/// The folder of the last files picked in the picker (for Kind::OpenFolder the folder itself), "" before the first.
[[nodiscard]] const std::string& lastFolder();

/// The app ends: a dialog still open is abandoned and its future cancelled. A later request works again.
void shutdown();
/// Back to the start: shutdown(), no system's dialogs, nothing injected, no last folder. For tests.
void reset();

} // namespace imlui::file_dialogs

module :private;

namespace imlui::file_dialogs {

namespace {

/// Who shows a dialog (see the module comment).
enum class Mode { System, Picker, Injected };

/// The dialog that is up.
struct Open {
    std::uint64_t number = 0;
    Mode mode = Mode::System;
    Request request;
    std::function<void(Result)> settle; ///< its future's
    std::shared_ptr<future_detail::Core> future;
};

struct Service {
    std::optional<Backend> backend; ///< the system's dialogs, where there are some
    bool injected = false;
    std::optional<Open> open;
    std::uint64_t lastNumber = 0;
    std::string lastFolder;
};

Service& service() {
    static Service s;
    return s;
}

const bool registered = diag::registerCache("fileDialogs.open", diag::Bound::cap(1), [](const diag::CacheContext&) {
    return diag::CacheSize{.entries = service().open ? 1u : 0u};
});

/// The dialog `number` closed. Another one, or none, is up when it was abandoned meanwhile.
void closed(std::uint64_t number, Result result) {
    Service& s = service();
    if (!s.open || s.open->number != number) return;
    const Open dialog = std::move(*s.open);
    s.open.reset(); // first: settling runs Lua, which may show the next one
    if (!result) log::warn("file dialog: {}", result.error());
    dialog.settle(std::move(result));
    requestFrame();
}

/// Forgets the dialog that is up, if one is.
void abandon() {
    Service& s = service();
    if (!s.open) return;
    if (s.open->mode == Mode::System && s.backend && s.backend->abandon) s.backend->abandon();
    const Open dialog = std::move(*s.open);
    s.open.reset();
    dialog.future->cancel();
    requestFrame();
}

/// Whether this program has the picker.
bool pickerLinked() { return linkedBackendPart("filedialogs", "tui") != nullptr; }

/// The folder `path` is in, "" for none (or bytes that are no path).
std::string folderOf(const std::string& path) {
    try {
        const std::filesystem::path file{std::u8string{path.begin(), path.end()}};
        const std::u8string folder = file.parent_path().u8string();
        return std::string{folder.begin(), folder.end()};
    } catch (const std::exception&) {
        return {};
    }
}

/// Puts up a dialog for `request`; none is open. Its answer goes to `settle`, which settles `future`.
void show(const Request& request, std::shared_ptr<future_detail::Core> future, std::function<void(Result)> settle) {
    Service& s = service();
    const std::uint64_t number = ++s.lastNumber;
    const Mode mode = s.injected ? Mode::Injected : !s.backend && pickerLinked() ? Mode::Picker : Mode::System;
    s.open = Open{.number = number, .mode = mode, .request = request, .settle = std::move(settle), .future = future};
    if (mode == Mode::System) {
        std::function<void(Result)> done = [number](Result result) {
            post([number, result = std::move(result)]() mutable { closed(number, std::move(result)); });
        };
        if (s.backend)
            s.backend->show(request, std::move(done));
        else
            done(std::unexpected{std::string{"there is no window to show it over"}});
    } else if (mode == Mode::Picker) {
        // Cancelled by the script: nothing is left on the screen. (Closed by the user it is forgotten already.)
        future->addHandler(
            [number] {
                if (Service& now = service(); now.open && now.open->number == number) now.open.reset();
                requestFrame();
            },
            false);
        requestFrame();
    }
}

/// Shows the dialog; its answer is given to a future of `T` by `convert`.
template <class T>
Future<T> pick(const Request& request, T (*convert)(std::vector<std::string>)) {
    auto state = std::make_shared<future_detail::State<T>>();
    if (isOpen()) {
        log::info("file dialog: another one is open, so this one counts as cancelled");
        state->resolve(T{});
    } else {
        show(request, state, [state, convert](Result result) {
            if (!result)
                state->fail("the file dialog couldn't be shown: " + result.error());
            else
                state->resolve(result->empty() ? T{} : convert(std::move(*result)));
        });
    }
    return future_detail::Access<T>::wrap(std::move(state));
}

} // namespace

void setBackend(std::optional<Backend> backend) {
    abandon();
    service().backend = std::move(backend);
}

Future<std::optional<std::string>> pickPath(const Request& request) {
    return pick<std::optional<std::string>>(
        request, [](std::vector<std::string> paths) { return std::optional{std::move(paths.front())}; });
}

Future<std::optional<std::vector<std::string>>> pickPaths(const Request& request) {
    return pick<std::optional<std::vector<std::string>>>(
        request, [](std::vector<std::string> paths) { return std::optional{std::move(paths)}; });
}

bool isOpen() { return service().open.has_value(); }

void setInjected(bool injected) {
    if (service().injected == injected) return;
    abandon();
    service().injected = injected;
}

void newLuaState() {
    setInjected(false);
    if (const Service& s = service(); s.open && s.open->mode == Mode::Picker) abandon();
}

const Request* openRequest() {
    const Service& s = service();
    return s.open && s.open->mode == Mode::Injected ? &s.open->request : nullptr;
}

bool answer(Result result) {
    if (!openRequest()) return false;
    closed(service().open->number, std::move(result));
    return true;
}

std::optional<Shown> shownDialog() {
    const Service& s = service();
    if (!s.open || s.open->mode != Mode::Picker) return std::nullopt;
    return Shown{.number = s.open->number, .request = &s.open->request};
}

bool closeShown(std::uint64_t number, std::vector<std::string> paths) {
    Service& s = service();
    if (!s.open || s.open->mode != Mode::Picker || s.open->number != number) return false;
    if (!paths.empty())
        s.lastFolder = s.open->request.kind == Kind::OpenFolder ? paths.front() : folderOf(paths.front());
    closed(number, std::move(paths));
    return true;
}

const std::string& lastFolder() { return service().lastFolder; }

void shutdown() { abandon(); }

void reset() {
    abandon();
    service().backend.reset();
    service().injected = false;
    service().lastFolder.clear();
}

} // namespace imlui::file_dialogs
