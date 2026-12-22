// The file dialogs' part for the tui backend (imlui_feature_backend): the picker imlui draws itself, where there is no
// system's dialog. Linked only into a program that has the terminal too; the dialogs are the picker's while it is
// linked and no system's dialogs are in use (imlui.features.filedialogs.dialogs). Here is what the feature's Lua part,
// which draws it, needs: eight more functions in `imlui.native` (luaFunctions()), over the dialog that is open and the
// disk (imlui.features.filedialogs.backends.tui.folders).
//
// Nothing here asks a drive on the main thread: one that is gone (a network share, a dead NFS mount) would hold the
// whole UI for the network's timeout, or for ever. What looks at the disk (startFolder, listFolder, resolvePath) runs on
// the picker's own threads (pickerDiskCalls(), imlui.features.filedialogs.backends.tui.disk_calls), never the background
// runner's, and answers with a future; the picker shows "Reading..." meanwhile and drops an answer it no longer wants
// (it cancels the future). A call the OS can't end fails after a few seconds ("The drive isn't answering") and its
// thread is left in it, holding nothing but its own copies of the strings and its promise, whose answer then finds
// nobody; until it returns, calls on its drive fail at once. folderPlaces and parentFolder ask no drive.
export module imlui.features.filedialogs.backends.tui;

import std;

import lua;
import imlui.features.filedialogs.backends.tui.disk_calls;
import imlui.features.filedialogs.backends.tui.folders;
import imlui.features.filedialogs.dialogs;
import imlui.features.filedialogs.lua_functions;
import imlui.features.linked;
import imlui.platform.leak_report;
import imlui.runtime.background;
import imlui.types.future;
import imlui.types.lua_convert;

export namespace imlui::filedialogs::backends::tui {

/// shownFileDialog() -> { number, kind, filters, folder?, name?, title? } | nil: the dialog the picker has to show
/// (where no system's dialogs are in use), as openFileDialog()'s; `number` is new for each.
int shownFileDialog(lua::State* state);
/// shownFileDialogNumber() -> number | nil: shownFileDialog()'s `number` alone, without building its table: what the
/// picker's tick asks every frame, to fetch the dialog only when another one is up.
int shownFileDialogNumber(lua::State* state);
/// closeFileDialog(number, answer) -> bool: the user's answer in the picker: a path, a list of them, nil for a cancel.
/// False when dialog `number` isn't open any more.
int closeFileDialog(lua::State* state);
/// startFolder(folder?) -> future of a path, looked for in the background: where the picker opens: `folder` when it is
/// one, the last pick's, the working directory, or the home folder.
int startFolder(lua::State* state);
/// listFolder(path) -> future of { path, parent?, entries = { { name, folder, hidden, size? }, ... } }, read in the
/// background; it fails with a message for the user. Cancelling it ends the reading.
int listFolder(lua::State* state);
/// folderPlaces() -> { { name, path }, ... }: the home folder, then the drives, or "/".
int folderPlaces(lua::State* state);
/// resolvePath(folder?, typed) -> future of { path, kind? }, looked at in the background: what a typed path means in
/// `folder` (nil: in startFolder()'s); kind is "file", "folder" or nil for nothing there. It fails with a message for
/// the user when `typed` can't be a path.
int resolvePath(lua::State* state);
/// parentFolder(path) -> path | nil: the folder around `path`, from its text alone; nil above a root or a network share.
int parentFolder(lua::State* state);

/// The functions above, by their names in `imlui.native`.
[[nodiscard]] std::span<const FeatureFunction> luaFunctions();

/// The threads startFolder, listFolder and resolvePath ask the disk on; made at the first call, shut down by every
/// shutdownBackground(). Never destroyed.
[[nodiscard]] DiskCalls& pickerDiskCalls();

/// Tests: `hook` runs on the thread of each of startFolder's, listFolder's and resolvePath's calls before it asks the
/// drive, with the path it is about (the folder wanted, the folder, the path typed); an empty one: none. Thread-safe.
void setDiskCallHook(std::function<void(std::string_view path)> hook);

/// The part in a program's generated list (linkedBackendParts()). Nothing to switch: gui's part takes the dialogs while
/// the app is shown in a window.
inline constexpr FeatureBackendPart linkedPart{.feature = "filedialogs", .backend = "tui", .functions = &luaFunctions};

} // namespace imlui::filedialogs::backends::tui

module :private;

namespace imlui {

/// The value of listFolder()'s future.
template <>
struct LuaConvert<filedialogs::FolderListing> {
    static void push(lua::State* state, const filedialogs::FolderListing& listing) {
        lua::createtable(state, 0, 3);
        lua::pushstring(state, listing.path);
        lua::setfield(state, -2, "path");
        if (listing.parent) {
            lua::pushstring(state, *listing.parent);
            lua::setfield(state, -2, "parent");
        }
        lua::createtable(state, static_cast<int>(listing.entries.size()), 0);
        for (lua::Integer i = 1; const filedialogs::FolderEntry& entry : listing.entries) {
            lua::createtable(state, 0, entry.size ? 4 : 3);
            lua::pushstring(state, entry.name);
            lua::setfield(state, -2, "name");
            lua::pushboolean(state, entry.folder);
            lua::setfield(state, -2, "folder");
            lua::pushboolean(state, entry.hidden);
            lua::setfield(state, -2, "hidden");
            if (entry.size) {
                lua::pushinteger(state, static_cast<lua::Integer>(*entry.size));
                lua::setfield(state, -2, "size");
            }
            lua::rawseti(state, -2, i++);
        }
        lua::setfield(state, -2, "entries");
    }
};

/// The value of resolvePath()'s future.
template <>
struct LuaConvert<filedialogs::ResolvedPath> {
    static void push(lua::State* state, const filedialogs::ResolvedPath& at) {
        using Kind = filedialogs::ResolvedPath::Kind;
        lua::createtable(state, 0, 2);
        lua::pushstring(state, at.path);
        lua::setfield(state, -2, "path");
        if (at.kind != Kind::Nothing) {
            lua::pushstring(state, at.kind == Kind::Folder ? "folder" : "file");
            lua::setfield(state, -2, "kind");
        }
    }
};

} // namespace imlui

namespace imlui::filedialogs::backends::tui {

namespace {

/// The string at `idx`; a Lua error for anything else.
std::string_view stringArgument(lua::State* state, int idx, std::string_view function) {
    if (lua::type(state, idx) != lua::Type::String)
        lua::error(state, std::format("{}: a string expected, got {}", function, lua::typeName(state, idx)));
    return lua::tostring(state, idx);
}

/// setDiskCallHook()'s. Never destroyed: a thread left in a stuck call may still look at it as the process exits.
struct PickerDiskHook {
    std::mutex mutex;
    std::function<void(std::string_view)> hook;
};

PickerDiskHook& pickerDiskHook() {
    static PickerDiskHook* const instance =
        platform::newUntilExit<PickerDiskHook>([](PickerDiskHook& h) { h.hook = nullptr; });
    return *instance;
}

void runDiskCallHook(std::string_view path) {
    std::function<void(std::string_view)> hook;
    {
        PickerDiskHook& h = pickerDiskHook();
        const std::scoped_lock lock{h.mutex};
        hook = h.hook;
    }
    if (hook) hook(path);
}

/// A call's failure: its future's.
template <class T>
DiskCalls::Failed rejecting(const Promise<T>& promise) {
    return [promise](std::string message) { promise.reject(std::move(message)); };
}

} // namespace

DiskCalls& pickerDiskCalls() {
    // Never deleted (a thread left in a stuck call holds its own state, not this). Nothing to release before the exit
    // leak report: shutdownBackground() ended its threads, and without it they are reported as the runner's are.
    static DiskCalls* const instance = [] {
        DiskCalls* const made = platform::newUntilExit<DiskCalls>([](DiskCalls&) {});
        addBackgroundShutdown([made](std::chrono::steady_clock::time_point deadline) { made->shutdown(deadline); });
        return made;
    }();
    return *instance;
}

void setDiskCallHook(std::function<void(std::string_view path)> hook) {
    PickerDiskHook& h = pickerDiskHook();
    const std::scoped_lock lock{h.mutex};
    h.hook = std::move(hook);
}

int shownFileDialog(lua::State* state) {
    const std::optional<file_dialogs::Shown> shown = file_dialogs::shownDialog();
    if (!shown) {
        lua::pushnil(state);
        return 1;
    }
    pushRequest(state, *shown->request);
    lua::pushinteger(state, static_cast<lua::Integer>(shown->number));
    lua::setfield(state, -2, "number");
    return 1;
}

int shownFileDialogNumber(lua::State* state) {
    if (const std::optional<file_dialogs::Shown> shown = file_dialogs::shownDialog())
        lua::pushinteger(state, static_cast<lua::Integer>(shown->number));
    else
        lua::pushnil(state);
    return 1;
}

int closeFileDialog(lua::State* state) {
    if (lua::type(state, 1) != lua::Type::Number) lua::error(state, "closeFileDialog: the dialog's number expected");
    const auto number = static_cast<std::uint64_t>(lua::tointeger(state, 1));
    lua::pushboolean(state, file_dialogs::closeShown(number, answeredPaths(state, 2, "closeFileDialog")));
    return 1;
}

int startFolder(lua::State* state) {
    std::string wanted{lua::isnoneornil(state, 1) ? std::string_view{} : stringArgument(state, 1, "startFolder")};
    auto [promise, future] = makePromise<std::string>();
    // The last folder is the service's, read here: the worker has copies of all it uses. No path to refuse it for: it
    // looks at several, and passes over those on a drive that isn't answering.
    pickerDiskCalls().run(
        {},
        [promise, wanted = std::move(wanted), last = file_dialogs::lastFolder()](const std::stop_token&,
                                                                                 const MayAsk& mayAsk) {
            if (promise.stopToken().stop_requested()) return; // cancelled before it began
            runDiskCallHook(wanted);
            promise.resolve(filedialogs::startFolder(wanted, last, mayAsk));
        },
        rejecting(promise));
    LuaConvert<Future<std::string>>::push(state, future);
    return 1;
}

int listFolder(lua::State* state) {
    auto [promise, future] = makePromise<FolderListing>();
    std::string path{stringArgument(state, 1, "listFolder")};
    const std::string about = path;
    pickerDiskCalls().run(
        about,
        [promise, path = std::move(path)](const std::stop_token& ending, const MayAsk& mayAsk) {
            if (promise.stopToken().stop_requested()) return; // cancelled before it began
            runDiskCallHook(path);
            // Two reasons to stop, the app's end and the script's cancel, and one token for the work.
            std::stop_source stop;
            const auto end = [&stop] { stop.request_stop(); };
            const std::stop_callback ended{ending, end};
            const std::stop_callback cancelled{promise.stopToken(), end};
            std::expected<FolderListing, std::string> listing = filedialogs::listFolder(path, stop.get_token(), mayAsk);
            if (listing)
                promise.resolve(*std::move(listing));
            else
                promise.reject(std::move(listing).error());
        },
        rejecting(promise));
    LuaConvert<Future<FolderListing>>::push(state, future);
    return 1;
}

int folderPlaces(lua::State* state) {
    const std::vector<FolderPlace> places = filedialogs::folderPlaces();
    lua::createtable(state, static_cast<int>(places.size()), 0);
    for (lua::Integer i = 1; const FolderPlace& place : places) {
        lua::createtable(state, 0, 2);
        lua::pushstring(state, place.name);
        lua::setfield(state, -2, "name");
        lua::pushstring(state, place.path);
        lua::setfield(state, -2, "path");
        lua::rawseti(state, -2, i++);
    }
    return 1;
}

int resolvePath(lua::State* state) {
    std::optional<std::string> folder;
    if (!lua::isnoneornil(state, 1)) folder = std::string{stringArgument(state, 1, "resolvePath")};
    std::string typed{stringArgument(state, 2, "resolvePath")};
    auto [promise, future] = makePromise<ResolvedPath>();
    // No path to refuse it for: a path typed while the folder's drive isn't answering may lead elsewhere.
    pickerDiskCalls().run(
        {},
        [promise, folder = std::move(folder), typed = std::move(typed),
         last = file_dialogs::lastFolder()](const std::stop_token&, const MayAsk& mayAsk) {
            if (promise.stopToken().stop_requested()) return; // cancelled before it began
            runDiskCallHook(typed);
            const std::string base = folder ? *folder : filedialogs::startFolder("", last, mayAsk);
            std::expected<ResolvedPath, std::string> at = filedialogs::resolvePath(base, typed, mayAsk);
            if (at)
                promise.resolve(*std::move(at));
            else
                promise.reject(std::move(at).error());
        },
        rejecting(promise));
    LuaConvert<Future<ResolvedPath>>::push(state, future);
    return 1;
}

int parentFolder(lua::State* state) {
    if (const std::optional<std::string> parent = filedialogs::parentFolder(stringArgument(state, 1, "parentFolder")))
        lua::pushstring(state, *parent);
    else
        lua::pushnil(state);
    return 1;
}

namespace {

constexpr std::array pickerFunctions{
    FeatureFunction{.name = "shownFileDialog", .fn = &shownFileDialog},
    FeatureFunction{.name = "shownFileDialogNumber", .fn = &shownFileDialogNumber},
    FeatureFunction{.name = "closeFileDialog", .fn = &closeFileDialog},
    FeatureFunction{.name = "startFolder", .fn = &startFolder},
    FeatureFunction{.name = "listFolder", .fn = &listFolder},
    FeatureFunction{.name = "folderPlaces", .fn = &folderPlaces},
    FeatureFunction{.name = "resolvePath", .fn = &resolvePath},
    FeatureFunction{.name = "parentFolder", .fn = &parentFolder},
};

} // namespace

std::span<const FeatureFunction> luaFunctions() { return pickerFunctions; }

} // namespace imlui::filedialogs::backends::tui
