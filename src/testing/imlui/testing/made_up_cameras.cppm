// MadeUpCameras: cameras for an app's tests, without one. The app's UI tests plug them in and out from Lua, as a
// singleton their setUp registers; a test program with a window makes one and plugs its cameras in before Engine::run()
// (docs/ui-tests.md, "Made-up cameras and microphones"). What runs them is the real thing, imlui.testing.fake_camera
// behind the camera feature's threads. In the target imlui::testing_camera, which brings the camera feature: a test
// links it, the app it tests doesn't.
export module imlui.testing.made_up_cameras;

import std;

import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.camera.formats;
import imlui.features.camera.lua_functions;
import imlui.testing.fake_camera;
import imlui.types.lua_convert;
import imlui.types.script_object;
import imlui.types.type_builder;

export namespace imlui::testing {

// What MadeUpCamera and MadeUpCameraControls are made of, for who can't name camera::'s without its internal module.
using camera::Facing;
using camera::PicturePoint;

/// A size and rate a camera has. Not camera::Format: clang 22.1.7 crashes on a second module that converts that one.
struct MadeUpFormat {
    int width = 0;
    int height = 0;
    double frameRate = 0; ///< pictures a second

    bool operator==(const MadeUpFormat&) const = default;
};

/// The size of a photo.
struct MadeUpSize {
    int width = 0;
    int height = 0;

    bool operator==(const MadeUpSize&) const = default;
};

/// A camera to plug in, with the words of the Camera element for what it can do.
struct MadeUpCamera {
    std::string id{};
    std::string name{}; ///< for the user to read; empty: the id
    Facing facing = Facing::Unknown;
    std::vector<MadeUpFormat> formats{{.width = 1280, .height = 720, .frameRate = 30}};
    double minZoom = 1; ///< by itself; both 1: it doesn't zoom, and the element enlarges its pictures
    double maxZoom = 1;
    bool hasTorch = false;
    bool canFocus = false;
    bool canMeter = false;
    double minExposure = 0; ///< EV; both 0: its pictures can't be made brighter or darker
    double maxExposure = 0;
    /// The size of the photos it takes itself, unless `photoResolution = "stream"`; none: it takes none.
    std::optional<MadeUpSize> photoSize{};

    bool operator==(const MadeUpCamera&) const = default;
};

/// What the app has told a camera since it was turned on.
struct MadeUpCameraControls {
    double zoom = 1; ///< the camera's own: 1 where the element enlarges its pictures
    bool torch = false;
    /// Where it focuses and measures the light, from the picture's top left (0, 0) to its bottom right (1, 1).
    std::optional<PicturePoint> focus{};
    double exposure = 0; ///< EV
    int photos = 0;      ///< it took itself since it was plugged in
    int flashes = 0;     ///< of those, with its flash

    bool operator==(const MadeUpCameraControls&) const = default;
};

/// The computer's cameras while there is one of these: none at first, never a real one. A picture's left half is dark
/// gray and its right half light gray, at the format's rate. Main thread.
class MadeUpCameras final : public ScriptObject {
public:
    static void declare(TypeBuilder<MadeUpCameras>& type);

    MadeUpCameras();
    ~MadeUpCameras() override;

    /// Plugs one in; one of the same id is replaced. Throws std::invalid_argument, a script error in Lua, as the others
    /// do for an id that was never plugged in.
    void plug(MadeUpCamera camera);
    void unplug(const std::string& id);
    /// Another program has it: it can't be turned on. One that is on stays on.
    void setBusy(const std::string& id, bool busy);
    /// It is dark where it looks: its pictures are nearly black, halves and all, until its light is on (all bright, a
    /// few pictures later), and `flash = "auto"` uses it.
    void setDark(const std::string& id, bool dark);
    [[nodiscard]] bool isOn(const std::string& id) const;
    [[nodiscard]] MadeUpCameraControls controls(const std::string& id) const;

private:
    std::shared_ptr<FakeCameras> m_cameras = std::make_shared<FakeCameras>();
};

} // namespace imlui::testing

template <>
struct imlui::LuaFields<imlui::testing::MadeUpFormat> {
    using T = imlui::testing::MadeUpFormat;
    static constexpr std::string_view name = "MadeUpFormat";
    static constexpr std::tuple fields{field("width", &T::width), field("height", &T::height),
                                       field("frameRate", &T::frameRate)};
};

template <>
struct imlui::LuaFields<imlui::testing::MadeUpSize> {
    using T = imlui::testing::MadeUpSize;
    static constexpr std::string_view name = "MadeUpSize";
    static constexpr std::tuple fields{field("width", &T::width), field("height", &T::height)};
};

template <>
struct imlui::LuaFields<imlui::testing::MadeUpCamera> {
    using T = imlui::testing::MadeUpCamera;
    static constexpr std::string_view name = "MadeUpCamera";
    static constexpr std::tuple fields{field("id", &T::id),
                                       field("name", &T::name),
                                       field("facing", &T::facing),
                                       field("formats", &T::formats),
                                       field("minZoom", &T::minZoom),
                                       field("maxZoom", &T::maxZoom),
                                       field("hasTorch", &T::hasTorch),
                                       field("canFocus", &T::canFocus),
                                       field("canMeter", &T::canMeter),
                                       field("minExposure", &T::minExposure),
                                       field("maxExposure", &T::maxExposure),
                                       field("photoSize", &T::photoSize)};
};

template <>
struct imlui::LuaFields<imlui::camera::PicturePoint> {
    using T = imlui::camera::PicturePoint;
    static constexpr std::tuple fields{field("x", &T::x), field("y", &T::y)};
};

template <>
struct imlui::LuaFields<imlui::testing::MadeUpCameraControls> {
    using T = imlui::testing::MadeUpCameraControls;
    static constexpr std::string_view name = "MadeUpCameraControls";
    static constexpr std::tuple fields{field("zoom", &T::zoom),     field("torch", &T::torch),
                                       field("focus", &T::focus),   field("exposure", &T::exposure),
                                       field("photos", &T::photos), field("flashes", &T::flashes)};
};

module :private;

namespace imlui::testing {

namespace {

/// The one whose cameras are the computer's: the last made. A test's may be made before the last test's is gone.
const MadeUpCameras* current = nullptr;

} // namespace

void MadeUpCameras::declare(TypeBuilder<MadeUpCameras>& type) {
    type.method("plug", &MadeUpCameras::plug, {"camera"})
        .method("unplug", &MadeUpCameras::unplug, {"id"})
        .method("setBusy", &MadeUpCameras::setBusy, {"id", "busy"})
        .method("setDark", &MadeUpCameras::setDark, {"id", "dark"})
        .method("isOn", &MadeUpCameras::isOn, {"id"})
        .method("controls", &MadeUpCameras::controls, {"id"});
}

MadeUpCameras::MadeUpCameras() {
    current = this;
    camera::setBackend(FakeCameras::backend(m_cameras));
}

MadeUpCameras::~MadeUpCameras() {
    if (current != this) return;
    current = nullptr;
    camera::setBackend(nullptr);
}

void MadeUpCameras::plug(MadeUpCamera camera) {
    if (camera.id.empty()) throw std::invalid_argument{"a made-up camera needs an id"};
    if (camera.formats.empty() || std::ranges::any_of(camera.formats, [](const MadeUpFormat& f) {
            return f.width <= 0 || f.height <= 0 || !(f.frameRate > 0);
        }))
        throw std::invalid_argument{
            std::format("the made-up camera '{}' needs formats, each with a width, a height and a frameRate", camera.id)};
    if (!(camera.minExposure <= 0 && camera.maxExposure >= 0))
        throw std::invalid_argument{std::format(
            "the made-up camera '{}' needs a minExposure of at most 0 and a maxExposure of at least 0", camera.id)};
    if (camera.photoSize && (camera.photoSize->width <= 0 || camera.photoSize->height <= 0))
        throw std::invalid_argument{
            std::format("the made-up camera '{}' needs a photoSize with a width and a height", camera.id)};
    std::vector<camera::Format> formats;
    for (const MadeUpFormat& f : camera.formats)
        formats.push_back({.width = f.width, .height = f.height, .frameRate = f.frameRate});
    m_cameras->plug({.device = {.id = camera.id,
                                .name = camera.name.empty() ? camera.id : camera.name,
                                .facing = camera.facing,
                                .formats = camera::listed(std::move(formats))},
                     .paced = true,
                     .abilities = {.minZoom = camera.minZoom,
                                   .maxZoom = camera.maxZoom,
                                   .light = camera.hasTorch,
                                   .focus = camera.canFocus,
                                   .meter = camera.canMeter,
                                   .minExposure = camera.minExposure,
                                   .maxExposure = camera.maxExposure},
                     .still = camera.photoSize.transform([](const MadeUpSize& size) {
                         return camera::Format{.width = size.width, .height = size.height};
                     })});
}

void MadeUpCameras::unplug(const std::string& id) { m_cameras->unplug(id); }

void MadeUpCameras::setBusy(const std::string& id, bool busy) {
    m_cameras->with(id, [&](FakeCamera& c) {
        c.refuses = busy ? std::optional{camera::Problem::Busy} : std::nullopt;
    });
}

void MadeUpCameras::setDark(const std::string& id, bool dark) {
    m_cameras->with(id, [&](FakeCamera& c) { c.dark = dark; });
}

bool MadeUpCameras::isOn(const std::string& id) const { return m_cameras->on(id) > 0; }

MadeUpCameraControls MadeUpCameras::controls(const std::string& id) const {
    return m_cameras->with(id, [](const FakeCamera& c) {
        return MadeUpCameraControls{.zoom = c.now.zoom,
                                    .torch = c.now.light,
                                    .focus = c.now.focus,
                                    .exposure = c.now.exposure,
                                    .photos = static_cast<int>(c.stills.size()),
                                    .flashes = static_cast<int>(std::ranges::count(c.stills, true))};
    });
}

} // namespace imlui::testing
