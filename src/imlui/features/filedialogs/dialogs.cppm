// The system's file dialogs, behind the Lua functions pickFile(), pickFiles(), pickSaveFile() and pickFolder():
//
//  * pickPath(request), pickPaths(request): a future of what the user chose, nullopt when they cancelled; it fails,
//    with a message, when the system couldn't show the dialog.
//  * One dialog at a time. A request while one is open settles at once as cancelled, and shows nothing: it is a second
//    press on the button that opened the first. A future cancelled by the script, or one whose Lua state a hot reload
//    closed, doesn't close its dialog (no platform can): the answer is dropped when it comes, and until then the dialog
//    counts as open.
//  * The answer comes on any thread (imlui.features.filedialogs.platform) and is posted to the main thread. After
//    shutdown() (the Engine's loop ended) nobody hears it.
//
// Tests replace the backend (setBackend), and UI tests inject one that shows nothing (setInjected:
// native.injectFileDialogs): openRequest() is what the dialog would show, answer() what the user does with it. A new
// Lua state drops it. Main thread only.
export module imlui.features.filedialogs.dialogs;

import std;

import imlui.diag.cache_registry;
import imlui.log;
import imlui.features.filedialogs.platform;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.types.future;

export namespace imlui::file_dialogs {

using Kind = platform::FileDialogKind;
using Filter = platform::FileDialogFilter;
using Request = platform::FileDialogRequest;
using Result = platform::FileDialogResult;

/// What the OS side does: imlui.features.filedialogs.platform's functions. `done` is called once, on any thread, also
/// inside show(), and never after abandon().
struct Backend {
    std::function<void(const Request& request, std::function<void(Result)> done)> show;
    std::function<void()> abandon;
};

/// Replaces the backend (nullopt: the OS's again). A dialog open in the old one is abandoned and its future cancelled.
/// For tests.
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
/// setInjected(false) (a new Lua state).
void clearInjected();
/// The injected dialog that is open, nullptr when none is.
[[nodiscard]] const Request* openRequest();
/// Closes the injected dialog with `result`. False when none is open.
bool answer(Result result);

/// The app ends: a dialog still open is abandoned and its future cancelled. A later request works again.
void shutdown();
/// Back to the start: shutdown(), the OS's backend, nothing injected. For tests.
void reset();

} // namespace imlui::file_dialogs

module :private;

namespace imlui::file_dialogs {

namespace {

/// The dialog that is up.
struct Open {
    std::uint64_t number = 0;
    Request request;
    std::function<void(Result)> settle; ///< its future's
    std::function<void()> cancel;
};

struct Service {
    std::optional<Backend> backend; ///< nullopt: the platform's
    bool injected = false;
    std::optional<Open> open;
    std::uint64_t lastNumber = 0;
};

Service& service() {
    static Service s;
    return s;
}

const bool registered = diag::registerCache(
    "fileDialogs.open", diag::Bound::cap(1),
    [](const diag::CacheContext&) { return diag::CacheSize{.entries = service().open ? 1u : 0u}; });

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
    if (!s.injected) {
        if (!s.backend)
            platform::abandonFileDialogs();
        else if (s.backend->abandon)
            s.backend->abandon();
    }
    const Open dialog = std::move(*s.open);
    s.open.reset();
    dialog.cancel();
}

/// Shows the dialog; its answer is given to a future of `T` by `convert`.
template <class T>
Future<T> pick(const Request& request, T (*convert)(std::vector<std::string>)) {
    auto state = std::make_shared<future_detail::State<T>>();
    Service& s = service();
    if (s.open) {
        log::info("file dialog: another one is open, so this one counts as cancelled");
        state->resolve(T{});
        return future_detail::Access<T>::wrap(std::move(state));
    }
    const std::uint64_t number = ++s.lastNumber;
    s.open = Open{
        .number = number,
        .request = request,
        .settle =
            [state, convert](Result result) {
                if (!result)
                    state->fail("the file dialog couldn't be shown: " + result.error());
                else
                    state->resolve(result->empty() ? T{} : convert(std::move(*result)));
            },
        .cancel = [state] { state->cancel(); },
    };
    if (!s.injected) {
        std::function<void(Result)> done = [number](Result result) {
            post([number, result = std::move(result)]() mutable { closed(number, std::move(result)); });
        };
        if (s.backend)
            s.backend->show(request, std::move(done));
        else
            platform::showFileDialog(request, std::move(done));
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

void clearInjected() { setInjected(false); }

const Request* openRequest() {
    const Service& s = service();
    return s.injected && s.open ? &s.open->request : nullptr;
}

bool answer(Result result) {
    const Service& s = service();
    if (!s.injected || !s.open) return false;
    closed(s.open->number, std::move(result));
    return true;
}

void shutdown() { abandon(); }

void reset() {
    abandon();
    service().backend.reset();
    service().injected = false;
}

} // namespace imlui::file_dialogs
