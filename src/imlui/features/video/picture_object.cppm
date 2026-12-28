// A picture taken (imlui.features.video.picture) as a Lua value, `Picture`: what a method that takes one gives
// (`Video`'s and `Camera`'s capture()). Its fields: `source`, a name for an `Image` that is good while the value lives, `width`,
// `height`; its methods: `save(path)` and `encode(format)`, which give a future.
export module imlui.features.video.picture_object;

import std;

import lua;
import imlui.features.video.picture;
import imlui.features.video.picture_store;
import imlui.lua.errors;
import imlui.runtime.background;
import imlui.types.future;
import imlui.types.lua_convert;
import imlui.types.lua_types;

export namespace imlui {

template <>
struct LuaConvert<std::shared_ptr<const video::Picture>> {
    static constexpr std::string_view name = "Picture";
    /// The class is in the feature's editor definitions (resources/definitions/features/video.lua).
    static std::string luaType(LuaTypes&) { return "Picture"; }
    /// Not null.
    static void push(lua::State* s, const std::shared_ptr<const video::Picture>& picture);
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

using PictureRef = std::shared_ptr<const video::Picture>;

constexpr const char* pictureMetaKey = "imlui.video.picture";
/// In the first bytes of the value, by which it is told from any other, as a list model's (imlui.types.list_model).
constexpr char pictureTag = 0;
constexpr std::size_t pictureOffset = std::max(sizeof(const void*), alignof(PictureRef));
constexpr std::size_t pictureValueSize = pictureOffset + sizeof(PictureRef);
static_assert(alignof(PictureRef) <= 8);

/// Lua doesn't see how large a picture is: once this much more is held than after the last look, it collects, so that
/// those the script let go don't pile up.
constexpr std::size_t collectEvery = std::size_t{64} * 1024 * 1024;
std::size_t heldAfterCollecting = 0; // main thread only

PictureRef* pictureAt(lua::State* state, int idx) {
    if (lua::type(state, idx) != lua::Type::UserData ||
        lua::rawlen(state, idx) != static_cast<lua::Integer>(pictureValueSize))
        return nullptr;
    auto* bytes = static_cast<std::byte*>(lua::touserdata(state, idx));
    const void* tag = nullptr;
    std::memcpy(&tag, bytes, sizeof tag);
    return tag == &pictureTag ? std::launder(static_cast<PictureRef*>(static_cast<void*>(bytes + pictureOffset)))
                              : nullptr;
}

PictureRef selfPicture(lua::State* state, std::string_view method) {
    const PictureRef* picture = pictureAt(state, 1);
    if (!picture || !*picture)
        lua::error(state, std::format("Picture:{0} called without its picture (use picture:{0}(...))", method));
    return *picture;
}

/// Pushes a future of what `work` returns, done on the background pool.
template <class Work>
int pushWork(lua::State* state, Work work) {
    using Result = std::invoke_result_t<Work>;
    auto [promise, future] = makePromise<Result>();
    runInBackground([promise, work = std::move(work)](std::stop_token) {
        try {
            promise.resolve(work());
        } catch (const std::exception& e) {
            promise.reject(e.what());
        }
    });
    LuaConvert<Future<Result>>::push(state, future);
    return 1;
}

/// picture:save(path) -> future of the path
int savePictureFn(lua::State* state) {
    const PictureRef picture = selfPicture(state, "save");
    if (lua::type(state, 2) != lua::Type::String)
        lua::error(state, std::format("bad argument #1 to 'Picture:save' (a path expected, got {})",
                                      lua::typeName(state, 2)));
    const std::string path{lua::tostring(state, 2)};
    if (!video::pictureFormatOf(path) || path.contains('\0'))
        lua::error(state, std::format("bad argument #1 to 'Picture:save' (a path that ends in .png, .jpg or .jpeg "
                                      "expected, got '{}')", path));
    return luaui::catchCxx(
        state,
        [&] {
            return pushWork(state, [picture, path] {
                video::savePicture(*picture, path);
                return path;
            });
        },
        "Picture:save");
}

/// picture:encode(format) -> future of a file's bytes
int encodePictureFn(lua::State* state) {
    const PictureRef picture = selfPicture(state, "encode");
    const std::string_view name = lua::type(state, 2) == lua::Type::String ? lua::tostring(state, 2) : "";
    if (name != "png" && name != "jpeg")
        lua::error(state, "bad argument #1 to 'Picture:encode' (\"png\" or \"jpeg\" expected)");
    const auto format = name == "png" ? video::PictureFormat::Png : video::PictureFormat::Jpeg;
    return luaui::catchCxx(
        state,
        [&] {
            return pushWork(state, [picture, format] {
                const std::vector<std::byte> bytes = video::encodedPicture(*picture, format);
                if (bytes.empty()) throw std::runtime_error{"the picture couldn't be encoded"};
                return std::string{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
            });
        },
        "Picture:encode");
}

int pictureIndex(lua::State* state) {
    const PictureRef* picture = pictureAt(state, 1);
    if (!picture || !*picture || lua::type(state, 2) != lua::Type::String) return 0;
    const std::string_view key = lua::tostring(state, 2);
    if (key == "source")
        lua::pushstring(state, video::pictureName(**picture));
    else if (key == "width")
        lua::pushinteger(state, (*picture)->width);
    else if (key == "height")
        lua::pushinteger(state, (*picture)->height);
    else if (key == "save")
        lua::pushcfunction(state, &savePictureFn);
    else if (key == "encode")
        lua::pushcfunction(state, &encodePictureFn);
    else
        return 0;
    return 1;
}

int pictureGc(lua::State* state) {
    if (PictureRef* picture = pictureAt(state, 1)) picture->reset(); // left empty: a script may call it twice
    return 0;
}

int pictureToString(lua::State* state) {
    const PictureRef* picture = pictureAt(state, 1);
    lua::pushstring(state, picture && *picture
                               ? std::format("Picture ({} x {})", (*picture)->width, (*picture)->height)
                               : std::string{"Picture (gone)"});
    return 1;
}

void pushPictureMeta(lua::State* state) {
    if (lua::getfield(state, lua::registryIndex, pictureMetaKey) == lua::Type::Table) return;
    lua::pop(state);
    lua::createtable(state, 0, 5);
    constexpr std::pair<const char*, lua::CFunction> functions[] = {
        {"__index", &pictureIndex}, {"__gc", &pictureGc}, {"__tostring", &pictureToString}};
    for (const auto& [name, fn] : functions) {
        lua::pushcfunction(state, fn);
        lua::setfield(state, -2, name);
    }
    lua::pushcstring(state, "Picture");
    lua::setfield(state, -2, "__name");
    lua::pushboolean(state, false); // getmetatable()'s answer: the __gc is no script's to call
    lua::setfield(state, -2, "__metatable");
    lua::pushvalue(state, -1);
    lua::setfield(state, lua::registryIndex, pictureMetaKey);
}

} // namespace

void LuaConvert<PictureRef>::push(lua::State* s, const PictureRef& picture) {
    heldAfterCollecting = std::min(heldAfterCollecting, video::heldPictureBytes());
    if (video::heldPictureBytes() > heldAfterCollecting + collectEvery) {
        lua::collectGarbage(s);
        heldAfterCollecting = video::heldPictureBytes();
    }
    auto* bytes = static_cast<std::byte*>(lua::newuserdata(s, pictureValueSize));
    const void* tag = &pictureTag;
    std::memcpy(bytes, &tag, sizeof tag);
    std::construct_at(static_cast<PictureRef*>(static_cast<void*>(bytes + pictureOffset)), picture);
    pushPictureMeta(s);
    lua::setmetatable(s, -2);
}

} // namespace imlui
