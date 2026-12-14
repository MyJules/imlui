// The filedialogs feature's functions in `imlui.native` (luaFunctions(): imlui.features.linked adds them to every Lua
// state's table) for the user's files: the file dialogs (imlui.features.filedialogs.dialogs), what the picker that the
// feature's Lua part draws needs (imlui.features.filedialogs.folders), and reading and writing a file by its path
// (imlui.features.filedialogs.user_file).
export module imlui.features.filedialogs.lua_functions;

import std;

import lua;
import imlui.features.linked;
import imlui.features.filedialogs.dialogs;
import imlui.features.filedialogs.folders;
import imlui.features.filedialogs.user_file;
import imlui.runtime.background;
import imlui.types.future;
import imlui.types.lua_convert;

export namespace imlui::filedialogs {

/// pickFile(options?) -> future | nil, message: the dialog to open a file. The future's value is the path (UTF-8), nil
/// when the user cancelled. nil and the message for a bad argument, which the prelude raises at its caller's line.
/// Options: filters = { { name, extensions = { "png", ... } }, ... }, folder, title.
int pickFile(lua::State* state);
/// pickFiles(options?): the same for several files; the value is a list of paths, nil for a cancel.
int pickFiles(lua::State* state);
/// pickSaveFile(options?): the dialog to name a file to write; the options and `name`, the name suggested.
int pickSaveFile(lua::State* state);
/// pickFolder(options?): the dialog to choose a folder: folder and title.
int pickFolder(lua::State* state);

/// readFile(path) -> bytes | nil, message [, true]: a user's file, whole. The third result marks a bad argument (a
/// relative path, not a string), which the prelude raises at its caller's line.
int readFile(lua::State* state);
/// writeFile(path, bytes) -> true | nil, message [, true]: replaces the file's contents, or makes the file.
int writeFile(lua::State* state);

/// injectFileDialogs(on): the dialogs are shown nowhere and wait for answerFileDialog (UI tests), until
/// injectFileDialogs(false) or a new Lua state.
int injectFileDialogs(lua::State* state);
/// openFileDialog() -> { kind, filters, folder?, name?, title? } | nil: the injected dialog that is open; `kind` is
/// "file", "files", "save" or "folder".
int openFileDialog(lua::State* state);
/// answerFileDialog(answer, error?) -> bool: closes the injected dialog: a path or a list of them, nil for a cancel, or
/// nil and the message of a failure. False when none is open.
int answerFileDialog(lua::State* state);

/// shownFileDialog() -> { number, kind, filters, folder?, name?, title? } | nil: the dialog the picker has to show (in
/// an app whose backend has no system's dialogs), as openFileDialog()'s; `number` is new for each.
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

} // namespace imlui::filedialogs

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

namespace imlui::filedialogs {

namespace {

using file_dialogs::Kind;

/// What a bad option is told with; caught in pick().
struct BadOption {
    std::string message;
};

std::string_view typeNameAt(lua::State* state, int idx) { return lua::typeName(state, idx); }

int failure(lua::State* state, std::string_view message) {
    lua::pushnil(state);
    lua::pushstring(state, message);
    return 2;
}

/// The string field `key` of the table at 1, "" when nil.
std::string stringOption(lua::State* state, const char* key) {
    const lua::Type t = lua::getfield(state, 1, key);
    if (t != lua::Type::String && t != lua::Type::Nil)
        throw BadOption{std::format("`{}` must be a string, got {}", key, typeNameAt(state, -1))};
    std::string value = t == lua::Type::String ? std::string{lua::tostring(state, -1)} : std::string{};
    if (value.contains('\0')) throw BadOption{std::format("`{}` has a zero byte", key)};
    lua::pop(state);
    return value;
}

/// The extension on top, as the dialogs take it: without its dot.
std::string extension(lua::State* state) {
    if (lua::type(state, -1) != lua::Type::String)
        throw BadOption{std::format("an extension must be a string, got {}", typeNameAt(state, -1))};
    const std::string_view given = lua::tostring(state, -1);
    if (given == "*") return "*";
    const std::string_view name = given.starts_with('.') ? given.substr(1) : given;
    const bool plain = !name.empty() && std::ranges::all_of(name, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
               c == '.';
    });
    if (!plain)
        throw BadOption{std::format(
            "bad extension '{}': letters, digits, '-', '_' and '.' (\"png\", \"tar.gz\"), or \"*\" for every file", given)};
    return std::string{name};
}

/// The filters in the list at the top.
std::vector<file_dialogs::Filter> filters(lua::State* state) {
    constexpr std::string_view expected = "`filters` must be a list of { name = \"Images\", extensions = { \"png\" } }";
    if (!lua::istable(state, -1)) throw BadOption{std::format("{}, got {}", expected, typeNameAt(state, -1))};
    std::vector<file_dialogs::Filter> list;
    const lua::Integer count = lua::rawlen(state, -1);
    for (lua::Integer i = 1; i <= count; ++i) {
        if (lua::rawgeti(state, -1, i) != lua::Type::Table) throw BadOption{std::string{expected}};
        file_dialogs::Filter filter;
        if (lua::getfield(state, -1, "name") != lua::Type::String) throw BadOption{std::string{expected}};
        filter.name = lua::tostring(state, -1);
        lua::pop(state);
        if (lua::getfield(state, -1, "extensions") != lua::Type::Table) throw BadOption{std::string{expected}};
        const lua::Integer extensions = lua::rawlen(state, -1);
        if (filter.name.empty() || extensions == 0) throw BadOption{std::string{expected}};
        for (lua::Integer k = 1; k <= extensions; ++k) {
            lua::rawgeti(state, -1, k);
            filter.extensions.push_back(extension(state));
            lua::pop(state);
        }
        lua::pop(state, 2);
        list.push_back(std::move(filter));
    }
    return list;
}

/// The request in the options table at 1 (or nothing there).
file_dialogs::Request request(lua::State* state, Kind kind) {
    file_dialogs::Request r;
    r.kind = kind;
    if (lua::isnoneornil(state, 1)) return r;
    if (!lua::istable(state, 1)) throw BadOption{std::format("a table of options expected, got {}", typeNameAt(state, 1))};

    const std::string_view known = kind == Kind::OpenFolder ? "folder, title"
                                   : kind == Kind::SaveFile ? "filters, folder, name, title"
                                                            : "filters, folder, title";
    lua::pushnil(state);
    while (lua::next(state, 1) != 0) {
        lua::pop(state); // the value
        const std::string key = lua::type(state, -1) == lua::Type::String
                                    ? std::string{lua::tostring(state, -1)}
                                    : std::format("[a {}]", typeNameAt(state, -1));
        if (!std::ranges::any_of(std::views::split(known, std::string_view{", "}),
                                 [&](auto name) { return std::string_view{name} == key; }))
            throw BadOption{std::format("unknown field '{}' ({})", key, known)};
    }
    r.folder = stringOption(state, "folder");
    r.title = stringOption(state, "title");
    if (kind == Kind::SaveFile) {
        r.name = stringOption(state, "name");
        if (r.name.find_first_of("/\\") != std::string::npos)
            throw BadOption{std::format("`name` is a file name, without its folder (`folder`): '{}'", r.name)};
    }
    if (kind != Kind::OpenFolder) {
        if (lua::getfield(state, 1, "filters") != lua::Type::Nil) r.filters = filters(state);
        lua::pop(state);
    }
    return r;
}

int pick(lua::State* state, Kind kind, std::string_view function) {
    const int top = lua::gettop(state);
    file_dialogs::Request r;
    try {
        r = request(state, kind);
    } catch (const BadOption& bad) {
        lua::settop(state, top);
        return failure(state, std::format("{}: {}", function, bad.message));
    }
    if (kind == Kind::OpenFiles)
        LuaConvert<Future<std::optional<std::vector<std::string>>>>::push(state, file_dialogs::pickPaths(r));
    else
        LuaConvert<Future<std::optional<std::string>>>::push(state, file_dialogs::pickPath(r));
    return 1;
}

/// Pushes nil, the message and true (a bad argument).
int badArgument(lua::State* state, std::string_view message) {
    failure(state, message);
    lua::pushboolean(state, true);
    return 3;
}

/// What's wrong with argument 1 as a path, "" when nothing.
std::string pathProblem(lua::State* state) {
    if (lua::type(state, 1) != lua::Type::String)
        return std::format("a path (a string) expected, got {}", typeNameAt(state, 1));
    return platform::userPathProblem(lua::tostring(state, 1));
}

void setFileString(lua::State* state, const char* key, std::string_view value) {
    if (value.empty()) return;
    lua::pushstring(state, value);
    lua::setfield(state, -2, key);
}

/// Pushes { kind, filters, folder?, name?, title? }.
void pushRequest(lua::State* state, const file_dialogs::Request& request) {
    lua::createtable(state, 0, 6);
    setFileString(state, "kind",
                  request.kind == Kind::OpenFile    ? "file"
                  : request.kind == Kind::OpenFiles ? "files"
                  : request.kind == Kind::SaveFile  ? "save"
                                                    : "folder");
    setFileString(state, "folder", request.folder);
    setFileString(state, "name", request.name);
    setFileString(state, "title", request.title);
    lua::createtable(state, static_cast<int>(request.filters.size()), 0);
    for (lua::Integer i = 1; const file_dialogs::Filter& f : request.filters) {
        lua::createtable(state, 0, 2);
        setFileString(state, "name", f.name);
        LuaConvert<std::vector<std::string>>::push(state, f.extensions);
        lua::setfield(state, -2, "extensions");
        lua::rawseti(state, -2, i++);
    }
    lua::setfield(state, -2, "filters");
}

/// The user's answer at `idx`: a path, a list of them, or nil for a cancel. `function`: whose argument it is.
std::vector<std::string> answeredPaths(lua::State* state, int idx, std::string_view function) {
    std::vector<std::string> paths;
    if (lua::type(state, idx) == lua::Type::String) {
        paths.emplace_back(lua::tostring(state, idx));
    } else if (lua::istable(state, idx)) {
        const lua::Integer count = lua::rawlen(state, idx);
        for (lua::Integer i = 1; i <= count; ++i) {
            if (lua::rawgeti(state, idx, i) != lua::Type::String)
                lua::error(state, std::format("{}: a path or a list of paths expected", function));
            paths.emplace_back(lua::tostring(state, -1));
            lua::pop(state);
        }
    } else if (!lua::isnoneornil(state, idx)) {
        lua::error(state, std::format("{}: a path, a list of paths or nil expected", function));
    }
    return paths;
}

/// The string at `idx`; a Lua error for anything else.
std::string_view stringArgument(lua::State* state, int idx, std::string_view function) {
    if (lua::type(state, idx) != lua::Type::String)
        lua::error(state, std::format("{}: a string expected, got {}", function, typeNameAt(state, idx)));
    return lua::tostring(state, idx);
}

} // namespace

int pickFile(lua::State* state) { return pick(state, Kind::OpenFile, "pickFile"); }
int pickFiles(lua::State* state) { return pick(state, Kind::OpenFiles, "pickFiles"); }
int pickSaveFile(lua::State* state) { return pick(state, Kind::SaveFile, "pickSaveFile"); }
int pickFolder(lua::State* state) { return pick(state, Kind::OpenFolder, "pickFolder"); }

int readFile(lua::State* state) {
    if (const std::string p = pathProblem(state); !p.empty()) return badArgument(state, "readFile: " + p);
    const std::expected<std::string, std::string> bytes = platform::readUserFile(lua::tostring(state, 1));
    if (!bytes) return failure(state, bytes.error());
    lua::pushstring(state, *bytes);
    return 1;
}

int writeFile(lua::State* state) {
    if (const std::string p = pathProblem(state); !p.empty()) return badArgument(state, "writeFile: " + p);
    if (lua::type(state, 2) != lua::Type::String)
        return badArgument(state, std::format("writeFile: the contents must be a string, got {}", typeNameAt(state, 2)));
    const std::string error = platform::writeUserFile(lua::tostring(state, 1), lua::tostring(state, 2));
    if (!error.empty()) return failure(state, error);
    lua::pushboolean(state, true);
    return 1;
}

int injectFileDialogs(lua::State* state) {
    file_dialogs::setInjected(lua::toboolean(state, 1));
    return 0;
}

int openFileDialog(lua::State* state) {
    const file_dialogs::Request* open = file_dialogs::openRequest();
    if (!open) {
        lua::pushnil(state);
        return 1;
    }
    pushRequest(state, *open);
    return 1;
}

int answerFileDialog(lua::State* state) {
    file_dialogs::Result result;
    if (!lua::isnoneornil(state, 2)) {
        result = std::unexpected{lua::toStringAny(state, 2)};
    } else {
        result = answeredPaths(state, 1, "answerFileDialog");
    }
    lua::pushboolean(state, file_dialogs::answer(std::move(result)));
    return 1;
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

int closeFileDialog(lua::State* state) {
    if (lua::type(state, 1) != lua::Type::Number) lua::error(state, "closeFileDialog: the dialog's number expected");
    const auto number = static_cast<std::uint64_t>(lua::tointeger(state, 1));
    lua::pushboolean(state, file_dialogs::closeShown(number, answeredPaths(state, 2, "closeFileDialog")));
    return 1;
}

int startFolder(lua::State* state) {
    const std::string_view wanted =
        lua::isnoneornil(state, 1) ? std::string_view{} : stringArgument(state, 1, "startFolder");
    lua::pushstring(state, startFolder(wanted, file_dialogs::lastFolder()));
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
        std::expected<FolderListing, std::string> listing = listFolder(path, stop.get_token());
        if (listing)
            promise.resolve(*std::move(listing));
        else
            promise.reject(std::move(listing).error());
    });
    LuaConvert<Future<FolderListing>>::push(state, future);
    return 1;
}

int folderPlaces(lua::State* state) {
    const std::vector<FolderPlace> places = folderPlaces();
    lua::createtable(state, static_cast<int>(places.size()), 0);
    for (lua::Integer i = 1; const FolderPlace& place : places) {
        lua::createtable(state, 0, 2);
        setFileString(state, "name", place.name);
        setFileString(state, "path", place.path);
        lua::rawseti(state, -2, i++);
    }
    return 1;
}

int resolvePath(lua::State* state) {
    const std::expected<ResolvedPath, std::string> at =
        resolvePath(stringArgument(state, 1, "resolvePath"), stringArgument(state, 2, "resolvePath"));
    if (!at) return failure(state, at.error());
    lua::pushstring(state, at->path);
    if (at->kind == ResolvedPath::Kind::Nothing)
        lua::pushnil(state);
    else
        lua::pushstring(state, at->kind == ResolvedPath::Kind::Folder ? "folder" : "file");
    return 2;
}

namespace {

constexpr std::array fileDialogFunctions{
    FeatureFunction{.name = "pickFile", .fn = &pickFile},
    FeatureFunction{.name = "pickFiles", .fn = &pickFiles},
    FeatureFunction{.name = "pickSaveFile", .fn = &pickSaveFile},
    FeatureFunction{.name = "pickFolder", .fn = &pickFolder},
    FeatureFunction{.name = "readFile", .fn = &readFile},
    FeatureFunction{.name = "writeFile", .fn = &writeFile},
    FeatureFunction{.name = "injectFileDialogs", .fn = &injectFileDialogs},
    FeatureFunction{.name = "openFileDialog", .fn = &openFileDialog},
    FeatureFunction{.name = "answerFileDialog", .fn = &answerFileDialog},
    FeatureFunction{.name = "shownFileDialog", .fn = &shownFileDialog},
    FeatureFunction{.name = "closeFileDialog", .fn = &closeFileDialog},
    FeatureFunction{.name = "startFolder", .fn = &startFolder},
    FeatureFunction{.name = "listFolder", .fn = &listFolder},
    FeatureFunction{.name = "folderPlaces", .fn = &folderPlaces},
    FeatureFunction{.name = "resolvePath", .fn = &resolvePath},
};

} // namespace

std::span<const FeatureFunction> luaFunctions() { return fileDialogFunctions; }

} // namespace imlui::filedialogs
