// The microphones of Windows, Linux and Android, through miniaudio, which plays the sound there too: WASAPI, PulseAudio
// or ALSA, AAudio or OpenSL ES. It has everything done on one thread of its own, since listing the devices and turning
// one on and off block, a Bluetooth headset for seconds. The sound itself comes on a thread of miniaudio's.
//
// miniaudio doesn't say when a device is plugged in or out: the list is read again every two seconds while somebody
// wants it and the app is in the foreground. On Android it has no list at all, and tries whether there is a microphone
// by turning it on; there Java is asked (AudioManager), which turns nothing on.
module;

#include "miniaudio.h"
#if defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <jni.h>
#endif

module imlui.features.microphone.backends.gui.platform;

import std;

import imlui.features.audio.capture_clock;
import imlui.features.audio.converter;
import imlui.features.microphone.backend;
import imlui.features.microphone.sound_sink;
import imlui.log;
import imlui.runtime.main_thread;

namespace imlui::microphone::backends::gui {

namespace {

using SteadyClock = std::chrono::steady_clock;

constexpr std::chrono::seconds lookInterval{2};
/// A microphone without sound this long after it was turned on won't give any.
constexpr std::chrono::seconds firstSoundWait{10};
/// shutdown() waits this long at most: a device that hangs in a call of the system's is left to the process's end.
constexpr std::chrono::seconds closeWait{1};

struct Input {
    ma_device_id id{};
    MicrophoneDevice device{};
};

#if defined(__ANDROID__)

/// Java's list of inputs. Each step only after one that threw nothing: JNI allows no other call then.
class AndroidInputs {
public:
    /// Nullopt where it can't be asked (a program that is no app).
    static std::optional<std::vector<Input>> list() {
        AndroidInputs inputs;
        if (!inputs.m_env || inputs.m_env->PushLocalFrame(16) != 0) return std::nullopt;
        auto found = inputs.read();
        if (inputs.m_env->ExceptionCheck() == JNI_TRUE) {
            inputs.m_env->ExceptionClear();
            found.reset();
        }
        inputs.m_env->PopLocalFrame(nullptr);
        return found;
    }

private:
    /// AudioDeviceInfo's TYPE_..., the ones that are microphones, and what the system takes by itself when several are
    /// there: the first of these. Android doesn't tell which one it is.
    static constexpr std::array microphoneTypes{
        3,  // WIRED_HEADSET
        22, // USB_HEADSET
        11, // USB_DEVICE
        15, // BUILTIN_MIC
        26, // BLE_HEADSET
        7,  // BLUETOOTH_SCO
    };
    static constexpr int builtIn = 15;

    [[nodiscard]] bool threw() const { return m_env->ExceptionCheck() == JNI_TRUE; }

    std::string text(jobject object, const char* method, const char* signature) {
        jclass type = m_env->GetObjectClass(object);
        jmethodID id = m_env->GetMethodID(type, method, signature);
        m_env->DeleteLocalRef(type);
        if (threw()) {
            m_env->ExceptionClear(); // an older Android's class
            return {};
        }
        jobject said = m_env->CallObjectMethod(object, id);
        if (threw() || !said) return {};
        jclass anything = m_env->FindClass("java/lang/Object");
        jmethodID toString = m_env->GetMethodID(anything, "toString", "()Ljava/lang/String;");
        auto* const string = static_cast<jstring>(m_env->CallObjectMethod(said, toString)); // a CharSequence's
        std::string out;
        if (!threw() && string) {
            const char* const chars = m_env->GetStringUTFChars(string, nullptr);
            if (chars) out = chars;
            if (chars) m_env->ReleaseStringUTFChars(string, chars);
        }
        m_env->DeleteLocalRef(string);
        m_env->DeleteLocalRef(anything);
        m_env->DeleteLocalRef(said);
        return out;
    }

    std::optional<std::vector<Input>> read() {
        auto* const activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!activity) return std::nullopt;
        jclass context = m_env->FindClass("android/content/Context");
        if (threw()) return std::nullopt;
        jmethodID getService =
            m_env->GetMethodID(context, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
        if (threw()) return std::nullopt;
        jstring audio = m_env->NewStringUTF("audio");
        if (threw()) return std::nullopt;
        jobject manager = m_env->CallObjectMethod(activity, getService, audio);
        if (threw() || !manager) return std::nullopt;
        jclass managerType = m_env->GetObjectClass(manager);
        jmethodID getDevices = m_env->GetMethodID(managerType, "getDevices", "(I)[Landroid/media/AudioDeviceInfo;");
        if (threw()) return std::nullopt;
        auto* const devices =
            static_cast<jobjectArray>(m_env->CallObjectMethod(manager, getDevices, jint{1})); // GET_DEVICES_INPUTS
        if (threw() || !devices) return std::nullopt;
        jclass info = m_env->FindClass("android/media/AudioDeviceInfo");
        if (threw()) return std::nullopt;
        jmethodID getId = m_env->GetMethodID(info, "getId", "()I");
        if (threw()) return std::nullopt;
        jmethodID getType = m_env->GetMethodID(info, "getType", "()I");
        if (threw()) return std::nullopt;

        std::vector<Input> found;
        std::size_t bestRank = microphoneTypes.size();
        std::size_t best = 0;
        int builtIns = 0;
        const jsize count = m_env->GetArrayLength(devices);
        for (jsize i = 0; i < count; ++i) {
            jobject device = m_env->GetObjectArrayElement(devices, i);
            if (threw() || !device) return std::nullopt;
            const int type = m_env->CallIntMethod(device, getType);
            if (threw()) return std::nullopt;
            const auto rank =
                static_cast<std::size_t>(std::ranges::find(microphoneTypes, type) - microphoneTypes.begin());
            if (rank < microphoneTypes.size()) {
                Input input;
                input.id.aaudio = m_env->CallIntMethod(device, getId);
                if (threw()) return std::nullopt;
                const std::string product = text(device, "getProductName", "()Ljava/lang/CharSequence;");
                // The number is another one each time it is plugged in, the place isn't.
                const std::string place = text(device, "getAddress", "()Ljava/lang/String;"); // from Android 9 on
                input.device.id = std::format("{}:{}:{}", type, type == builtIn ? "" : product, place);
                if (type != builtIn)
                    input.device.name = product;
                else if (++builtIns == 1)
                    input.device.name = "Microphone"; // Android names the phone
                else
                    input.device.name = std::format("Microphone {}", builtIns);
                if (rank < bestRank) {
                    bestRank = rank;
                    best = found.size();
                }
                if (!std::ranges::contains(found, input.device.id, [](const Input& f) { return f.device.id; }))
                    found.push_back(std::move(input));
            }
            m_env->DeleteLocalRef(device);
        }
        if (!found.empty()) found[best].device.isDefault = true;
        return found;
    }

    JNIEnv* m_env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
};

#endif

/// The system's id as text. Empty: it is no microphone.
std::string idText(ma_backend backend, const ma_device_id& id) {
    switch (backend) {
    case ma_backend_wasapi: { // "{0.0.1.00000000}.{a GUID}"
        std::string out;
        for (const auto c : id.wasapi) {
            if (c == 0) break;
            out.push_back(static_cast<char>(c));
        }
        return out;
    }
    case ma_backend_pulseaudio: { // what an output plays is listed as a source too
        const std::string_view name{id.pulse};
        return name.ends_with(".monitor") ? std::string{} : std::string{name};
    }
    case ma_backend_alsa: {
        const std::string_view name{id.alsa};
        return name == "null" ? std::string{} : std::string{name};
    }
    default: return "default"; // the only one there
    }
}

MicrophoneFailure failureOf(ma_result result) {
    switch (result) {
    case MA_ACCESS_DENIED:
        return {.problem = MicrophoneProblem::Denied, .message = "the system's settings don't allow the microphone"};
    case MA_BUSY:
    case MA_SHARE_MODE_NOT_SUPPORTED:
        return {.problem = MicrophoneProblem::Busy, .message = "another app has the microphone for itself"};
    case MA_NO_DEVICE:
    case MA_UNAVAILABLE: return {.problem = MicrophoneProblem::Unplugged, .message = "the microphone is gone"};
    default: return {.message = std::format("the microphone can't be turned on ({})", ma_result_description(result))};
    }
}

std::optional<SampleFormat> sampleFormatOf(ma_format format) {
    switch (format) {
    case ma_format_u8: return SampleFormat::U8;
    case ma_format_s16: return SampleFormat::S16;
    case ma_format_s24: return SampleFormat::S24;
    case ma_format_s32: return SampleFormat::S32;
    case ma_format_f32: return SampleFormat::F32;
    default: return std::nullopt;
    }
}

using Found = std::function<void(std::vector<MicrophoneDevice>)>;

/// The thread and what it is told. Shared with the thread, which may outlive the backend.
class Worker {
public:
    explicit Worker(bool nullBackend) : m_nullBackend{nullBackend} {}

    // ---- the main thread

    void watch(std::weak_ptr<Found> found) {
        tell([&] {
            m_found = std::move(found);
            m_watching = true;
        });
    }
    void setForeground(bool foreground) {
        tell([&] { m_foreground = foreground; });
    }
    std::uint64_t open(const std::string& id, std::shared_ptr<SoundSink> sink) {
        const std::uint64_t number = ++m_opened;
        tell([&] { m_toOpen.push_back({.number = number, .id = id, .sink = std::move(sink)}); });
        return number;
    }
    void close(std::uint64_t number) {
        tell([&] {
            if (std::erase_if(m_toOpen, [&](const Wanted& w) { return w.number == number; }) == 0)
                m_toClose.push_back(number);
        });
    }
    void stop() {
        tell([&] { m_stopped = true; });
    }
    /// Whether run() returned, waited for as long as `most`.
    bool ended(std::chrono::seconds most) {
        std::unique_lock lock{m_mutex};
        return m_done.wait_for(lock, most, [this] { return m_ended; });
    }

    // ---- its own

    void run();

private:
    struct Wanted {
        std::uint64_t number = 0;
        std::string id{};
        std::shared_ptr<SoundSink> sink{};
    };
    /// A microphone that is on. It stays where it is: miniaudio's threads know it by its address.
    struct Open {
        Worker* worker = nullptr;
        Wanted wanted{};
        ma_device device{};
        SteadyClock::time_point since{};
        std::size_t frameBytes = 0;
        std::atomic<bool> heard = false;
        std::atomic<bool> lost = false; ///< it stopped, and not because it was told to
        std::atomic<bool> closing = false;
    };

    template <class Change>
    void tell(Change change) {
        {
            const std::scoped_lock lock{m_mutex};
            change();
            m_told = true;
        }
        m_wake.notify_all();
    }

    static void onSamples(ma_device* device, void* /*out*/, const void* in, ma_uint32 frames);
    static void onNotification(const ma_device_notification* notification);

    bool startContext();
    /// The microphones there are; nullopt: the system doesn't say.
    std::optional<std::vector<Input>> inputs();
    void look();
    void turnOn(Wanted wanted);
    void turnOff(Open& open);
    void checkOpen();
    [[nodiscard]] std::optional<SteadyClock::time_point> nextLook() const;

    const bool m_nullBackend;
    std::uint64_t m_opened = 0; ///< the main thread's

    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::condition_variable m_done;
    // Under the mutex:
    bool m_told = false;
    bool m_stopped = false;
    bool m_ended = false;
    bool m_foreground = true;
    bool m_watching = false;
    std::weak_ptr<Found> m_found; ///< gone, nobody listens any more
    std::vector<Wanted> m_toOpen;
    std::vector<std::uint64_t> m_toClose;

    // The thread's own:
    std::unique_ptr<ma_context> m_context;
    std::vector<std::unique_ptr<Open>> m_on;
    std::optional<std::vector<MicrophoneDevice>> m_listed;
    std::optional<SteadyClock::time_point> m_lookedAt;
};

void Worker::onSamples(ma_device* device, void* /*out*/, const void* in, ma_uint32 frames) {
    auto& open = *static_cast<Open*>(device->pUserData);
    if (!in || open.closing) return;
    open.heard = true;
    open.wanted.sink->samples({static_cast<const std::byte*>(in), std::size_t{frames} * open.frameBytes},
                              audio::captureNow());
}

void Worker::onNotification(const ma_device_notification* notification) {
    auto& open = *static_cast<Open*>(notification->pDevice->pUserData);
    // Rerouted: Android's went away, and miniaudio went on with another one than was asked for.
    const bool gone = notification->type == ma_device_notification_type_stopped ||
                      notification->type == ma_device_notification_type_rerouted;
    if (gone && !open.closing && !open.lost.exchange(true)) open.worker->tell([] {});
}

bool Worker::startContext() {
    if (m_context) return true;
    auto context = std::make_unique<ma_context>();
    const ma_context_config config = ma_context_config_init();
    const std::array<ma_backend, 1> nullOnly{ma_backend_null};
    const ma_result r = m_nullBackend ? ma_context_init(nullOnly.data(), 1, &config, context.get())
                                      : ma_context_init(nullptr, 0, &config, context.get());
    if (r != MA_SUCCESS) {
        log::warn("microphone: no audio system ({})", ma_result_description(r));
        return false;
    }
    m_context = std::move(context);
    return true;
}

std::optional<std::vector<Input>> Worker::inputs() {
#if defined(__ANDROID__)
    if (!m_nullBackend) return AndroidInputs::list();
#endif
    if (!startContext()) return std::nullopt;
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;
    if (ma_context_get_devices(m_context.get(), nullptr, nullptr, &infos, &count) != MA_SUCCESS) {
        // A sound server that ended: the next time by a new connection, once nothing hangs on this one.
        if (m_on.empty()) {
            (void)ma_context_uninit(m_context.get());
            m_context.reset();
        }
        return std::nullopt;
    }
    std::vector<Input> found;
    for (const ma_device_info& info : std::span{infos, count}) {
        std::string id = idText(m_context->backend, info.id);
        if (id.empty()) continue;
        found.push_back({.id = info.id,
                         .device = {.id = std::move(id), .name = info.name, .isDefault = info.isDefault != MA_FALSE}});
    }
    return found;
}

void Worker::look() {
    m_lookedAt = SteadyClock::now();
    std::vector<MicrophoneDevice> devices;
    for (Input& input : inputs().value_or(std::vector<Input>{}))
        devices.push_back(std::move(input.device));
    if (m_listed == devices) return;
    m_listed = devices;
    const std::scoped_lock lock{m_mutex};
    post([to = m_found, devices = std::move(devices)] mutable {
        if (const auto listener = to.lock()) (*listener)(std::move(devices));
    });
}

void Worker::turnOn(Wanted wanted) {
    if (wanted.sink->closed()) return;
    const auto refuse = [&](MicrophoneFailure why) { wanted.sink->failed(std::move(why)); };
    const auto isThere = [&](const std::optional<std::vector<Input>>& all) -> const Input* {
        if (!all) return nullptr;
        const auto it = std::ranges::find(*all, wanted.id, [](const Input& i) { return i.device.id; });
        return it == all->end() ? nullptr : &*it;
    };
    const auto all = inputs();
    const Input* const input = isThere(all);
    if (!input) return refuse(failureOf(MA_NO_DEVICE));
    if (!startContext()) return refuse({.message = "there is no audio system"});

    auto open = std::make_unique<Open>();
    open->worker = this;
    ma_device_config config = ma_device_config_init(ma_device_type_capture);
    // OpenSL ES knows no ids of Android's: it takes the default one.
    if (m_context->backend != ma_backend_opensl) config.capture.pDeviceID = &input->id;
    // Its own format, which the sink converts.
    config.capture.format = ma_format_unknown;
    config.capture.channels = 0;
    config.sampleRate = 0;
    config.dataCallback = &Worker::onSamples;
    config.notificationCallback = &Worker::onNotification;
    config.pUserData = open.get();
    config.aaudio.inputPreset = ma_aaudio_input_preset_camcorder; // the sound around it, not a voice at the ear
    ma_device& device = open->device;
    ma_result result = ma_device_init(m_context.get(), &config, &device);
    if (result == MA_SUCCESS) {
        const auto format = sampleFormatOf(device.capture.format);
        open->frameBytes = ma_get_bytes_per_frame(device.capture.format, device.capture.channels);
        open->since = SteadyClock::now();
        open->wanted = wanted;
        if (format)
            wanted.sink->opened(*format, static_cast<int>(device.capture.channels),
                                static_cast<int>(device.sampleRate));
        result = format ? ma_device_start(&device) : MA_FORMAT_NOT_SUPPORTED;
        if (result != MA_SUCCESS) turnOff(*open);
    }
    if (result != MA_SUCCESS) {
        MicrophoneFailure why = failureOf(result);
        if (why.problem == MicrophoneProblem::Failed && !isThere(inputs())) why = failureOf(MA_NO_DEVICE);
        return refuse(std::move(why));
    }
    m_on.push_back(std::move(open));
}

void Worker::turnOff(Open& open) {
    open.closing = true;
    ma_device_uninit(&open.device); // no callback runs after
}

/// Those that stopped by themselves, or never gave a sound.
void Worker::checkOpen() {
    const auto now = SteadyClock::now();
    std::erase_if(m_on, [&](const std::unique_ptr<Open>& open) {
        const bool silent = !open->heard && now - open->since >= firstSoundWait;
        if (!open->lost && !silent) return false;
        turnOff(*open);
        MicrophoneFailure why{.message = silent ? "the microphone gives no sound" : "the microphone stopped"};
        if (const auto all = inputs();
            all && !std::ranges::contains(*all, open->wanted.id, [](const Input& i) { return i.device.id; }))
            why = {.problem = MicrophoneProblem::Unplugged, .message = "the microphone was unplugged"};
        open->wanted.sink->failed(std::move(why));
        return true;
    });
}

std::optional<SteadyClock::time_point> Worker::nextLook() const {
    std::optional<SteadyClock::time_point> next;
    if (m_watching && m_foreground) next = m_lookedAt ? *m_lookedAt + lookInterval : SteadyClock::now();
    for (const auto& open : m_on)
        if (!open->heard) next = std::min(next.value_or(SteadyClock::time_point::max()), open->since + firstSoundWait);
    return next;
}

void Worker::run() {
    for (;;) {
        std::vector<Wanted> toOpen;
        std::vector<std::uint64_t> toClose;
        bool looks = false;
        {
            std::unique_lock lock{m_mutex};
            const auto told = [this] { return m_told; };
            if (const auto next = nextLook())
                (void)m_wake.wait_until(lock, *next, told);
            else
                m_wake.wait(lock, told);
            m_told = false;
            if (m_stopped) break;
            toOpen.swap(m_toOpen);
            toClose.swap(m_toClose);
            looks = m_watching && m_foreground && (!m_lookedAt || SteadyClock::now() - *m_lookedAt >= lookInterval);
        }
        std::erase_if(m_on, [&](const std::unique_ptr<Open>& open) {
            if (!std::ranges::contains(toClose, open->wanted.number)) return false;
            turnOff(*open);
            return true;
        });
        checkOpen();
        if (looks) look();
        for (Wanted& wanted : toOpen)
            turnOn(std::move(wanted));
    }
    for (const auto& open : m_on)
        turnOff(*open);
    m_on.clear();
    if (m_context) (void)ma_context_uninit(m_context.get());
    m_context.reset();
    {
        const std::scoped_lock lock{m_mutex};
        m_ended = true;
    }
    m_done.notify_all();
}

class MiniaudioMicrophones final : public MicrophoneBackend {
public:
    explicit MiniaudioMicrophones(bool nullBackend) : m_worker{std::make_shared<Worker>(nullBackend)} {}
    ~MiniaudioMicrophones() override { end(); }

    void watch(Found found) override {
        m_found = std::make_shared<Found>(std::move(found));
        m_worker->watch(m_found);
        start();
    }
    void setForeground(bool foreground) override { m_worker->setForeground(foreground); }
    std::function<void()> open(const std::string& id, std::shared_ptr<SoundSink> sink) override {
        const std::uint64_t number = m_worker->open(id, std::move(sink));
        start();
        return [worker = m_worker, number] { worker->close(number); };
    }
    void shutdown() override { end(); }

private:
    void start() {
        if (!m_thread.joinable()) m_thread = std::thread{[worker = m_worker] { worker->run(); }};
    }
    void end() {
        m_found.reset();
        if (!m_thread.joinable()) return;
        m_worker->stop();
        if (m_worker->ended(closeWait)) {
            m_thread.join();
            return;
        }
        log::warn("microphone: the audio system doesn't let go of it");
        m_thread.detach();
    }

    std::shared_ptr<Worker> m_worker;
    std::shared_ptr<Found> m_found;
    std::thread m_thread;
};

} // namespace

std::unique_ptr<MicrophoneBackend> platformMicrophones() { return std::make_unique<MiniaudioMicrophones>(false); }
std::unique_ptr<MicrophoneBackend> nullMicrophones() { return std::make_unique<MiniaudioMicrophones>(true); }

} // namespace imlui::microphone::backends::gui
