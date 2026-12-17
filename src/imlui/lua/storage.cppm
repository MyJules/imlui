// The `imlui.storage` Lua library: the native side of `ui.storage` (src/resources/imlui/_dsl/scripts.lua), over a
// Storage.
export module imlui.lua.storage;

import std;

import lua;
import imlui.lua.errors;
import imlui.lua.literal;
import imlui.storage;

export namespace imlui::luaui {

/// Makes `require("imlui.storage")` the library over `storage` in `state`, and storageOf(state) return it. `storage`
/// must outlive the state. Its functions:
///  * `setApp(org, app)`: names the app (the prelude's ui.app and ApplicationWindow constructor call it, once per load); nil, or what's wrong.
///  * `problem(name)`: nil when `name` can be used now, else why not (no app named yet, an invalid name, not a
///    string); without a name, only whether the app is named. The prelude checks it first, to raise its error at
///    the script's line.
///  * `read(name)` -> string, or nil (no such file), or nil and a message (it can't be read).
///  * `write(name, bytes)` -> true, or false and a message. `remove(name)` -> the same.
///  * `exists(name)` -> boolean. `list()` -> sorted names, or nil and a message. `folder()` -> the folder (UTF-8), or
///    nil and a message.
///  * `decode(text)` -> the value a saved file's text writes (imlui.lua.literal: Lua literals, no code run), or nil
///    and where it is malformed. `maxDepth`: how deep its tables may nest.
/// A function given a name that problem() refuses raises it as an error.
void registerStorage(lua::State* state, Storage* storage);

/// The Storage registered in `state` (registerStorage), nullptr when none.
[[nodiscard]] Storage* storageOf(lua::State* state);

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

constexpr const char* storageKey = "imlui.storage.instance";

Storage& storageSelf(lua::State* state) { return *static_cast<Storage*>(lua::touserdata(state, lua::upvalueindex(1))); }

/// What's wrong with argument `idx` as a name now, "" when nothing.
std::string argProblem(lua::State* state, int idx) {
    if (lua::type(state, idx) != lua::Type::String)
        return std::format("the name must be a string, got {}", lua::typeName(state, idx));
    return storageSelf(state).problem(lua::tostring(state, idx));
}

/// Argument `idx` as a name that can be used; raises problem() otherwise.
std::string_view nameArg(lua::State* state, int idx) {
    if (const std::string p = argProblem(state, idx); !p.empty()) lua::error(state, p);
    return lua::tostring(state, idx);
}

/// Pushes `true`, or `false` and `error` when it isn't ""; returns how many.
int status(lua::State* state, const std::string& error) {
    if (error.empty()) {
        lua::pushboolean(state, true);
        return 1;
    }
    lua::pushboolean(state, false);
    lua::pushstring(state, error);
    return 2;
}

int nilAnd(lua::State* state, std::string_view message) {
    lua::pushnil(state);
    lua::pushstring(state, message);
    return 2;
}

int setAppFn(lua::State* state) {
    const auto text = [&](int idx) -> std::string_view {
        if (lua::isnoneornil(state, idx)) return {};
        if (lua::type(state, idx) != lua::Type::String)
            lua::error(state, std::format("{} must be a string", idx == 1 ? "org" : "app"));
        return lua::tostring(state, idx);
    };
    const std::string_view org = text(1);
    const std::string_view app = text(2);
    const std::string error =
        catchCxx(state, [&] { return storageSelf(state).setApp(org, app); }, "imlui.storage.setApp");
    if (error.empty()) return 0;
    lua::pushstring(state, error);
    return 1;
}

int problemFn(lua::State* state) {
    const std::string p = catchCxx(
        state,
        [&] { return lua::type(state, 1) == lua::Type::None ? storageSelf(state).appProblem() : argProblem(state, 1); },
        "imlui.storage.problem");
    if (p.empty()) return 0;
    lua::pushstring(state, p);
    return 1;
}

int storageReadFn(lua::State* state) {
    const std::string_view name = nameArg(state, 1);
    std::string error;
    const std::optional<std::string> bytes =
        catchCxx(state, [&] { return storageSelf(state).read(name, &error); }, "imlui.storage.read");
    if (bytes) {
        lua::pushstring(state, *bytes);
        return 1;
    }
    if (error.empty()) {
        lua::pushnil(state);
        return 1;
    }
    return nilAnd(state, error);
}

int writeFn(lua::State* state) {
    const std::string_view name = nameArg(state, 1);
    if (lua::type(state, 2) != lua::Type::String)
        lua::error(state, std::format("the contents must be a string, got {}", lua::typeName(state, 2)));
    const std::string_view bytes = lua::tostring(state, 2);
    return status(state, catchCxx(state, [&] { return storageSelf(state).write(name, bytes); }, "imlui.storage.write"));
}

int removeFn(lua::State* state) {
    const std::string_view name = nameArg(state, 1);
    return status(state, catchCxx(state, [&] { return storageSelf(state).remove(name); }, "imlui.storage.remove"));
}

int storageExistsFn(lua::State* state) {
    const std::string_view name = nameArg(state, 1);
    lua::pushboolean(state, catchCxx(state, [&] { return storageSelf(state).exists(name); }, "imlui.storage.exists"));
    return 1;
}

int listFn(lua::State* state) {
    if (const std::string p = storageSelf(state).appProblem(); !p.empty()) lua::error(state, p);
    std::string error;
    const std::optional<std::vector<std::string>> names =
        catchCxx(state, [&] { return storageSelf(state).list(&error); }, "imlui.storage.list");
    if (!names) return nilAnd(state, error);
    lua::createtable(state, static_cast<int>(names->size()), 0);
    lua::Integer i = 0;
    for (const std::string& n : *names) {
        lua::pushstring(state, n);
        lua::rawseti(state, -2, ++i);
    }
    return 1;
}

int folderFn(lua::State* state) {
    if (const std::string p = storageSelf(state).appProblem(); !p.empty()) lua::error(state, p);
    std::string error;
    const std::optional<std::string> folder = catchCxx(
        state,
        [&]() -> std::optional<std::string> {
            const std::optional<std::filesystem::path> dir = storageSelf(state).folder(&error);
            if (!dir) return std::nullopt;
            const std::u8string s = dir->u8string();
            return std::string{s.begin(), s.end()};
        },
        "imlui.storage.folder");
    if (!folder) return nilAnd(state, error);
    lua::pushstring(state, *folder);
    return 1;
}

int decodeFn(lua::State* state) {
    if (lua::type(state, 1) != lua::Type::String)
        lua::error(state, std::format("the text must be a string, got {}", lua::typeName(state, 1)));
    std::string error;
    if (pushLiteral(state, lua::tostring(state, 1), error)) return 1;
    return nilAnd(state, error);
}

constexpr struct {
    const char* name;
    lua::CFunction fn;
} libraryFns[] = {
    {"setApp", &setAppFn}, {"problem", &problemFn},      {"read", &storageReadFn}, {"write", &writeFn},
    {"remove", &removeFn}, {"exists", &storageExistsFn}, {"list", &listFn},        {"folder", &folderFn},
    {"decode", &decodeFn},
};

int openStorageLibrary(lua::State* state) {
    void* storage = lua::touserdata(state, lua::upvalueindex(1));
    lua::createtable(state, 0, static_cast<int>(std::size(libraryFns)));
    for (const auto& f : libraryFns) {
        lua::pushlightuserdata(state, storage);
        lua::pushcclosure(state, f.fn, 1);
        lua::setfield(state, -2, f.name);
    }
    lua::pushinteger(state, literalMaxDepth);
    lua::setfield(state, -2, "maxDepth");
    return 1;
}

} // namespace

void registerStorage(lua::State* state, Storage* storage) {
    lua::pushlightuserdata(state, storage);
    lua::setfield(state, lua::registryIndex, storageKey);
    lua::getglobal(state, "package");
    lua::getfield(state, -1, "preload");
    lua::pushlightuserdata(state, storage);
    lua::pushcclosure(state, &openStorageLibrary, 1);
    lua::setfield(state, -2, "imlui.storage");
    lua::pop(state, 2);
}

Storage* storageOf(lua::State* state) {
    lua::getfield(state, lua::registryIndex, storageKey);
    auto* storage = static_cast<Storage*>(lua::touserdata(state, -1));
    lua::pop(state);
    return storage;
}

} // namespace imlui::luaui
