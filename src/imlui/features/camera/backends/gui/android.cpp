// Android's cameras, through the NDK's camera API (camera2), run by a DriverBackend: turning a camera on and off takes
// the calling thread up to a second, so each has a thread of its own, on which its pictures are also taken over. The
// NDK's callbacks come on threads of the system's and only leave a note for it.
//
// Some still come after they were taken back: those of the camera manager, whose thread is the process's and goes on
// with what it was told before (turning a camera off tells it something), and on Android 10 an image reader's. They
// have a CallbackContext. Closing a camera ends the thread of its other callbacks and waits for it.
//
// Opened for photos of its own as well, a camera has a second reader in its session, of JPEGs in a size as large as it
// has them, and is asked for one with a still capture among the pictures, which go on.
//
// A picture comes into memory (AImageReader, YUV_420_888) and goes back at once, its planes copied by the sink. Its
// turn is worked out for each one, so it follows the phone while the camera runs. The NDK doesn't tell how the screen
// is turned: that is the one thing asked of Java.
//
// Android gives a camera to the app that is more important to the user and takes it from the other. The one it was
// taken from doesn't take it back while the other has it, or two apps side by side would do so in turns.
module;

#include <SDL3/SDL_system.h>
#include <camera/NdkCameraManager.h>
#include <jni.h>
#include <media/NdkImageReader.h>

module imlui.features.camera.backends.gui.platform;

import std;

import imlui.features.camera.backend;
import imlui.features.camera.callback_context;
import imlui.features.camera.driver_backend;
import imlui.features.camera.formats;
import imlui.features.camera.phone_camera;
import imlui.features.video.frame;
import imlui.log;

namespace imlui::camera::backends::gui {

namespace {

/// The system tells of several changes one after the other: the list is read once it is quiet.
constexpr std::chrono::milliseconds settleTime{200};
/// When the cameras are looked for again after Android couldn't tell all about them: its camera service ended, and
/// nothing says that it is there again.
constexpr std::chrono::seconds lookAgainAfter{2};
/// The weight of the one area to focus on and to measure (of 0 to 1000): more than none.
constexpr std::int32_t areaWeight = 1000;
/// The pictures in memory: one being copied, one waiting, one being filled.
constexpr std::int32_t picturesInMemory = 3;
/// The photos in memory: they are taken one after the other.
constexpr std::int32_t photosInMemory = 1;
/// How well a photo is encoded (of 100): it is decoded again.
constexpr std::uint8_t photoQuality = 95;
/// A camera that gives no photo this long after it was asked for one won't.
constexpr std::chrono::seconds photoWait{10};

struct NdkDeleter {
    void operator()(ACameraManager* p) const { ACameraManager_delete(p); }
    void operator()(ACameraIdList* p) const { ACameraManager_deleteCameraIdList(p); }
    void operator()(ACameraMetadata* p) const { ACameraMetadata_free(p); }
    void operator()(ACameraDevice* p) const { (void)ACameraDevice_close(p); }
    void operator()(ACameraCaptureSession* p) const { ACameraCaptureSession_close(p); }
    void operator()(ACaptureRequest* p) const { ACaptureRequest_free(p); }
    void operator()(ACameraOutputTarget* p) const { ACameraOutputTarget_free(p); }
    void operator()(ACaptureSessionOutput* p) const { ACaptureSessionOutput_free(p); }
    void operator()(ACaptureSessionOutputContainer* p) const { ACaptureSessionOutputContainer_free(p); }
    void operator()(AImageReader* p) const { AImageReader_delete(p); }
    void operator()(AImage* p) const { AImage_delete(p); }
};
template <class T>
using Ndk = std::unique_ptr<T, NdkDeleter>;

/// `make(&out)`'s object, or why there is none.
template <class T, class Status, class Make>
Status makeNdk(Ndk<T>& to, Make&& make) {
    T* made = nullptr;
    const Status status = make(&made);
    to.reset(made);
    return status;
}

Failure failureOf(camera_status_t status) {
    switch (status) {
    case ACAMERA_ERROR_CAMERA_IN_USE: return {.problem = Problem::Busy, .message = "another app has the camera"};
    case ACAMERA_ERROR_MAX_CAMERA_IN_USE:
        return {.problem = Problem::Busy, .message = "as many cameras are on as the device can have on at once"};
    case ACAMERA_ERROR_CAMERA_DISCONNECTED: return {.problem = Problem::Unplugged, .message = "the camera is gone"};
    case ACAMERA_ERROR_CAMERA_DISABLED:
        return {.problem = Problem::Denied, .message = "the device's settings don't allow the camera"};
    case ACAMERA_ERROR_PERMISSION_DENIED: return {.problem = Problem::Denied, .message = "the camera isn't allowed"};
    case ACAMERA_ERROR_CAMERA_SERVICE: return {.message = "Android's camera service failed"};
    case ACAMERA_ERROR_CAMERA_DEVICE: return {.message = "the camera failed"};
    case ACAMERA_ERROR_STREAM_CONFIGURE_FAIL: return {.message = "the camera refuses this size"};
    default: return {.message = std::format("the camera can't be turned on (Android's error {})", int{status})};
    }
}

/// What an open camera's onError tells.
Failure failureOfDevice(int error) {
    switch (error) {
    case ERROR_CAMERA_IN_USE: return failureOf(ACAMERA_ERROR_CAMERA_IN_USE);
    case ERROR_MAX_CAMERAS_IN_USE: return failureOf(ACAMERA_ERROR_MAX_CAMERA_IN_USE);
    case ERROR_CAMERA_DISABLED: return failureOf(ACAMERA_ERROR_CAMERA_DISABLED);
    case ERROR_CAMERA_SERVICE: return failureOf(ACAMERA_ERROR_CAMERA_SERVICE);
    default: return failureOf(ACAMERA_ERROR_CAMERA_DEVICE);
    }
}

/// A camera as Android describes it.
struct Description {
    Facing facing = Facing::Unknown;
    int sensorTurn = 0;
    std::vector<RateRange> ranges;
    std::vector<Format> formats;
    std::vector<PhoneSize> photos; ///< the sizes of its own
    Abilities abilities;
    bool zoomsByRatio = false; ///< Android 11's way, which may choose among lenses; else by the part of the sensor read
    ExposureSteps exposure;
    SensorArea sensor;
};

/// The numbers of an entry, none where there is no such entry.
std::span<const std::int32_t> numbers(const ACameraMetadata* data, std::uint32_t tag) {
    ACameraMetadata_const_entry entry{};
    if (ACameraMetadata_getConstEntry(data, tag, &entry) != ACAMERA_OK) return {};
    return {entry.data.i32, entry.count};
}

/// What it can do besides pictures.
void describeAbilities(const ACameraMetadata* data, Description& camera) {
    ACameraMetadata_const_entry entry{};
    const auto has = [&](std::uint32_t tag, std::uint32_t count) {
        return ACameraMetadata_getConstEntry(data, tag, &entry) == ACAMERA_OK && entry.count >= count;
    };
    // The left and top edges, the width and the height.
    if (const auto s = numbers(data, ACAMERA_SENSOR_INFO_ACTIVE_ARRAY_SIZE); s.size() >= 4)
        camera.sensor = {.left = s[0], .top = s[1], .right = s[0] + s[2], .bottom = s[1] + s[3]};
    const bool measured = camera.sensor.right > camera.sensor.left && camera.sensor.bottom > camera.sensor.top;
    Abilities& can = camera.abilities;
    if (has(ACAMERA_CONTROL_ZOOM_RATIO_RANGE, 2)) {
        camera.zoomsByRatio = true;
        can.minZoom = double{entry.data.f[0]};
        can.maxZoom = double{entry.data.f[1]};
    } else if (measured && has(ACAMERA_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, 1)) {
        can.maxZoom = double{entry.data.f[0]};
    }
    can.light = has(ACAMERA_FLASH_INFO_AVAILABLE, 1) && entry.data.u8[0] == ACAMERA_FLASH_INFO_AVAILABLE_TRUE;
    // How many areas at most, for the light, the white and the focus.
    const auto areas = numbers(data, ACAMERA_CONTROL_MAX_REGIONS);
    can.meter = measured && areas.size() >= 3 && areas[0] > 0;
    can.focus = measured && areas.size() >= 3 && areas[2] > 0 && has(ACAMERA_CONTROL_AF_AVAILABLE_MODES, 1) &&
                std::ranges::contains(std::span{entry.data.u8, entry.count}, ACAMERA_CONTROL_AF_MODE_AUTO);
    if (const auto range = numbers(data, ACAMERA_CONTROL_AE_COMPENSATION_RANGE);
        range.size() >= 2 && has(ACAMERA_CONTROL_AE_COMPENSATION_STEP, 1) && entry.data.r[0].denominator != 0)
        camera.exposure = {.least = range[0],
                           .most = range[1],
                           .step = double(entry.data.r[0].numerator) / entry.data.r[0].denominator};
    describeExposure(camera.exposure, can);
}

/// The sizes of its pictures in memory in `format`, each with the shortest time from one to the next.
std::vector<PhoneSize> sizesOf(const ACameraMetadata* data, AIMAGE_FORMATS format) {
    std::vector<PhoneSize> sizes;
    // Four numbers each: the format, the width, the height, whether it goes in or out.
    const auto streams = numbers(data, ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS);
    for (std::size_t i = 0; i + 4 <= streams.size(); i += 4)
        if (streams[i] == format && streams[i + 3] == ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT)
            sizes.push_back({.width = streams[i + 1], .height = streams[i + 2]});
    // Also four: the format, the width, the height, nanoseconds.
    ACameraMetadata_const_entry times{};
    if (ACameraMetadata_getConstEntry(data, ACAMERA_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, &times) != ACAMERA_OK)
        return sizes;
    for (std::uint32_t i = 0; i + 4 <= times.count; i += 4) {
        const std::int64_t* const time = times.data.i64 + i;
        if (time[0] != format) continue;
        for (PhoneSize& size : sizes)
            if (size.width == time[1] && size.height == time[2]) size.shortest = static_cast<double>(time[3]) * 1e-9;
    }
    return sizes;
}

std::expected<Description, Failure> describe(ACameraManager* manager, const std::string& id) {
    Ndk<ACameraMetadata> data;
    if (const auto status = makeNdk<ACameraMetadata, camera_status_t>(
            data, [&](auto** out) { return ACameraManager_getCameraCharacteristics(manager, id.c_str(), out); });
        status != ACAMERA_OK) {
        // An id that is no more is a wrong parameter.
        return std::unexpected{
            failureOf(status == ACAMERA_ERROR_INVALID_PARAMETER ? ACAMERA_ERROR_CAMERA_DISCONNECTED : status)};
    }
    Description camera;
    ACameraMetadata_const_entry facing{};
    if (ACameraMetadata_getConstEntry(data.get(), ACAMERA_LENS_FACING, &facing) == ACAMERA_OK && facing.count > 0) {
        if (facing.data.u8[0] == ACAMERA_LENS_FACING_FRONT) camera.facing = Facing::Front;
        if (facing.data.u8[0] == ACAMERA_LENS_FACING_BACK) camera.facing = Facing::Back;
    }
    if (const auto turn = numbers(data.get(), ACAMERA_SENSOR_ORIENTATION); !turn.empty()) camera.sensorTurn = turn[0];
    const auto ranges = numbers(data.get(), ACAMERA_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES);
    for (std::size_t i = 0; i + 2 <= ranges.size(); i += 2)
        camera.ranges.push_back({.least = ranges[i], .most = ranges[i + 1]});
    camera.formats = listed(phoneFormats(sizesOf(data.get(), AIMAGE_FORMAT_YUV_420_888), camera.ranges));
    camera.photos = sizesOf(data.get(), AIMAGE_FORMAT_JPEG);
    describeAbilities(data.get(), camera);
    return camera;
}

/// How the screen's content is turned. On one thread, which SDL attaches to Java and detaches at its end.
class ScreenTurn {
public:
    ScreenTurn() : m_env{static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv())} {
        if (!m_env || m_env->PushLocalFrame(8) != 0) return;
        find();
        m_env->ExceptionClear();
        m_env->PopLocalFrame(nullptr);
    }
    ~ScreenTurn() {
        if (m_display) m_env->DeleteGlobalRef(m_display);
    }
    ScreenTurn(const ScreenTurn&) = delete;
    ScreenTurn& operator=(const ScreenTurn&) = delete;

    /// Degrees, as pictureTurn()'s `display`; 0 where it can't be asked (a program that is no app).
    [[nodiscard]] int degrees() const {
        if (!m_display) return 0;
        const jint quarters = m_env->CallIntMethod(m_display, m_getRotation); // Surface.ROTATION_...
        if (m_env->ExceptionCheck() == JNI_TRUE) {
            m_env->ExceptionClear();
            return 0;
        }
        return quarters * 90;
    }

private:
    /// Each step only after one that threw nothing: JNI allows no other call then.
    void find() {
        const auto failed = [this] { return m_env->ExceptionCheck() == JNI_TRUE; };
        auto* const activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!activity) return;
        jclass activityType = m_env->FindClass("android/app/Activity");
        if (failed()) return;
        jclass windowsType = m_env->FindClass("android/view/WindowManager");
        if (failed()) return;
        jclass displayType = m_env->FindClass("android/view/Display");
        if (failed()) return;
        jmethodID getWindows = m_env->GetMethodID(activityType, "getWindowManager", "()Landroid/view/WindowManager;");
        if (failed()) return;
        jmethodID getDisplay = m_env->GetMethodID(windowsType, "getDefaultDisplay", "()Landroid/view/Display;");
        if (failed()) return;
        m_getRotation = m_env->GetMethodID(displayType, "getRotation", "()I");
        if (failed()) return;
        jobject windows = m_env->CallObjectMethod(activity, getWindows);
        if (failed() || !windows) return;
        jobject display = m_env->CallObjectMethod(windows, getDisplay);
        if (failed() || !display) return;
        m_display = m_env->NewGlobalRef(display);
    }

    JNIEnv* m_env;
    jobject m_display = nullptr;
    jmethodID m_getRotation = nullptr;
};

/// The system's camera manager and what it tells of the cameras. Shared by the driver and the readers.
class Manager {
public:
    Manager() : m_manager{ACameraManager_create()} {
        m_callbacks.availabilityCallbacks = {.context = m_context.get(),
                                             .onCameraAvailable = &Manager::available,
                                             .onCameraUnavailable = &Manager::unavailable};
        m_callbacks.onCameraAccessPrioritiesChanged = &Manager::prioritiesChanged;
    }
    ~Manager() {
        if (m_listening) (void)ACameraManager_unregisterExtendedAvailabilityCallback(m_manager.get(), &m_callbacks);
    }
    Manager(const Manager&) = delete;
    Manager& operator=(const Manager&) = delete;

    [[nodiscard]] ACameraManager* get() const { return m_manager.get(); }

    /// Has the system tell what changes, from the first call on. On one thread.
    void listen() {
        if (std::exchange(m_listening, true)) return;
        if (const auto status = ACameraManager_registerExtendedAvailabilityCallback(m_manager.get(), &m_callbacks);
            status != ACAMERA_OK)
            log::warn("camera: Android doesn't tell when the cameras change (error {})", int{status});
    }

    [[nodiscard]] std::vector<std::string> ids() const {
        Ndk<ACameraIdList> list;
        if (const auto status = makeNdk<ACameraIdList, camera_status_t>(
                list, [&](auto** out) { return ACameraManager_getCameraIdList(m_manager.get(), out); });
            status != ACAMERA_OK || !list) {
            log::warn("camera: Android doesn't list the cameras (error {})", int{status});
            return {};
        }
        return {list->cameraIds, list->cameraIds + list->numCameras};
    }

    /// Waits until the list may have changed, or lookAgainAfter at most when it is `unsure`. False: stop() was called.
    bool waitForChange(bool unsure) {
        std::unique_lock lock{m_mutex};
        const auto told = [this] { return m_changed || m_stopped; };
        if (unsure)
            (void)m_wake.wait_for(lock, lookAgainAfter, told);
        else
            m_wake.wait(lock, told);
        while (!m_stopped && std::exchange(m_changed, false))
            (void)m_wake.wait_for(lock, settleTime, [this] { return m_changed || m_stopped; });
        return !m_stopped;
    }
    void stop() {
        {
            const std::scoped_lock lock{m_mutex};
            m_stopped = true;
        }
        m_wake.notify_all();
    }

    // ---- a camera that was taken from this app

    void wasTaken(const std::string& id) {
        const std::scoped_lock lock{m_mutex};
        m_taken.insert(id);
    }
    /// The app it was taken for still has it, and Android didn't say since that this could be different now.
    [[nodiscard]] bool isTaken(const std::string& id) {
        const std::scoped_lock lock{m_mutex};
        if (m_inUse.contains(id)) return m_taken.contains(id);
        m_taken.erase(id);
        return false;
    }

private:
    static void available(void* self, const char* id) {
        note(self, [id](Manager& m) { m.m_inUse.erase(id); });
    }
    /// It is on, in this app or another, or it is gone.
    static void unavailable(void* self, const char* id) {
        note(self, [id](Manager& m) { m.m_inUse.insert(id); });
    }
    static void prioritiesChanged(void* self) {
        note(self, [](Manager& m) { m.m_taken.clear(); });
    }
    template <class Change>
    static void note(void* self, Change change) {
        CallbackContext::use<Manager>(self, [&](Manager& m) {
            {
                const std::scoped_lock lock{m.m_mutex};
                change(m);
                m.m_changed = true;
            }
            m.m_wake.notify_all();
        });
    }

    Ndk<ACameraManager> m_manager;
    ACameraManager_ExtendedAvailabilityCallbacks m_callbacks{};
    bool m_listening = false;
    std::mutex m_mutex; ///< of all below
    std::condition_variable m_wake;
    bool m_changed = false;
    bool m_stopped = false;
    std::set<std::string, std::less<>> m_inUse;
    std::set<std::string, std::less<>> m_taken;
    CallbackContext m_context{*this}; ///< the last, so the first to go
};

/// A camera that is on.
class AndroidReader final : public Reader {
public:
    AndroidReader(std::shared_ptr<Manager> manager, std::string id)
        : m_manager{std::move(manager)}, m_id{std::move(id)} {
        m_told.context = this;
        m_told.onCaptureCompleted = &AndroidReader::pictureTold;
        m_toldFlash.context = this;
        m_toldFlash.onCaptureCompleted = &AndroidReader::flashTold;
        m_toldPhoto.context = this;
        m_toldPhoto.onCaptureStarted = &AndroidReader::photoStarted;
        m_toldPhoto.onCaptureCompleted = &AndroidReader::photoTold;
        m_toldPhoto.onCaptureFailed = &AndroidReader::photoFailed;
    }

    std::expected<double, Failure> open(const Wish& wish) override;
    std::expected<void, Failure> read(const std::function<void(const video::Frame&)>& take) override;
    void cancel() override {
        note([this] { m_cancelled = true; });
    }
    [[nodiscard]] Abilities abilities() const override { return m_camera.abilities; }
    [[nodiscard]] Exposure exposure() const override { return m_exposure; }
    void control(const Controls& controls) override {
        note([&] { m_wanted = controls; });
    }
    void takeStill(bool flash, StillTaken taken) override {
        note([&] { m_asked.push_back({.flash = flash, .taken = std::move(taken)}); });
    }

private:
    /// A photo it is to take.
    struct AskedPhoto {
        bool flash = false;
        StillTaken taken;
        bool going = false; ///< the camera was asked for it; not yet while it works out its flash
        std::chrono::steady_clock::time_point until{};
    };

    static void pictureCame(void* self, AImageReader* /*reader*/) {
        CallbackContext::use<AndroidReader>(self, [](AndroidReader& r) { r.note([&] { r.m_waiting = true; }); });
    }
    static void disconnected(void* self, ACameraDevice* /*device*/) {
        auto& reader = *static_cast<AndroidReader*>(self);
        reader.note([&] { reader.m_disconnected = true; });
    }
    static void failed(void* self, ACameraDevice* /*device*/, int error) {
        auto& reader = *static_cast<AndroidReader*>(self);
        reader.note([&] { reader.m_error = error; });
    }
    /// What a picture was taken with, about when it comes.
    static void pictureTold(void* self, ACameraCaptureSession* session, ACaptureRequest* request,
                            const ACameraMetadata* result);
    /// The same of the one that has it work out its flash.
    static void flashTold(void* self, ACameraCaptureSession* session, ACaptureRequest* request,
                          const ACameraMetadata* result);
    static void photoTold(void* self, ACameraCaptureSession* session, ACaptureRequest* request,
                          const ACameraMetadata* result);
    static void photoStarted(void* self, ACameraCaptureSession* /*session*/, const ACaptureRequest* /*request*/,
                             std::int64_t /*timestamp*/) {
        auto& reader = *static_cast<AndroidReader*>(self);
        reader.note([&] { reader.m_photoTakenAt = std::chrono::system_clock::now(); });
    }
    static void photoCame(void* self, AImageReader* /*reader*/) {
        CallbackContext::use<AndroidReader>(self, [](AndroidReader& r) { r.note([&] { r.m_photoCame = true; }); });
    }
    static void photoFailed(void* self, ACameraCaptureSession* /*session*/, ACaptureRequest* /*request*/,
                            ACameraCaptureFailure* /*failure*/) {
        auto& reader = *static_cast<AndroidReader*>(self);
        reader.note([&] { reader.m_photoFailed = true; });
    }
    static void sessionChanged(void* /*self*/, ACameraCaptureSession* /*session*/) {}

    template <class Change>
    void note(Change change) {
        {
            const std::scoped_lock lock{m_mutex};
            change();
        }
        m_wake.notify_all();
    }
    /// A reader of the camera's own photos, where it has some larger than `format`.
    void preparePhotos(const Format& format);
    /// Has the camera give pictures into m_pictures, and photos into m_photos if there is one.
    camera_status_t start(const std::optional<RateRange>& range);
    /// Has the camera go on as `controls` says, its pictures not interrupted.
    camera_status_t steer(const Controls& controls);
    /// Has it take one picture with ACAMERA_CONTROL_AF_TRIGGER set, among the others.
    camera_status_t triggerFocus(std::uint8_t trigger);
    /// Has it work out its flash for a photo (ACAMERA_CONTROL_AE_PRECAPTURE_TRIGGER), or not after all.
    camera_status_t triggerFlash(std::uint8_t trigger);
    /// Goes on with the photo asked for: the next step, once it can be taken.
    void followPhoto();
    camera_status_t askForPhoto();
    void endPhoto(std::expected<Still, std::string> still);
    /// The photo that came.
    [[nodiscard]] std::expected<Still, std::string> photoThatCame();
    camera_status_t repeat();
    /// What the callbacks said went wrong.
    std::optional<Failure> toldFailure();
    /// What `image` holds; it must live as long as the frame is used.
    std::expected<video::Frame, std::string> frameOfImage(const AImage* image);

    std::shared_ptr<Manager> m_manager;
    std::string m_id;
    Description m_camera;
    std::optional<ScreenTurn> m_screen; ///< of the reader's thread
    std::vector<std::uint8_t> m_sorted; ///< frameOf()'s
    Format m_format;
    Controls m_controls;                                    ///< as the request is
    std::uint8_t m_focusMode = ACAMERA_CONTROL_AF_MODE_OFF; ///< the preview's own, in which it focuses by itself
    std::uint8_t m_lightMode = ACAMERA_CONTROL_AE_MODE_ON;  ///< the same of its exposure: without a flash
    Exposure m_exposure;                                    ///< of the picture read
    std::optional<AskedPhoto> m_photo;                      ///< the one it takes now
    ACameraCaptureSession_captureCallbacks m_told{};
    ACameraCaptureSession_captureCallbacks m_toldFlash{};
    ACameraCaptureSession_captureCallbacks m_toldPhoto{};

    std::mutex m_mutex; ///< of what the callbacks and cancel() leave
    std::condition_variable m_wake;
    bool m_waiting = false; ///< a picture came
    bool m_disconnected = false;
    bool m_cancelled = false;
    std::optional<int> m_error;
    std::optional<Controls> m_wanted; ///< not told the camera yet
    LightWatch m_light;
    std::deque<AskedPhoto> m_asked;
    FlashWatch m_flash;
    bool m_photoCame = false;
    bool m_photoFailed = false;
    std::optional<std::chrono::system_clock::time_point> m_photoTakenAt;
    CallbackContext m_imageContext{*this}; ///< of the image readers' callbacks alone

    // Destroyed from the last: the session, the camera, then what it writes to.
    Ndk<AImageReader> m_pictures;
    Ndk<AImageReader> m_photos; ///< null: none of its own
    Ndk<ACaptureSessionOutputContainer> m_outputs;
    Ndk<ACaptureSessionOutput> m_output;
    Ndk<ACameraOutputTarget> m_target;
    Ndk<ACaptureSessionOutput> m_photoOutput;
    Ndk<ACameraOutputTarget> m_photoTarget;
    Ndk<ACameraDevice> m_device;
    Ndk<ACaptureRequest> m_request;
    Ndk<ACameraCaptureSession> m_session;
};

std::expected<double, Failure> AndroidReader::open(const Wish& wish) {
    if (m_manager->isTaken(m_id)) return std::unexpected{failureOf(ACAMERA_ERROR_CAMERA_IN_USE)};
    auto camera = describe(m_manager->get(), m_id);
    if (!camera) return std::unexpected{std::move(camera.error())};
    m_camera = std::move(*camera);
    const auto chosen = chooseFormat(m_camera.formats, wish);
    if (!chosen) return std::unexpected{Failure{.message = "the camera has no format imlui can show"}};
    const Format format = m_camera.formats[*chosen];
    m_format = format;
    m_screen.emplace();

    if (const auto status = makeNdk<AImageReader, media_status_t>(
            m_pictures,
            [&](auto** out) {
                return AImageReader_new(format.width, format.height, AIMAGE_FORMAT_YUV_420_888, picturesInMemory, out);
            });
        status != AMEDIA_OK)
        return std::unexpected{Failure{.message = std::format("no memory for its pictures (error {})", int{status})}};
    AImageReader_ImageListener listener{.context = m_imageContext.get(),
                                        .onImageAvailable = &AndroidReader::pictureCame};
    (void)AImageReader_setImageListener(m_pictures.get(), &listener);

    ACameraDevice_StateCallbacks callbacks{};
    callbacks.context = this;
    callbacks.onDisconnected = &AndroidReader::disconnected;
    callbacks.onError = &AndroidReader::failed;
    camera_status_t status = makeNdk<ACameraDevice, camera_status_t>(m_device, [&](auto** out) {
        return ACameraManager_openCamera(m_manager->get(), m_id.c_str(), &callbacks, out);
    });
    const std::optional<RateRange> range = rangeFor(m_camera.ranges, format.frameRate);
    if (status == ACAMERA_OK) {
        if (wish.stills) preparePhotos(format);
        status = start(range);
    }
    if (status != ACAMERA_OK && m_photos && !toldFailure()) {
        log::warn("camera: it gives no photos of its own beside {} x {} pictures (Android's error {})", format.width,
                  format.height, int{status});
        m_photoOutput.reset();
        m_photoTarget.reset();
        m_photos.reset();
        status = start(range);
    }
    m_camera.abilities.stills = m_photos != nullptr;
    if (status == ACAMERA_OK) return format.frameRate;
    // What the callbacks said meanwhile is nearer to the reason.
    return std::unexpected{toldFailure().value_or(failureOf(status))};
}

void AndroidReader::preparePhotos(const Format& format) {
    const auto size = stillSize(m_camera.photos, format.width, format.height);
    if (!size) return;
    if (makeNdk<AImageReader, media_status_t>(m_photos, [&](auto** out) {
            return AImageReader_new(size->width, size->height, AIMAGE_FORMAT_JPEG, photosInMemory, out);
        }) != AMEDIA_OK)
        return;
    AImageReader_ImageListener listener{.context = m_imageContext.get(), .onImageAvailable = &AndroidReader::photoCame};
    (void)AImageReader_setImageListener(m_photos.get(), &listener);
    log::debug("camera: its own photos are {} x {}", size->width, size->height);
}

camera_status_t AndroidReader::start(const std::optional<RateRange>& range) {
    ANativeWindow* window = nullptr; // the image reader's
    if (AImageReader_getWindow(m_pictures.get(), &window) != AMEDIA_OK) return ACAMERA_ERROR_UNKNOWN;
    ACameraCaptureSession_stateCallbacks callbacks{.context = this,
                                                   .onClosed = &AndroidReader::sessionChanged,
                                                   .onReady = &AndroidReader::sessionChanged,
                                                   .onActive = &AndroidReader::sessionChanged};
    camera_status_t status = ACAMERA_OK;
    const auto step = [&](auto&& call) {
        if (status == ACAMERA_OK) status = call();
    };
    step([&] {
        return makeNdk<ACaptureSessionOutputContainer, camera_status_t>(
            m_outputs, [](auto** out) { return ACaptureSessionOutputContainer_create(out); });
    });
    step([&] {
        return makeNdk<ACaptureSessionOutput, camera_status_t>(
            m_output, [&](auto** out) { return ACaptureSessionOutput_create(window, out); });
    });
    step([&] { return ACaptureSessionOutputContainer_add(m_outputs.get(), m_output.get()); });
    if (m_photos) {
        ANativeWindow* photos = nullptr;
        step([&] {
            return AImageReader_getWindow(m_photos.get(), &photos) == AMEDIA_OK ? ACAMERA_OK : ACAMERA_ERROR_UNKNOWN;
        });
        step([&] {
            return makeNdk<ACaptureSessionOutput, camera_status_t>(
                m_photoOutput, [&](auto** out) { return ACaptureSessionOutput_create(photos, out); });
        });
        step([&] { return ACaptureSessionOutputContainer_add(m_outputs.get(), m_photoOutput.get()); });
        step([&] {
            return makeNdk<ACameraOutputTarget, camera_status_t>(
                m_photoTarget, [&](auto** out) { return ACameraOutputTarget_create(photos, out); });
        });
    }
    step([&] {
        return makeNdk<ACameraOutputTarget, camera_status_t>(
            m_target, [&](auto** out) { return ACameraOutputTarget_create(window, out); });
    });
    // The preview's: focus, light and white follow the picture by themselves.
    step([&] {
        return makeNdk<ACaptureRequest, camera_status_t>(m_request, [&](auto** out) {
            return ACameraDevice_createCaptureRequest(m_device.get(), TEMPLATE_PREVIEW, out);
        });
    });
    step([&] { return ACaptureRequest_addTarget(m_request.get(), m_target.get()); });
    if (range)
        step([&] {
            const std::array<std::int32_t, 2> rates{range->least, range->most};
            return ACaptureRequest_setEntry_i32(m_request.get(), ACAMERA_CONTROL_AE_TARGET_FPS_RANGE, rates.size(),
                                                rates.data());
        });
    step([&] {
        return makeNdk<ACameraCaptureSession, camera_status_t>(m_session, [&](auto** out) {
            return ACameraDevice_createCaptureSession(m_device.get(), m_outputs.get(), &callbacks, out);
        });
    });
    const auto keep = [&](std::uint32_t tag, std::uint8_t& mode) {
        ACameraMetadata_const_entry entry{};
        if (status == ACAMERA_OK && ACaptureRequest_getConstEntry(m_request.get(), tag, &entry) == ACAMERA_OK &&
            entry.count > 0)
            mode = entry.data.u8[0];
    };
    keep(ACAMERA_CONTROL_AF_MODE, m_focusMode);
    keep(ACAMERA_CONTROL_AE_MODE, m_lightMode);
    step([&] { return repeat(); });
    return status;
}

camera_status_t AndroidReader::repeat() {
    ACaptureRequest* request = m_request.get();
    return ACameraCaptureSession_setRepeatingRequest(m_session.get(), &m_told, 1, &request, nullptr);
}

camera_status_t AndroidReader::triggerFocus(std::uint8_t trigger) {
    ACaptureRequest* request = m_request.get();
    (void)ACaptureRequest_setEntry_u8(request, ACAMERA_CONTROL_AF_TRIGGER, 1, &trigger);
    const camera_status_t status = ACameraCaptureSession_capture(m_session.get(), &m_told, 1, &request, nullptr);
    constexpr std::uint8_t idle = ACAMERA_CONTROL_AF_TRIGGER_IDLE; // the others don't trigger it again
    (void)ACaptureRequest_setEntry_u8(request, ACAMERA_CONTROL_AF_TRIGGER, 1, &idle);
    return status;
}

camera_status_t AndroidReader::triggerFlash(std::uint8_t trigger) {
    ACaptureRequest* request = m_request.get();
    (void)ACaptureRequest_setEntry_u8(request, ACAMERA_CONTROL_AE_PRECAPTURE_TRIGGER, 1, &trigger);
    const camera_status_t status = ACameraCaptureSession_capture(m_session.get(), &m_toldFlash, 1, &request, nullptr);
    constexpr std::uint8_t idle = ACAMERA_CONTROL_AE_PRECAPTURE_TRIGGER_IDLE;
    (void)ACaptureRequest_setEntry_u8(request, ACAMERA_CONTROL_AE_PRECAPTURE_TRIGGER, 1, &idle);
    return status;
}

void AndroidReader::followPhoto() {
    bool ready = false;
    bool came = false;
    bool failed = false;
    {
        const std::scoped_lock lock{m_mutex};
        if (!m_photo && !m_asked.empty()) {
            m_photo = std::move(m_asked.front());
            m_asked.pop_front();
            m_photo->until = std::chrono::steady_clock::now() + photoWait;
            m_flash = {};
            m_photoCame = m_photoFailed = false;
            m_photoTakenAt.reset();
        } else if (m_photo) {
            ready = m_flash.ready();
            came = std::exchange(m_photoCame, false);
            failed = std::exchange(m_photoFailed, false);
        } else {
            return;
        }
    }
    const auto refused = [this](camera_status_t status) {
        endPhoto(std::unexpected{std::format("the camera took no photo (Android's error {})", int{status})});
    };
    if (came) return endPhoto(photoThatCame());
    if (failed) return endPhoto(std::unexpected{std::string{"the camera failed to take the photo"}});
    if (std::chrono::steady_clock::now() >= m_photo->until)
        return endPhoto(std::unexpected{std::string{"the camera took no photo"}});
    if (m_photo->going) return;
    AImage* late = nullptr; // one that wasn't waited for any more
    if (AImageReader_acquireNextImage(m_photos.get(), &late) == AMEDIA_OK) AImage_delete(late);
    if (m_photo->flash && !ready) {
        if (ACameraMetadata_const_entry mode{};
            ACaptureRequest_getConstEntry(m_request.get(), ACAMERA_CONTROL_AE_MODE, &mode) == ACAMERA_OK &&
            mode.count > 0 && mode.data.u8[0] == ACAMERA_CONTROL_AE_MODE_ON_ALWAYS_FLASH)
            return; // it is at it
        constexpr std::uint8_t mode = ACAMERA_CONTROL_AE_MODE_ON_ALWAYS_FLASH;
        camera_status_t status = ACaptureRequest_setEntry_u8(m_request.get(), ACAMERA_CONTROL_AE_MODE, 1, &mode);
        if (status == ACAMERA_OK) status = repeat();
        if (status == ACAMERA_OK) status = triggerFlash(ACAMERA_CONTROL_AE_PRECAPTURE_TRIGGER_START);
        if (status != ACAMERA_OK) refused(status);
        return;
    }
    m_photo->going = true;
    if (const auto status = askForPhoto(); status != ACAMERA_OK) refused(status);
}

/// What the preview is taken with, as a still.
camera_status_t AndroidReader::askForPhoto() {
    Ndk<ACaptureRequest> photo;
    camera_status_t status = makeNdk<ACaptureRequest, camera_status_t>(photo, [&](auto** out) {
        return ACameraDevice_createCaptureRequest(m_device.get(), TEMPLATE_STILL_CAPTURE, out);
    });
    if (status == ACAMERA_OK) status = ACaptureRequest_addTarget(photo.get(), m_photoTarget.get());
    if (status != ACAMERA_OK) return status;
    for (const std::uint32_t tag :
         {ACAMERA_CONTROL_ZOOM_RATIO, ACAMERA_SCALER_CROP_REGION, ACAMERA_CONTROL_AE_EXPOSURE_COMPENSATION,
          ACAMERA_CONTROL_AE_MODE, ACAMERA_CONTROL_AE_REGIONS, ACAMERA_CONTROL_AF_MODE, ACAMERA_CONTROL_AF_REGIONS,
          ACAMERA_FLASH_MODE}) {
        ACameraMetadata_const_entry entry{};
        if (ACaptureRequest_getConstEntry(m_request.get(), tag, &entry) != ACAMERA_OK) continue; // it hasn't got it
        switch (entry.type) {
        case ACAMERA_TYPE_BYTE: (void)ACaptureRequest_setEntry_u8(photo.get(), tag, entry.count, entry.data.u8); break;
        case ACAMERA_TYPE_INT32:
            (void)ACaptureRequest_setEntry_i32(photo.get(), tag, entry.count, entry.data.i32);
            break;
        case ACAMERA_TYPE_FLOAT:
            (void)ACaptureRequest_setEntry_float(photo.get(), tag, entry.count, entry.data.f);
            break;
        default: break;
        }
    }
    // Android turns it, or notes the turn in its EXIF data, which the decoder follows.
    const std::int32_t turn = degreesOf(pictureTurn(m_camera.sensorTurn, m_screen->degrees(), m_camera.facing));
    (void)ACaptureRequest_setEntry_i32(photo.get(), ACAMERA_JPEG_ORIENTATION, 1, &turn);
    (void)ACaptureRequest_setEntry_u8(photo.get(), ACAMERA_JPEG_QUALITY, 1, &photoQuality);
    ACaptureRequest* request = photo.get();
    return ACameraCaptureSession_capture(m_session.get(), &m_toldPhoto, 1, &request, nullptr);
}

std::expected<Still, std::string> AndroidReader::photoThatCame() {
    Ndk<AImage> image;
    std::uint8_t* data = nullptr;
    int length = 0;
    if (makeNdk<AImage, media_status_t>(
            image, [&](auto** out) { return AImageReader_acquireNextImage(m_photos.get(), out); }) != AMEDIA_OK ||
        !image || AImage_getPlaneData(image.get(), 0, &data, &length) != AMEDIA_OK || !data || length <= 0)
        return std::unexpected{std::string{"Android doesn't give the camera's photo"}};
    const std::scoped_lock lock{m_mutex};
    return Still{.file{std::from_range, std::as_bytes(std::span{data, static_cast<std::size_t>(length)})},
                 .takenAt = m_photoTakenAt.value_or(std::chrono::system_clock::now())};
}

void AndroidReader::endPhoto(std::expected<Still, std::string> still) {
    const AskedPhoto photo = std::move(*std::exchange(m_photo, std::nullopt));
    if (photo.flash) {
        (void)ACaptureRequest_setEntry_u8(m_request.get(), ACAMERA_CONTROL_AE_MODE, 1, &m_lightMode);
        // Without a photo after it the exposure would stay locked for one.
        if (!photo.going) (void)triggerFlash(ACAMERA_CONTROL_AE_PRECAPTURE_TRIGGER_CANCEL);
        (void)repeat();
    }
    photo.taken(std::move(still));
}

camera_status_t AndroidReader::steer(const Controls& controls) {
    ACaptureRequest* const request = m_request.get();
    const Controls before = std::exchange(m_controls, controls);
    camera_status_t status = ACAMERA_OK;
    const auto step = [&](camera_status_t did) {
        if (status == ACAMERA_OK) status = did;
    };
    SensorArea seen = m_camera.sensor;
    if (!m_camera.zoomsByRatio && m_camera.abilities.maxZoom > 1) seen = zoomedArea(seen, controls.zoom);
    if (controls.zoom != before.zoom) {
        if (m_camera.zoomsByRatio) {
            const auto ratio = static_cast<float>(controls.zoom);
            step(ACaptureRequest_setEntry_float(request, ACAMERA_CONTROL_ZOOM_RATIO, 1, &ratio));
        } else {
            const std::array area{seen.left, seen.top, seen.right - seen.left, seen.bottom - seen.top};
            step(ACaptureRequest_setEntry_i32(request, ACAMERA_SCALER_CROP_REGION, area.size(), area.data()));
        }
    }
    if (controls.light != before.light) {
        const std::uint8_t mode = controls.light ? ACAMERA_FLASH_MODE_TORCH : ACAMERA_FLASH_MODE_OFF;
        step(ACaptureRequest_setEntry_u8(request, ACAMERA_FLASH_MODE, 1, &mode));
    }
    if (controls.exposure != before.exposure) {
        const std::int32_t steps = stepsOf(m_camera.exposure, controls.exposure);
        step(ACaptureRequest_setEntry_i32(request, ACAMERA_CONTROL_AE_EXPOSURE_COMPENSATION, 1, &steps));
    }
    const Abilities& can = m_camera.abilities;
    const bool refocuses = can.focus && controls.focus && (!before.focus || controls.focusing != before.focusing);
    if (refocuses || (can.focus && !controls.focus && before.focus)) {
        // One that goes on is given up first.
        step(triggerFocus(ACAMERA_CONTROL_AF_TRIGGER_CANCEL));
        const std::uint8_t mode = controls.focus ? ACAMERA_CONTROL_AF_MODE_AUTO : m_focusMode;
        step(ACaptureRequest_setEntry_u8(request, ACAMERA_CONTROL_AF_MODE, 1, &mode));
    }
    if (controls.focus || before.focus) {
        // The point is the picture's: the area is another one when it is zoomed meanwhile. None: a weight of 0.
        const SensorArea at =
            controls.focus ? focusArea(seen, m_format.width, m_format.height, *controls.focus) : SensorArea{};
        const std::array<std::int32_t, 5> area{at.left, at.top, at.right, at.bottom, controls.focus ? areaWeight : 0};
        if (can.focus)
            step(ACaptureRequest_setEntry_i32(request, ACAMERA_CONTROL_AF_REGIONS, area.size(), area.data()));
        if (can.meter)
            step(ACaptureRequest_setEntry_i32(request, ACAMERA_CONTROL_AE_REGIONS, area.size(), area.data()));
    }
    step(repeat());
    if (refocuses) step(triggerFocus(ACAMERA_CONTROL_AF_TRIGGER_START));
    return status;
}

void AndroidReader::pictureTold(void* self, ACameraCaptureSession* /*session*/, ACaptureRequest* /*request*/,
                                const ACameraMetadata* result) {
    ACameraMetadata_const_entry entry{};
    const auto has = [&](std::uint32_t tag) {
        return ACameraMetadata_getConstEntry(result, tag, &entry) == ACAMERA_OK && entry.count > 0;
    };
    Metering metering = Metering::Unknown;
    if (has(ACAMERA_CONTROL_AE_STATE)) {
        switch (entry.data.u8[0]) {
        case ACAMERA_CONTROL_AE_STATE_CONVERGED:
        case ACAMERA_CONTROL_AE_STATE_LOCKED: metering = Metering::Settled; break;
        case ACAMERA_CONTROL_AE_STATE_FLASH_REQUIRED: metering = Metering::TooDark; break;
        case ACAMERA_CONTROL_AE_STATE_PRECAPTURE: metering = Metering::Flashing; break;
        default: metering = Metering::Searching; break;
        }
    }
    const bool light = has(ACAMERA_FLASH_MODE) && entry.data.u8[0] == ACAMERA_FLASH_MODE_TORCH;
    if (!has(ACAMERA_SENSOR_TIMESTAMP)) return;
    const double time = static_cast<double>(entry.data.i64[0]) * 1e-9;
    auto& reader = *static_cast<AndroidReader*>(self);
    const std::scoped_lock lock{reader.m_mutex};
    reader.m_light.picture(light, metering, time);
    reader.m_flash.picture(metering, time); // read() looks after each picture
}

void AndroidReader::flashTold(void* self, ACameraCaptureSession* session, ACaptureRequest* request,
                              const ACameraMetadata* result) {
    ACameraMetadata_const_entry time{};
    if (ACameraMetadata_getConstEntry(result, ACAMERA_SENSOR_TIMESTAMP, &time) == ACAMERA_OK && time.count > 0) {
        auto& reader = *static_cast<AndroidReader*>(self);
        const std::scoped_lock lock{reader.m_mutex};
        reader.m_flash.begin(static_cast<double>(time.data.i64[0]) * 1e-9);
    }
    pictureTold(self, session, request, result);
}

void AndroidReader::photoTold(void* /*self*/, ACameraCaptureSession* /*session*/, ACaptureRequest* /*request*/,
                              const ACameraMetadata* result) {
    ACameraMetadata_const_entry flash{};
    const bool told =
        ACameraMetadata_getConstEntry(result, ACAMERA_FLASH_STATE, &flash) == ACAMERA_OK && flash.count > 0;
    log::debug("camera: a photo was taken, its flash {}", !told ? "not told of"
                                                          : flash.data.u8[0] == ACAMERA_FLASH_STATE_FIRED
                                                              ? "fired"
                                                              : "not fired");
}

std::optional<Failure> AndroidReader::toldFailure() {
    {
        const std::scoped_lock lock{m_mutex};
        if (m_error) return failureOfDevice(*m_error);
        if (!m_disconnected) return std::nullopt;
    }
    // Android took it away: it was unplugged, or another app has it now.
    if (!std::ranges::contains(m_manager->ids(), m_id)) return failureOf(ACAMERA_ERROR_CAMERA_DISCONNECTED);
    m_manager->wasTaken(m_id);
    return failureOf(ACAMERA_ERROR_CAMERA_IN_USE);
}

std::expected<void, Failure> AndroidReader::read(const std::function<void(const video::Frame&)>& take) {
    std::optional<Controls> wanted;
    bool waiting = false;
    {
        std::unique_lock lock{m_mutex};
        const auto told = [this] {
            return m_waiting || m_disconnected || m_cancelled || m_error || m_wanted || m_photoCame || m_photoFailed ||
                   (!m_photo && !m_asked.empty());
        };
        if (m_photo)
            (void)m_wake.wait_until(lock, m_photo->until, told);
        else
            m_wake.wait(lock, told);
        if (m_cancelled) return {};
        wanted = std::exchange(m_wanted, std::nullopt);
        waiting = std::exchange(m_waiting, false);
        m_exposure = m_light.exposure();
    }
    if (auto failure = toldFailure()) return std::unexpected{std::move(*failure)};
    // Several changes since the picture before are one. A camera that refuses goes on as it was.
    if (wanted)
        if (const auto status = steer(*wanted); status != ACAMERA_OK)
            log::warn("camera: it can't be steered (Android's error {})", int{status});
    followPhoto();
    if (!waiting) return {};
    Ndk<AImage> image;
    if (makeNdk<AImage, media_status_t>(
            image, [&](auto** out) { return AImageReader_acquireLatestImage(m_pictures.get(), out); }) != AMEDIA_OK ||
        !image)
        return {}; // taken already, with one before it
    const auto frame = frameOfImage(image.get());
    if (!frame) return std::unexpected{Failure{.message = "its picture can't be read: " + frame.error()}};
    take(*frame);
    return {};
}

std::expected<video::Frame, std::string> AndroidReader::frameOfImage(const AImage* image) {
    SampledPicture picture;
    std::int64_t time = 0;
    bool there = AImage_getWidth(image, &picture.width) == AMEDIA_OK &&
                 AImage_getHeight(image, &picture.height) == AMEDIA_OK &&
                 AImage_getTimestamp(image, &time) == AMEDIA_OK;
    const auto read = [&](int index, SampledPlane& plane) {
        std::uint8_t* data = nullptr;
        int length = 0;
        there = there && AImage_getPlaneData(image, index, &data, &length) == AMEDIA_OK &&
                AImage_getPlanePixelStride(image, index, &plane.step) == AMEDIA_OK &&
                AImage_getPlaneRowStride(image, index, &plane.stride) == AMEDIA_OK && data && length > 0;
        if (there) plane.bytes = {data, static_cast<std::size_t>(length)};
    };
    read(0, picture.y);
    read(1, picture.u);
    read(2, picture.v);
    if (!there) return std::unexpected{std::string{"Android doesn't give its planes"}};
    auto frame = frameOf(picture, m_sorted);
    if (!frame) return frame;
    frame->time = static_cast<double>(time) * 1e-9;
    // What this format means on Android: a JPEG's colors (JFIF), whatever the size.
    frame->color = {.matrix = video::ColorMatrix::Bt601, .fullRange = true};
    frame->rotation = pictureTurn(m_camera.sensorTurn, m_screen->degrees(), m_camera.facing);
    return frame;
}

class AndroidDriver final : public Driver {
public:
    std::vector<Device> list() override {
        m_manager->listen();
        const bool hadSome = !m_ids.empty();
        m_ids = m_manager->ids();
        m_unsure = m_ids.empty() && (hadSome || m_unsure);
        std::vector<Device> devices;
        for (const std::string& id : m_ids) {
            auto camera = describe(m_manager->get(), id);
            if (!camera) {
                m_unsure = true;
                log::info("camera: '{}' isn't listed: {}", id, camera.error().message);
            } else if (camera->formats.empty()) {
                log::info("camera: '{}' isn't listed: it has no format imlui can show", id);
            } else {
                const bool stills = std::ranges::any_of(camera->formats, [&](const Format& f) {
                    return stillSize(camera->photos, f.width, f.height).has_value();
                });
                devices.push_back(
                    {.id = id, .facing = camera->facing, .formats = std::move(camera->formats), .stills = stills});
            }
        }
        nameByFacing(devices);
        return devices;
    }
    /// The system also tells when one is turned on or off, by any app.
    bool waitForChange() override {
        while (m_manager->waitForChange(m_unsure))
            if (m_unsure || m_manager->ids() != m_ids) return true;
        return false;
    }
    void stop() override { m_manager->stop(); }
    std::unique_ptr<Reader> reader(const std::string& id) override {
        return std::make_unique<AndroidReader>(m_manager, id);
    }

private:
    std::shared_ptr<Manager> m_manager = std::make_shared<Manager>();
    std::vector<std::string> m_ids; ///< as list() found them
    bool m_unsure = false;          ///< list() couldn't ask about one, or there suddenly was none
};

} // namespace

std::unique_ptr<Backend> platformBackend() { return driverBackend(std::make_shared<AndroidDriver>()); }

} // namespace imlui::camera::backends::gui
