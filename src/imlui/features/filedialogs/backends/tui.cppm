// The file dialogs' part for the tui backend (imlui_feature_backend): the picker imlui draws itself, where there is no
// system's dialog. Linked only into a program that has the terminal too; the dialogs are the picker's while it is
// linked and no system's dialogs are in use (imlui.features.filedialogs.dialogs). Here is what the feature's Lua part,
// which draws it, needs: six more functions in `imlui.native` (luaFunctions()), over the dialog that is open and the
// disk (imlui.features.filedialogs.backends.tui.folders).
export module imlui.features.filedialogs.backends.tui;

import std;

import lua;
import imlui.features.filedialogs.backends.tui.folders;
import imlui.features.filedialogs.dialogs;
import imlui.features.filedialogs.lua_functions;
import imlui.features.linked;
import imlui.runtime.background;
import imlui.types.future;
import imlui.types.lua_convert;

export namespace imlui::filedialogs::backends::tui {

/// shownFileDialog() -> { number, kind, filters, folder?, name?, title? } | nil: the dialog the picker has to show
/// (where no system's dialogs are in use), as openFileDialog()'s; `number` is new for each.
int shownFileDialog(lua::State* state);
/// closeFileDialog(number, answer) -> bool: the user's answer in the picker: a path, a list of them, nil for a cancel.
/// False when dialog `number` isn't open any more.
int closeFileDialog(lua::State* state);
/// startFolder(folder?) -> path: where the picker opens: `folder` when it is one, the last pick's, the working
/// directory, or the home folder.
int startFolder(lua::State* state);
/// listFolder(path) -> future of { path, parent?, entries = { { name, folder, hidden, size? }, ... } }, read in the
/// background; it fails with a message for the user. Cancelling it ends the reading.
int listFolder(lua::State* state);
/// folderPlaces() -> { { name, path }, ... }: the home folder, then the drives, or "/".
int folderPlaces(lua::State* state);
/// resolvePath(folder, typed) -> path, kind | nil, message: what a typed path means; kind is "file", "folder" or nil.
int resolvePath(lua::State* state);

/// The functions above, by their names in `imlui.native`.
[[nodiscard]] std::span<const FeatureFunction> luaFunctions();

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

} // namespace imlui

namespace imlui::filedialogs::backends::tui {

namespace {

/// The string at `idx`; a Lua error for anything else.
std::string_view stringArgument(lua::State* state, int idx, std::string_view function) {
    if (lua::type(state, idx) != lua::Type::String)
        lua::error(state, std::format("{}: a string expected, got {}", function, lua::typeName(state, idx)));
    return lua::tostring(state, idx);
}

} // namespace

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

int closeFileDialog(lua::State* state) {
    if (lua::type(state, 1) != lua::Type::Number) lua::error(state, "closeFileDialog: the dialog's number expected");
    const auto number = static_cast<std::uint64_t>(lua::tointeger(state, 1));
    lua::pushboolean(state, file_dialogs::closeShown(number, answeredPaths(state, 2, "closeFileDialog")));
    return 1;
}

int startFolder(lua::State* state) {
    const std::string_view wanted =
        lua::isnoneornil(state, 1) ? std::string_view{} : stringArgument(state, 1, "startFolder");
    lua::pushstring(state, filedialogs::startFolder(wanted, file_dialogs::lastFolder()));
    return 1;
}

int listFolder(lua::State* state) {
    auto [promise, future] = makePromise<FolderListing>();
    std::string path{stringArgument(state, 1, "listFolder")};
    runInBackground([promise, path = std::move(path)](const std::stop_token& ending) {
        // Two reasons to stop, the app's end and the script's cancel, and one token for the work.
        std::stop_source stop;
        const auto end = [&stop] { stop.request_stop(); };
        const std::stop_callback ended{ending, end};
        const std::stop_callback cancelled{promise.stopToken(), end};
        std::expected<FolderListing, std::string> listing = filedialogs::listFolder(path, stop.get_token());
        if (listing)
            promise.resolve(*std::move(listing));
        else
            promise.reject(std::move(listing).error());
    });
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
    const std::expected<ResolvedPath, std::string> at =
        filedialogs::resolvePath(stringArgument(state, 1, "resolvePath"), stringArgument(state, 2, "resolvePath"));
    if (!at) {
        lua::pushnil(state);
        lua::pushstring(state, at.error());
        return 2;
    }
    lua::pushstring(state, at->path);
    if (at->kind == ResolvedPath::Kind::Nothing)
        lua::pushnil(state);
    else
        lua::pushstring(state, at->kind == ResolvedPath::Kind::Folder ? "folder" : "file");
    return 2;
}

namespace {

constexpr std::array pickerFunctions{
    FeatureFunction{.name = "shownFileDialog", .fn = &shownFileDialog},
    FeatureFunction{.name = "closeFileDialog", .fn = &closeFileDialog},
    FeatureFunction{.name = "startFolder", .fn = &startFolder},
    FeatureFunction{.name = "listFolder", .fn = &listFolder},
    FeatureFunction{.name = "folderPlaces", .fn = &folderPlaces},
    FeatureFunction{.name = "resolvePath", .fn = &resolvePath},
};

} // namespace

std::span<const FeatureFunction> luaFunctions() { return pickerFunctions; }

} // namespace imlui::filedialogs::backends::tui
