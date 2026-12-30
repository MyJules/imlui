// A browser's cameras: web/camera.lib.js has the browser open one (getUserMedia) and play it in a <video> element
// nobody sees, whose picture is a WebGL texture of the app's context, as a video's is: no pixel comes to the app. Here
// is the app's side: the list, what a camera's state is, and the frames asked for.
//
// The browser asks its user when a camera is opened, and names the cameras only once one is allowed. Until then there
// is one, "Camera 1" with the id "default"; opened, it turns out to be another (Stream::State::device).
module;

#include <emscripten/emscripten.h>
#include <stdint.h>

// web/camera.lib.js. The strings are to free().
extern "C" {
/// Why a page has no cameras here; "": it may have some.
char* imlui_web_camera_unsupported();
void imlui_web_camera_watch();
void imlui_web_camera_unwatch();
/// Three lines for each camera: its id, its name, and "front", "back" or "".
char* imlui_web_camera_list();
/// The camera's number, from 1. `facing`: "user", "environment" or "", for the id "default".
int imlui_web_camera_open(const char* id, const char* facing, int width, int height, double frameRate);
void imlui_web_camera_close(int camera);
/// Fills `numbers` (Numbers) and returns a Stream::Status.
int imlui_web_camera_state(int camera, double* numbers);
/// Controls: `focusing` 0: it focuses and measures by itself, else on that point.
void imlui_web_camera_control(int camera, double zoom, bool light, double exposure, int focusing, double x, double y);
/// The id of the one it turned out to be.
char* imlui_web_camera_device(int camera);
char* imlui_web_camera_error(int camera);
/// Whether the browser says when a new picture is there.
bool imlui_web_camera_tells_pictures(int camera);
/// The GL texture with the newest picture; 0 without one.
uint32_t imlui_web_camera_picture(int camera, int maxTextureSize);
/// The width and height of the picture in that texture; 0, 0 without one.
void imlui_web_camera_picture_size(int camera, int* size);
/// Its pixels, RGBA. False when the browser doesn't give them.
bool imlui_web_camera_picture_read(int camera, uint8_t* pixels);
/// The time of the picture it is at, on a clock of its own.
double imlui_web_camera_picture_time(int camera);
/// That picture, made `width` x `height` large, RGBA. False when the browser doesn't give it.
bool imlui_web_camera_picture_small(int camera, int width, int height, uint8_t* pixels);
}

module imlui.features.camera.backends.gui.platform;

import std;

import imgui;
import imlui.features.audio.capture_clock;
import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.camera.formats;
import imlui.features.camera.frame_receiver;
import imlui.features.camera.recording;
import imlui.features.video.frame;
import imlui.features.video.picture;
import imlui.features.video.picture_draw;
import imlui.runtime.frame_request;

namespace imlui::camera::backends::gui {

namespace {

struct Numbers {
    double width = 0;
    double height = 0;
    double frameRate = 0;
    double problem = 0; ///< camera.lib.js's fail(): 1 Failed, 2 Busy, 3 Unplugged, 4 Denied
    double known = 0;   ///< 1: imlui_web_camera_device() tells
    double minZoom = 1; ///< Abilities
    double maxZoom = 1;
    double light = 0;
    double focus = 0;
    double lit = 0; ///< Exposure's
    double meter = 0; ///< Abilities again
    double minExposure = 0;
    double maxExposure = 0;
};

/// How often its next picture is looked for, in a browser that doesn't tell of it.
constexpr double pictureInterval = 1.0 / 30;

std::string taken(char* text) {
    const std::unique_ptr<char, decltype(&std::free)> own{text, &std::free};
    return own.get();
}

class WebStream final : public Stream {
public:
    WebStream(const Device& device, const Wish& wish);
    ~WebStream() override { imlui_web_camera_close(m_camera); }

    [[nodiscard]] State state() const override;
    video::MovingPicture present(int maxTextureSize) override;
    [[nodiscard]] std::expected<video::ShownPicture, std::string> capture() const override;
    void control(const Controls& controls) override {
        const PicturePoint at = controls.focus.value_or(PicturePoint{});
        imlui_web_camera_control(m_camera, controls.zoom, controls.light, controls.exposure,
                                 controls.focus ? controls.focusing : 0, double{at.x}, double{at.y});
    }
    [[nodiscard]] std::string cannotRecord() const override {
        return streamRecorder() ? streamRecorder()->cannotRecord() : Stream::cannotRecord();
    }
    [[nodiscard]] std::expected<std::shared_ptr<Recording>, std::string> record(RecordingPlan plan) override {
        if (!streamRecorder()) return std::unexpected{cannotRecord()};
        const State now = state();
        return streamRecorder()->record({.number = m_camera,
                                         .width = now.width,
                                         .height = now.height,
                                         .frameRate = now.frameRate,
                                         .zooms = now.abilities.maxZoom > 1},
                                        std::move(plan));
    }
    void listen(std::shared_ptr<PictureTap> tap) override { m_taps.push_back(std::move(tap)); }

private:
    /// Reads a new picture back for those that want it.
    void giveListeners();

    int m_camera;
    std::vector<std::shared_ptr<PictureTap>> m_taps;
    double m_given = -1;                ///< the time of the last picture they were asked about
    std::vector<std::uint8_t> m_pixels; ///< read back
    mutable std::string m_device; ///< asked for once it is known
};

WebStream::WebStream(const Device& device, const Wish& wish) {
    const bool sized = wish.width > 0 && wish.height > 0; // as chooseFormat() takes a wish
    const char* const facing = device.facing == Facing::Front  ? "user"
                               : device.facing == Facing::Back ? "environment"
                                                               : "";
    m_camera = imlui_web_camera_open(device.id.c_str(), facing, sized ? wish.width : usualFormat.width,
                                     sized ? wish.height : usualFormat.height,
                                     wish.frameRate > 0 ? wish.frameRate : usualFormat.frameRate);
}

Stream::State WebStream::state() const {
    Numbers numbers;
    State state{.status = static_cast<Status>(imlui_web_camera_state(m_camera, &numbers.width))};
    if (m_device.empty() && numbers.known != 0) m_device = taken(imlui_web_camera_device(m_camera));
    state.device = m_device;
    if (state.status == Status::Failed) {
        constexpr std::array problems{Problem::Failed, Problem::Failed, Problem::Busy, Problem::Unplugged,
                                      Problem::Denied};
        state.failure = {.problem = problems.at(static_cast<std::size_t>(numbers.problem)),
                         .message = taken(imlui_web_camera_error(m_camera))};
    } else if (state.status == Status::Running) {
        state.width = static_cast<int>(numbers.width);
        state.height = static_cast<int>(numbers.height);
        state.frameRate = numbers.frameRate;
        state.abilities = {.minZoom = numbers.minZoom,
                           .maxZoom = numbers.maxZoom,
                           .light = numbers.light != 0,
                           .focus = numbers.focus != 0,
                           .meter = numbers.meter != 0,
                           .minExposure = numbers.minExposure,
                           .maxExposure = numbers.maxExposure};
        state.exposure.lit = numbers.lit != 0; // how dark it is a browser doesn't say
    }
    return state;
}

/// From the browser's <video>, not from the texture: it makes the picture small before it is read, so a listener that
/// wants few pixels costs few.
void WebStream::giveListeners() {
    std::erase_if(m_taps, [](const auto& tap) { return tap->over(); });
    if (m_taps.empty()) return;
    const double at = imlui_web_camera_picture_time(m_camera);
    if (at == std::exchange(m_given, at)) return;
    const State now = state();
    if (now.status != Status::Running || now.width <= 0 || now.height <= 0) return;
    const double came = audio::captureNow();
    for (const auto& tap : m_taps) {
        const std::optional<int> longest = tap->due(came);
        if (!longest) continue;
        const int by = reductionFor(now.width, now.height, *longest);
        video::Frame frame{.width = now.width / by, .height = now.height / by, .layout = video::PixelLayout::Rgba};
        m_pixels.resize(video::rgbaBytes(frame.width, frame.height));
        if (!imlui_web_camera_picture_small(m_camera, frame.width, frame.height, m_pixels.data())) continue;
        frame.planes[0] = {.data = m_pixels.data(), .stride = std::ptrdiff_t{frame.width} * 4};
        (void)tap->frame(frame, came); // one that is over goes next time
    }
}

video::MovingPicture WebStream::present(int maxTextureSize) {
    if (!m_taps.empty()) giveListeners();
    if (!imlui_web_camera_tells_pictures(m_camera)) requestFrameAfter(pictureInterval);
    const std::uint32_t texture = imlui_web_camera_picture(m_camera, maxTextureSize);
    if (texture == 0) return {};
    return {.texture = ImTextureRef{static_cast<ImTextureID>(texture)}, .shown = true}; // upright, and RGB
}

/// From the texture, which is what is on screen; the first picture is put there for it. The browser turned it upright.
std::expected<video::ShownPicture, std::string> WebStream::capture() const {
    std::array<int, 2> size{};
    imlui_web_camera_picture_size(m_camera, size.data());
    if (size[0] <= 0) {
        (void)imlui_web_camera_picture(m_camera, 0);
        imlui_web_camera_picture_size(m_camera, size.data());
    }
    const auto [width, height] = size;
    if (width <= 0 || height <= 0) return std::unexpected{std::string{video::noPictureYet}};
    video::ShownPicture shown{.width = width, .height = height, .shownWidth = width, .shownHeight = height};
    shown.pixels.resize(video::rgbaBytes(width, height));
    if (!imlui_web_camera_picture_read(m_camera, shown.pixels.data()))
        return std::unexpected{std::string{"the browser doesn't give the picture's pixels"}};
    return shown;
}

/// Whom to tell of the cameras: the browser calls back into the program, not into an object.
std::function<void(std::vector<Device>)>& listener() {
    static std::function<void(std::vector<Device>)> told;
    return told;
}

class WebBackend final : public Backend {
public:
    std::string unsupported() const override { return m_unsupported; }
    void watch(std::function<void(std::vector<Device>)> found) override {
        listener() = std::move(found);
        imlui_web_camera_watch();
    }
    std::unique_ptr<Stream> open(const Device& device, const Wish& wish) override {
        return std::make_unique<WebStream>(device, wish);
    }
    void shutdown() override {
        imlui_web_camera_unwatch();
        listener() = {};
    }

private:
    std::string m_unsupported = taken(imlui_web_camera_unsupported());
};

} // namespace

std::unique_ptr<Backend> platformBackend() { return std::make_unique<WebBackend>(); }

} // namespace imlui::camera::backends::gui

// Called by web/camera.lib.js.

/// Something is new about a camera.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_camera_changed() { imlui::requestFrame(); }

/// imlui_web_camera_list() has another list.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_camera_listed() {
    using namespace imlui::camera;
    std::istringstream lines{backends::gui::taken(imlui_web_camera_list())};
    std::vector<Device> devices;
    Device device;
    for (std::string facing;
         std::getline(lines, device.id) && std::getline(lines, device.name) && std::getline(lines, facing);
         devices.push_back(device))
        device.facing = facing == "front" ? Facing::Front : facing == "back" ? Facing::Back : Facing::Unknown;
    if (const auto& told = backends::gui::listener()) told(std::move(devices));
    imlui::requestFrame(); // the same list may come with a camera's name
}

/// Somebody sees the page, or nobody does any more: another tab, a minimized window.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_camera_seen(bool on) { imlui::camera::setForeground(on); }
