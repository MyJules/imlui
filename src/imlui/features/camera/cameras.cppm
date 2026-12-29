// The app's cameras: the backend in use, the devices it found, and the ones that are on. A camera is on while somebody
// uses it (CameraUse), once however many do: they show the same pictures, and the one that has used it longest says
// which format.
//
// Without a backend there are no cameras: in a terminal, in a test harness, and with IMLUI_CAMERA=none in the
// environment. The platform's comes only with the app's window (imlui.features.camera.backends.gui), so a test never
// reaches a real camera; it sets a backend of its own.
// Main thread only.
export module imlui.features.camera.cameras;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.features.camera.backend;
import imlui.features.camera.formats;
import imlui.features.camera.recording;
import imlui.features.video.picture;
import imlui.features.video.picture_draw;
import imlui.runtime.clock;
import imlui.runtime.frame_request;

export namespace imlui::camera {

/// The backend from now on; null: none. The one before is shut down, its cameras off.
void setBackend(std::unique_ptr<Backend> backend);
/// Backend::unsupported() of the one in use; "" without one.
[[nodiscard]] std::string unsupported();

/// The cameras there are, looked for from the first call on; null while they aren't known yet. A change asks for a
/// frame.
[[nodiscard]] const std::vector<Device>* devices();
/// How often devices() changed: 0 until they are known.
[[nodiscard]] std::uint64_t devicesVersion();

/// The app came to the foreground (true, as it starts) or left it: no camera is on there.
void setForeground(bool foreground);
[[nodiscard]] bool foreground();

struct SharedCamera;

/// A hold on a camera, which is on while there is one.
class CameraUse {
public:
    CameraUse(const Device& device, const Wish& wish);
    ~CameraUse();
    CameraUse(const CameraUse&) = delete;
    CameraUse& operator=(const CameraUse&) = delete;

    void setWish(const Wish& wish);
    /// Failed is for good: let go of it, and take it again to try again.
    [[nodiscard]] Stream::State state() const;
    /// The picture to draw in this frame, the same for all that use the camera.
    [[nodiscard]] video::MovingPicture present(int maxTextureSize);
    /// Stream::capture().
    [[nodiscard]] std::expected<video::ShownPicture, std::string> capture() const;
    /// Stream::cannotRecord().
    [[nodiscard]] std::string cannotRecord() const;
    /// Stream::record(). It ends with the camera's stream: when the camera goes off, fails, or is turned on again for
    /// another format.
    [[nodiscard]] std::expected<std::shared_ptr<Recording>, std::string> record(RecordingPlan plan);
    /// The camera's id: another one than it was taken with, once that is known (Stream::State::device).
    [[nodiscard]] const std::string& id() const;

private:
    friend struct SharedCamera;

    SharedCamera* m_camera; ///< there while somebody uses it
    Wish m_wish;
};

/// The cameras that are on.
[[nodiscard]] std::size_t camerasOn();

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

/// A camera that gives no picture this long (seconds) after it was turned on won't. Slow ones take two or three.
constexpr double firstPictureWait = 10;

} // namespace

/// A device that is in use, by at least one CameraUse.
struct SharedCamera {
    Device device;
    std::vector<CameraUse*> users;                    ///< the longest first
    std::unique_ptr<Stream> stream;                   ///< none in the background, and once `failure` is there
    std::vector<std::weak_ptr<Recording>> recordings; ///< of the stream
    std::optional<Failure> failure;
    Wish opened;
    double openedAt = 0;
    int presentedIn = -1; ///< ImGui's frame that `picture` is of
    video::MovingPicture picture;

    ~SharedCamera() { closeStream(EndedBy::Off, "the camera was turned off"); }

    /// Turns it off, its recordings ended before.
    void closeStream(EndedBy why, const std::string& message);
    /// Turns it on, or on again when its first user wants another format than it was opened for.
    void follow();
    void open();
    void fail(Failure why);
    /// Takes the id of the camera it turned out to be (Stream::State::device).
    void identify();
    /// Whether the two wishes mean another format of this camera.
    [[nodiscard]] bool differ(const Wish& a, const Wish& b) const;
    static const Wish& wishOf(const CameraUse& use) { return use.m_wish; }
};

namespace {

struct Cameras {
    std::unique_ptr<Backend> backend;
    bool watching = false;
    std::optional<std::vector<Device>> devices;
    std::uint64_t version = 0;
    std::vector<std::unique_ptr<SharedCamera>> inUse;
    bool foreground = true;
};

Cameras& cameras() {
    static Cameras instance;
    return instance;
}

const bool inUseRegistered =
    diag::registerCache("camera.inUse", diag::Bound::ownedByElement(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = cameras().inUse.size()}; });

} // namespace

void SharedCamera::closeStream(EndedBy why, const std::string& message) {
    for (const auto& weak : std::exchange(recordings, {}))
        if (const auto recording = weak.lock()) recording->end(why, message);
    stream.reset();
    picture = {};
}

void SharedCamera::fail(Failure why) {
    closeStream(EndedBy::Lost, why.message);
    if (!failure) failure = std::move(why);
}

void SharedCamera::identify() {
    if (!stream) return;
    if (std::string known = stream->state().device; !known.empty()) device.id = std::move(known);
}

bool SharedCamera::differ(const Wish& a, const Wish& b) const {
    if (device.formats.empty()) return a != b;
    return chooseFormat(device.formats, a) != chooseFormat(device.formats, b);
}

void SharedCamera::open() {
    // Off first: a device is open once.
    closeStream(EndedBy::Changed, "the camera was turned on again for another size or rate");
    opened = wishOf(*users.front());
    openedAt = clockTime();
    stream = cameras().backend->open(device, opened);
    requestFrame();
}

void SharedCamera::follow() {
    if (failure || users.empty()) return;
    if (!cameras().backend) return fail({.problem = Problem::Unplugged, .message = "there is no camera"});
    if (!cameras().foreground) return;
    if (!stream || differ(wishOf(*users.front()), opened)) open();
}

CameraUse::CameraUse(const Device& device, const Wish& wish) : m_camera{nullptr}, m_wish{wish} {
    auto& inUse = cameras().inUse;
    for (const auto& camera : inUse)
        camera->identify();
    const auto it =
        std::ranges::find_if(inUse, [&](const auto& c) { return c->device.id == device.id && !c->failure; });
    if (it == inUse.end()) {
        inUse.push_back(std::make_unique<SharedCamera>());
        m_camera = inUse.back().get();
        m_camera->device = device;
    } else {
        m_camera = it->get();
    }
    m_camera->users.push_back(this);
    m_camera->follow();
}

CameraUse::~CameraUse() {
    std::erase(m_camera->users, this);
    if (m_camera->users.empty())
        std::erase_if(cameras().inUse, [this](const auto& c) { return c.get() == m_camera; });
    else
        m_camera->follow();
}

void CameraUse::setWish(const Wish& wish) {
    if (wish == m_wish) return;
    m_wish = wish;
    m_camera->follow();
}

Stream::State CameraUse::state() const {
    SharedCamera& camera = *m_camera;
    Stream::State state;
    if (camera.stream) state = camera.stream->state();
    if (state.status == Stream::Status::Failed) camera.fail(state.failure);
    if (state.status == Stream::Status::Asking) camera.openedAt = clockTime(); // the user takes as long as they like
    if (camera.stream && state.status == Stream::Status::Starting) {
        const double left = camera.openedAt + firstPictureWait - clockTime();
        if (left <= 0)
            camera.fail({.message = "the camera gives no pictures"});
        else
            requestFrameAfter(left);
    }
    if (camera.failure) state = {.status = Stream::Status::Failed, .failure = *camera.failure};
    return state;
}

video::MovingPicture CameraUse::present(int maxTextureSize) {
    SharedCamera& camera = *m_camera;
    if (!camera.stream) return {};
    // Once in a frame: the elements after the first would find the picture taken, and draw what isn't uploaded yet.
    if (const int frame = ImGui::GetFrameCount(); camera.presentedIn != frame) {
        camera.presentedIn = frame;
        camera.picture = camera.stream->present(maxTextureSize);
    }
    return camera.picture;
}

std::expected<video::ShownPicture, std::string> CameraUse::capture() const {
    if (!m_camera->stream) return std::unexpected{std::string{video::noPictureYet}};
    return m_camera->stream->capture();
}

std::string CameraUse::cannotRecord() const {
    return m_camera->stream ? m_camera->stream->cannotRecord() : std::string{video::noPictureYet};
}

std::expected<std::shared_ptr<Recording>, std::string> CameraUse::record(RecordingPlan plan) {
    if (!m_camera->stream) return std::unexpected{std::string{video::noPictureYet}};
    auto started = m_camera->stream->record(std::move(plan));
    if (started) {
        std::erase_if(m_camera->recordings, [](const auto& weak) { return weak.expired(); });
        m_camera->recordings.push_back(*started);
    }
    return started;
}

const std::string& CameraUse::id() const {
    m_camera->identify();
    return m_camera->device.id;
}

void setBackend(std::unique_ptr<Backend> backend) {
    Cameras& all = cameras();
    for (const auto& camera : all.inUse)
        camera->fail({.problem = Problem::Unplugged, .message = "there is no camera"});
    if (all.backend) all.backend->shutdown();
    all.backend = std::move(backend);
    all.watching = false;
    if (all.devices) ++all.version;
    all.devices.reset();
    requestFrame();
}

std::string unsupported() { return cameras().backend ? cameras().backend->unsupported() : std::string{}; }

const std::vector<Device>* devices() {
    Cameras& all = cameras();
    if (!std::exchange(all.watching, true)) {
        if (all.backend && all.backend->unsupported().empty()) {
            all.backend->watch([](std::vector<Device> found) {
                Cameras& now = cameras();
                if (now.devices == found) return;
                now.devices = std::move(found);
                ++now.version;
                requestFrame();
            });
        } else {
            all.devices.emplace();
            ++all.version;
        }
    }
    return all.devices ? &*all.devices : nullptr;
}

std::uint64_t devicesVersion() { return cameras().version; }

void setForeground(bool foreground) {
    Cameras& all = cameras();
    if (foreground == all.foreground) return;
    all.foreground = foreground;
    for (const auto& camera : all.inUse) {
        if (foreground) {
            camera->follow();
        } else {
            camera->closeStream(EndedBy::Off, "the app left the foreground");
        }
    }
    if (all.backend) all.backend->setForeground(foreground);
}

bool foreground() { return cameras().foreground; }

std::size_t camerasOn() {
    return static_cast<std::size_t>(std::ranges::count_if(cameras().inUse, [](const auto& c) { return !!c->stream; }));
}

} // namespace imlui::camera
