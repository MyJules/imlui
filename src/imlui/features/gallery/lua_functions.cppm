// The gallery feature's functions in `imlui.native` (luaFunctions(): imlui.features.linked adds them to every Lua
// state's table), behind saveToGallery() of its Lua part (resources/imlui/_features/gallery.lua), which reads the
// options.
export module imlui.features.gallery.lua_functions;

import std;

import lua;
import imlui.features.gallery;
import imlui.features.gallery.platform;
import imlui.features.linked;
import imlui.lua.errors;
import imlui.lua.storage;
import imlui.platform.utf8;
import imlui.storage;
import imlui.types.future;
import imlui.types.lua_convert;

export namespace imlui::gallery {

/// The feature's functions, by their names in `imlui.native`.
[[nodiscard]] std::span<const FeatureFunction> luaFunctions();

} // namespace imlui::gallery

module :private;

namespace imlui::gallery {

namespace {

int galleryFailure(lua::State* state, std::string_view message) {
    lua::pushnil(state);
    lua::pushstring(state, message);
    return 2;
}

std::string_view stringAt(lua::State* state, int idx) {
    return lua::type(state, idx) == lua::Type::String ? lua::tostring(state, idx) : std::string_view{};
}

/// The item of the arguments `idx` (its name) and the next (its album: nil for the app's name, "" for none); why not.
std::expected<NewItem, std::string> itemAt(lua::State* state, int idx) {
    NewItem item{.name = std::string{stringAt(state, idx)}};
    if (std::string problem = Storage::nameProblem(item.name); !problem.empty())
        return std::unexpected{std::move(problem)};
    const std::optional<Kind> kind = kindOf(item.name);
    if (!kind) return std::unexpected{std::format("'{}' is no picture's and no video's name", item.name)};
    item.kind = *kind;
    if (lua::type(state, idx + 1) == lua::Type::String) {
        item.album = lua::tostring(state, idx + 1);
        if (!item.album.empty())
            if (std::string problem = Storage::nameProblem(item.album); !problem.empty())
                return std::unexpected{"`album`: " + problem};
    } else if (const Storage* const storage = luaui::storageOf(state)) {
        item.album = storage->app(); // checked when the app was named; "" before
    }
    return item;
}

int start(lua::State* state, NewItem item, Source source) {
    LuaConvert<Future<GalleryItem>>::push(state, saveToGallery(std::move(item), std::move(source)));
    return 1;
}

// galleryKind(name) -> "picture" | "video" | nil: what a file is by its ending.
int galleryKindFn(lua::State* state) {
    const std::optional<Kind> kind = kindOf(stringAt(state, 1));
    if (!kind) return 0;
    lua::pushstring(state, *kind == Kind::Picture ? "picture" : "video");
    return 1;
}

// galleryProblem(name, album) -> message | nil: what is wrong with them, before there is something to save.
int galleryProblemFn(lua::State* state) {
    const auto item = itemAt(state, 1);
    if (item) return 0;
    lua::pushstring(state, item.error());
    return 1;
}

// saveFileToGallery(path, move, name, album) -> future of a GalleryItem | nil, message (a bad argument).
int saveFileToGalleryFn(lua::State* state) {
    const std::string_view path = stringAt(state, 1);
    if (!platform::validUtf8(path)) return galleryFailure(state, "the path isn't valid UTF-8");
    SourceFile file{.path = std::u8string{path.begin(), path.end()}, .move = lua::toboolean(state, 2)};
    if (!file.path.is_absolute())
        return galleryFailure(state, std::format("a full path expected, got '{}'", path));
    auto item = itemAt(state, 3);
    if (!item) return galleryFailure(state, item.error());
    return start(state, std::move(*item), std::move(file));
}

// savePictureToGallery(bytes, name, album) -> future of a GalleryItem | nil, message (a bad argument).
int savePictureToGalleryFn(lua::State* state) {
    auto item = itemAt(state, 2);
    if (!item) return galleryFailure(state, item.error());
    return start(state, std::move(*item), std::string{stringAt(state, 1)});
}

// injectGallery(folder): what is saved goes to that folder (a full path), not to the user's gallery, and is noted (UI
// tests), until injectGallery(false) or a new Lua state.
int injectGalleryFn(lua::State* state) {
    const std::string_view folder = stringAt(state, 1);
    setInjected(std::u8string{folder.begin(), folder.end()});
    return 0;
}

// savedToGallery() -> { { path, name, album, size }, ... }: what was noted, the first one first.
int savedToGalleryFn(lua::State* state) {
    const std::vector<SavedItem> items = injectedItems();
    lua::createtable(state, static_cast<int>(items.size()), 0);
    for (lua::Integer i = 0; const SavedItem& saved : items) {
        LuaConvert<GalleryItem>::push(state, saved.item);
        lua::pushinteger(state, static_cast<lua::Integer>(saved.size));
        lua::setfield(state, -2, "size");
        lua::rawseti(state, -2, ++i);
    }
    return 1;
}

constexpr std::array galleryFunctions{
    FeatureFunction{.name = "galleryKind", .fn = &galleryKindFn},
    FeatureFunction{.name = "galleryProblem", .fn = &galleryProblemFn},
    FeatureFunction{.name = "saveFileToGallery", .fn = &saveFileToGalleryFn},
    FeatureFunction{.name = "savePictureToGallery", .fn = &savePictureToGalleryFn},
    FeatureFunction{.name = "injectGallery", .fn = &injectGalleryFn},
    FeatureFunction{.name = "savedToGallery", .fn = &savedToGalleryFn},
};

} // namespace

std::span<const FeatureFunction> luaFunctions() { return galleryFunctions; }

} // namespace imlui::gallery
