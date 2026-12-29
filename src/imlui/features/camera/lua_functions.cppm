// The camera feature's functions in `imlui.native` (imlui.features.linked's FeatureFunction): what its Lua part
// (resources/imlui/_features/camera.lua: cameras, onCamerasChanged) and the UI tests' runner call.
export module imlui.features.camera.lua_functions;

import std;

import lua;
import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.linked;
import imlui.types.lua_convert;

export namespace imlui::camera {

/// cameraDevices, cameraVersion, and for tests cameraNone.
[[nodiscard]] std::span<const FeatureFunction> luaFunctions();

} // namespace imlui::camera

// Devices as cameras() lists them (CameraDevice, resources/definitions/features/camera.lua).
template <>
struct imlui::EnumNames<imlui::camera::Facing> {
    static constexpr std::pair<imlui::camera::Facing, std::string_view> values[] = {
        {imlui::camera::Facing::Front, "front"},
        {imlui::camera::Facing::Back, "back"},
        {imlui::camera::Facing::Unknown, "unknown"},
    };
};

template <>
struct imlui::LuaFields<imlui::camera::Format> {
    using T = imlui::camera::Format;
    static constexpr std::string_view name = "CameraFormat";
    static constexpr std::tuple fields{field("width", &T::width), field("height", &T::height),
                                       field("frameRate", &T::frameRate)};
};

template <>
struct imlui::LuaFields<imlui::camera::Device> {
    using T = imlui::camera::Device;
    static constexpr std::string_view name = "CameraDevice";
    static constexpr std::tuple fields{field("id", &T::id), field("name", &T::name), field("facing", &T::facing),
                                       field("formats", &T::formats)};
};

module :private;

namespace imlui::camera {

namespace {

// cameraDevices() -> the list (CameraDevice), or nil while it isn't known: starts to look for cameras.
int devicesFn(lua::State* state) {
    const std::vector<Device>* const all = devices();
    if (all)
        LuaConvert<std::vector<Device>>::push(state, *all);
    else
        lua::pushnil(state);
    return 1;
}

// cameraVersion() -> how often the list changed; 0 until it is known.
int versionFn(lua::State* state) {
    lua::pushinteger(state, static_cast<lua::Integer>(devicesVersion()));
    return 1;
}

// cameraNone(): tests: the system's cameras aren't here, so none is turned on (the UI tests' runner). The made-up ones a
// test's setUp chose are.
int noneFn(lua::State*) {
    usePlatformBackend(nullptr);
    return 0;
}

constexpr std::array functions{
    FeatureFunction{.name = "cameraDevices", .fn = &devicesFn},
    FeatureFunction{.name = "cameraVersion", .fn = &versionFn},
    FeatureFunction{.name = "cameraNone", .fn = &noneFn},
};

} // namespace

std::span<const FeatureFunction> luaFunctions() { return functions; }

} // namespace imlui::camera
