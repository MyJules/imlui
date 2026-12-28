// Windows' and Linux' cameras: SDL's drivers (external/imlui_sdl_camera.c), run by a DriverBackend. That another camera
// was plugged in comes from the system: SDL's drivers don't tell it (on Windows), or only through libudev (on Linux).
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cfgmgr32.h>
#else
#include <errno.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>
#endif

#include "imlui_sdl_camera.h"

module imlui.features.camera.backends.gui.platform;

import std;

import imlui.features.camera.backend;
import imlui.features.camera.driver_backend;
import imlui.features.camera.formats;
import imlui.features.camera.raw_picture;
import imlui.features.video.frame;
import imlui.log;

namespace imlui::camera::backends::gui {

namespace {

/// A camera says that it came before it can be opened, and several times over: the list is read once it is quiet.
constexpr std::chrono::milliseconds settleTime{300};

/// Tells that devices came or went.
class DeviceWatch {
public:
    DeviceWatch();
    ~DeviceWatch();
    DeviceWatch(const DeviceWatch&) = delete;
    DeviceWatch& operator=(const DeviceWatch&) = delete;

    /// Waits for a change, and until it is over. False: stopped, or the system tells none.
    bool wait();
    void stop();

private:
#if defined(_WIN32)
    static DWORD CALLBACK changed(HCMNOTIFICATION, void* self, CM_NOTIFY_ACTION, CM_NOTIFY_EVENT_DATA*, DWORD);

    std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_changed = false;
    bool m_stopped = false;
    HCMNOTIFICATION m_registration = nullptr;
#else
    int m_folder = -1; ///< inotify's, of /dev
    int m_stop = -1;   ///< an eventfd
#endif
};

#if defined(_WIN32)

/// KSCATEGORY_CAPTURE: the interface every camera's driver has.
constexpr GUID captureInterface{0x65E8773D, 0x8F56, 0x11D0, {0xA3, 0xB9, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96}};

DeviceWatch::DeviceWatch() {
    CM_NOTIFY_FILTER filter{};
    filter.cbSize = sizeof(filter);
    filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    filter.u.DeviceInterface.ClassGuid = captureInterface;
    if (CM_Register_Notification(&filter, this, &DeviceWatch::changed, &m_registration) != CR_SUCCESS)
        m_registration = nullptr;
}
DeviceWatch::~DeviceWatch() {
    if (m_registration) CM_Unregister_Notification(m_registration); // waits for a callback that runs
}
DWORD CALLBACK DeviceWatch::changed(HCMNOTIFICATION, void* self, CM_NOTIFY_ACTION, CM_NOTIFY_EVENT_DATA*, DWORD) {
    auto& watch = *static_cast<DeviceWatch*>(self);
    {
        const std::scoped_lock lock{watch.m_mutex};
        watch.m_changed = true;
    }
    watch.m_wake.notify_all();
    return ERROR_SUCCESS;
}
bool DeviceWatch::wait() {
    std::unique_lock lock{m_mutex};
    m_wake.wait(lock, [this] { return m_changed || m_stopped; });
    while (!m_stopped && std::exchange(m_changed, false))
        m_wake.wait_for(lock, settleTime, [this] { return m_changed || m_stopped; });
    return !m_stopped;
}
void DeviceWatch::stop() {
    {
        const std::scoped_lock lock{m_mutex};
        m_stopped = true;
    }
    m_wake.notify_all();
}

#else

DeviceWatch::DeviceWatch() : m_folder{inotify_init1(IN_CLOEXEC | IN_NONBLOCK)}, m_stop{eventfd(0, EFD_CLOEXEC)} {
    // The attributes too: a new device's file gets its rights a moment after it is made.
    if (m_folder >= 0) inotify_add_watch(m_folder, "/dev", IN_CREATE | IN_DELETE | IN_ATTRIB);
}
DeviceWatch::~DeviceWatch() {
    if (m_folder >= 0) close(m_folder);
    if (m_stop >= 0) close(m_stop);
}
bool DeviceWatch::wait() {
    if (m_stop < 0) return false;
    bool changed = false;
    while (true) {
        std::array<pollfd, 2> waits{
            {{.fd = m_stop, .events = POLLIN, .revents = 0}, {.fd = m_folder, .events = POLLIN, .revents = 0}}};
        const int ready = poll(waits.data(), waits.size(), changed ? static_cast<int>(settleTime.count()) : -1);
        if (ready < 0 && errno != EINTR) return false;
        if (waits[0].revents != 0) return false;
        if (ready == 0) return true; // quiet since the last change
        if (ready < 0 || waits[1].revents == 0) continue;
        alignas(inotify_event) std::array<char, 4096> events; // NOLINT(cppcoreguidelines-pro-type-member-init)
        for (ssize_t bytes = 0; (bytes = read(m_folder, events.data(), events.size())) > 0;) {
            for (ssize_t at = 0; at < bytes;) {
                const auto* const event = reinterpret_cast<const inotify_event*>(events.data() + at);
                if (event->len > 0 && std::string_view{event->name}.starts_with("video")) changed = true;
                at += static_cast<ssize_t>(sizeof(inotify_event)) + event->len;
            }
        }
    }
}
void DeviceWatch::stop() {
    const std::uint64_t one = 1;
    (void)!write(m_stop, &one, sizeof(one));
}

#endif

Problem problemOf(imlui_camera_problem problem) {
    switch (problem) {
    case IMLUI_CAMERA_BUSY: return Problem::Busy;
    case IMLUI_CAMERA_UNPLUGGED: return Problem::Unplugged;
    case IMLUI_CAMERA_DENIED: return Problem::Denied;
    case IMLUI_CAMERA_FAILED: break;
    }
    return Problem::Failed;
}

/// What the user can do something with; the system's own words go to the log.
Failure failureOf(imlui_camera_problem problem) {
    const std::string_view said = imlui_camera_error();
    Failure failure{.problem = problemOf(problem)};
    switch (failure.problem) {
    case Problem::Busy: failure.message = "another app uses the camera"; break;
    case Problem::Unplugged: failure.message = "the camera was unplugged"; break;
    case Problem::Denied: failure.message = "the system doesn't allow the camera"; break;
    case Problem::Failed:
        failure.message = said.empty() ? "the camera failed" : std::format("the camera failed: {}", said);
    }
    log::debug("camera: {} ({})", failure.message, said);
    return failure;
}

RawLayout layoutOf(imlui_camera_layout layout) {
    switch (layout) {
    case IMLUI_CAMERA_NV12: return RawLayout::Nv12;
    case IMLUI_CAMERA_I420: return RawLayout::I420;
    case IMLUI_CAMERA_YV12: return RawLayout::Yv12;
    case IMLUI_CAMERA_YUY2: return RawLayout::Yuy2;
    case IMLUI_CAMERA_RGBX: return RawLayout::Rgba;
    case IMLUI_CAMERA_MJPG: break;
    }
    return RawLayout::MotionJpeg;
}

Format formatOf(const imlui_camera_format& format) {
    const double rate =
        format.rate_denominator > 0 ? static_cast<double>(format.rate_numerator) / format.rate_denominator : 0.0;
    return {.width = format.width, .height = format.height, .frameRate = rate};
}

class SdlReader final : public Reader {
public:
    SdlReader(std::string id, std::vector<imlui_camera_format> formats)
        : m_id{std::move(id)}, m_formats{std::move(formats)} {}
    ~SdlReader() override {
        imlui_camera_close(m_camera);
        imlui_camera_thread_done();
    }

    std::expected<double, Failure> open(const Wish& wish) override;
    std::expected<void, Failure> read(const std::function<void(const video::Frame&)>& take) override;
    void cancel() override {
        const std::scoped_lock lock{m_mutex};
        m_cancelled = true;
        if (m_camera) imlui_camera_cancel(m_camera);
    }

private:
    std::string m_id;
    std::vector<imlui_camera_format> m_formats;
    std::mutex m_mutex; ///< for cancel()
    bool m_cancelled = false;
    imlui_camera* m_camera = nullptr;
    imlui_camera_format m_format{};
    std::optional<std::uint64_t> m_firstTime;
};

std::expected<double, Failure> SdlReader::open(const Wish& wish) {
    // The same size and rate often comes both ways: as it is before a JPEG, which costs its decoding and some detail.
    std::ranges::stable_partition(m_formats, [](const auto& f) { return f.layout != IMLUI_CAMERA_MJPG; });
    std::vector<Format> formats{std::from_range, m_formats | std::views::transform(formatOf)};
    const std::optional<std::size_t> chosen = chooseFormat(formats, wish);
    if (!chosen) return std::unexpected{Failure{.message = "the camera has no format imlui knows"}};
    m_format = m_formats[*chosen];
    imlui_camera_problem problem = IMLUI_CAMERA_FAILED;
    imlui_camera* const camera = imlui_camera_open(m_id.c_str(), &m_format, &problem);
    if (!camera) return std::unexpected{failureOf(problem)};
    const std::scoped_lock lock{m_mutex};
    m_camera = camera;
    if (m_cancelled) imlui_camera_cancel(m_camera);
    return formats[*chosen].frameRate;
}

std::expected<void, Failure> SdlReader::read(const std::function<void(const video::Frame&)>& take) {
    imlui_camera_picture picture{};
    imlui_camera_problem problem = IMLUI_CAMERA_FAILED;
    const int got = imlui_camera_read(m_camera, &picture, &problem);
    if (got < 0) return std::unexpected{failureOf(problem)};
    if (got == 0) return {};
    if (!m_firstTime) m_firstTime = picture.time_ns;
    const video::ColorSpec color{.matrix = m_format.matrix == 601    ? video::ColorMatrix::Bt601
                                           : m_format.matrix == 2020 ? video::ColorMatrix::Bt2020
                                                                     : video::ColorMatrix::Bt709,
                                 .fullRange = m_format.full_range};
    const auto frame = frameOf({.time = static_cast<double>(picture.time_ns - *m_firstTime) * 1e-9,
                                .width = m_format.width,
                                .height = m_format.height,
                                .layout = layoutOf(m_format.layout),
                                .bytes = {static_cast<const std::byte*>(picture.pixels), picture.bytes},
                                .stride = picture.pitch,
                                .color = color});
    if (frame) take(*frame); // else a damaged one: the next is better
    imlui_camera_release(m_camera);
    return {};
}

class SdlDriver final : public Driver {
public:
    std::vector<Device> list() override;
    bool waitForChange() override {
        if (m_watch.wait()) return true;
        imlui_cameras_forget(); // the list's thread ends
        imlui_camera_thread_done();
        return false;
    }
    void stop() override { m_watch.stop(); }
    std::unique_ptr<Reader> reader(const std::string& id) override;

private:
    DeviceWatch m_watch; ///< from before the first list(), so nothing is missed
    std::mutex m_mutex;
    std::map<std::string, std::vector<imlui_camera_format>, std::less<>> m_formats; ///< under the mutex
};

std::vector<Device> SdlDriver::list() {
    struct Found {
        std::vector<Device> devices;
        std::map<std::string, std::vector<imlui_camera_format>, std::less<>> formats;
    } found;
    const auto add = [](void* user, const char* id, const char* name, const imlui_camera_format* formats, int count) {
        auto& all = *static_cast<Found*>(user);
        const std::span<const imlui_camera_format> own{formats, static_cast<std::size_t>(count)};
        if (own.empty()) {
            log::warn("camera: '{}' has no format imlui knows", name);
            return;
        }
        all.devices.push_back(
            {.id = id, .name = name, .formats = listed({std::from_range, own | std::views::transform(formatOf)})});
        all.formats.insert_or_assign(id, std::vector<imlui_camera_format>{std::from_range, own});
    };
    if (!imlui_cameras_list(add, &found))
        log::warn("camera: the system has no camera support ({})", imlui_camera_error());
    const std::scoped_lock lock{m_mutex};
    m_formats = std::move(found.formats);
    return std::move(found.devices);
}

std::unique_ptr<Reader> SdlDriver::reader(const std::string& id) {
    const std::scoped_lock lock{m_mutex};
    const auto it = m_formats.find(id);
    if (it == m_formats.end()) return nullptr;
    return std::make_unique<SdlReader>(id, it->second);
}

} // namespace

std::unique_ptr<Backend> platformBackend() { return driverBackend(std::make_shared<SdlDriver>()); }

} // namespace imlui::camera::backends::gui
