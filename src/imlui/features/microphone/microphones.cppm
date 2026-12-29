// The app's microphones: the backend in use, the devices it found, and the ones that are on. A microphone is on while
// somebody uses it (MicrophoneUse), once however many do.
//
// Without a backend there are none: in a terminal, in a test harness, in a run that takes a screenshot (--screenshot),
// and with IMLUI_MICROPHONE=none in the environment. The platform's comes only with the app's window
// (imlui.features.microphone.backends.gui), so a test never reaches a real microphone; it sets a backend of its own,
// which stays whatever the window or the UI tests' runner do.
// Main thread only.
export module imlui.features.microphone.microphones;

import std;

import imlui.diag.cache_registry;
import imlui.features.microphone.backend;
import imlui.features.microphone.sound_sink;
import imlui.runtime.clock;
import imlui.runtime.frame_request;

export namespace imlui::microphone {

/// The program's own microphones from now on (a test's made-up ones), in place of the platform's whenever its window
/// comes; null: none, until usePlatformMicrophones(). The backend before is shut down, its microphones off.
void setMicrophoneBackend(std::unique_ptr<MicrophoneBackend> backend);
/// The platform's microphones from now on, as `make` gives them; null: none. Nothing changes while the program has set
/// its own.
void usePlatformMicrophones(std::unique_ptr<MicrophoneBackend> (*make)());
/// MicrophoneBackend::unsupported() of the one in use; "" without one.
[[nodiscard]] std::string microphonesUnsupported();

/// The microphones there are, looked for from the first call on; null while they aren't known yet. A change asks for a
/// frame.
[[nodiscard]] const std::vector<MicrophoneDevice>* microphones();
/// How often microphones() changed: 0 until they are known.
[[nodiscard]] std::uint64_t microphonesVersion();

/// The microphone an app means by `wanted`: "default", the system's default one (else the first), or an id. Null: there
/// is no such. `inUse`: the id of the one it has already, "" for none: "default" stays with that while it is there.
[[nodiscard]] const MicrophoneDevice* chooseMicrophone(const std::vector<MicrophoneDevice>& all,
                                                       std::string_view wanted, std::string_view inUse = {});

/// The app came to the foreground (true, as it starts) or left it: no microphone is on there.
void setMicrophonesForeground(bool foreground);
[[nodiscard]] bool microphonesForeground();

struct SharedMicrophone;

/// A hold on a microphone, which is on while there is one.
class MicrophoneUse {
public:
    explicit MicrophoneUse(const std::string& id);
    ~MicrophoneUse();
    MicrophoneUse(const MicrophoneUse&) = delete;
    MicrophoneUse& operator=(const MicrophoneUse&) = delete;

    /// Failed is for good: let go of it, and take it again to try again.
    [[nodiscard]] SoundSink::State state() const;
    /// For a meter: 0 silence (60 dB below the loudest it can record, or less), 1 the loudest. It rises at once and
    /// falls slowly, and is the same for all that use the microphone in one frame.
    [[nodiscard]] float level();
    /// Its sound from now on. In the background, and once it failed, the reader has ended already.
    [[nodiscard]] std::shared_ptr<SoundReader> listen(const SoundWish& wish);
    /// The microphone's id: another one than it was taken with, once that is known (SoundSink::State::device).
    [[nodiscard]] const std::string& id() const;

private:
    SharedMicrophone* m_microphone; ///< there while somebody uses it
};

/// The microphones that are on.
[[nodiscard]] std::size_t microphonesOn();

} // namespace imlui::microphone

module :private;

namespace imlui::microphone {

namespace {

/// The meter's range (dB), and how fast it falls: from the top to the bottom in this many seconds.
constexpr float meterRange = 60.0F;
constexpr double meterFalls = 1.5;

float meterOf(float peak) {
    if (peak <= 0) return 0;
    return std::clamp(1.0F + 20.0F * std::log10(peak) / meterRange, 0.0F, 1.0F);
}

} // namespace

/// A microphone that is in use, by at least one MicrophoneUse.
struct SharedMicrophone {
    std::string id;
    int users = 0;
    std::shared_ptr<SoundSink> sink; ///< none in the background, and once `failure` is there
    std::function<void()> turnOff;
    std::optional<MicrophoneFailure> failure;
    float level = 0;
    double levelAt = 0;

    ~SharedMicrophone() { close(); }
    void close() {
        if (!sink) return;
        sink->close();
        sink.reset();
        if (const auto off = std::exchange(turnOff, nullptr)) off();
        level = 0;
    }
    void fail(MicrophoneFailure why) {
        close();
        if (!failure) failure = std::move(why);
    }
    void follow();
    /// Takes the id of the microphone it turned out to be.
    void identify() {
        if (!sink) return;
        if (std::string known = sink->state().device; !known.empty()) id = std::move(known);
    }
};

namespace {

struct Microphones {
    std::unique_ptr<MicrophoneBackend> backend;
    bool ownBackend = false; ///< setMicrophoneBackend()'s, not the platform's
    bool watching = false;
    std::optional<std::vector<MicrophoneDevice>> devices;
    std::uint64_t version = 0;
    std::vector<std::unique_ptr<SharedMicrophone>> inUse;
    bool foreground = true;
};

Microphones& all() {
    static Microphones instance;
    return instance;
}

const bool inUseRegistered =
    diag::registerCache("microphone.microphones", diag::Bound::ownedByElement(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = all().inUse.size()}; });

constexpr std::string_view noneThere = "there is no microphone";

} // namespace

void SharedMicrophone::follow() {
    if (failure || sink || !all().foreground) return;
    if (!all().backend) return fail({.problem = MicrophoneProblem::Unplugged, .message = std::string{noneThere}});
    sink = std::make_shared<SoundSink>();
    levelAt = clockTime();
    turnOff = all().backend->open(id, sink);
    requestFrame();
}

MicrophoneUse::MicrophoneUse(const std::string& id) : m_microphone{nullptr} {
    auto& inUse = all().inUse;
    for (const auto& microphone : inUse)
        microphone->identify();
    const auto it = std::ranges::find_if(inUse, [&](const auto& m) { return m->id == id && !m->failure; });
    if (it == inUse.end()) {
        inUse.push_back(std::make_unique<SharedMicrophone>());
        m_microphone = inUse.back().get();
        m_microphone->id = id;
    } else {
        m_microphone = it->get();
    }
    ++m_microphone->users;
    m_microphone->follow();
}

MicrophoneUse::~MicrophoneUse() {
    if (--m_microphone->users == 0)
        std::erase_if(all().inUse, [this](const auto& m) { return m.get() == m_microphone; });
}

SoundSink::State MicrophoneUse::state() const {
    SharedMicrophone& microphone = *m_microphone;
    SoundSink::State state;
    if (microphone.sink) state = microphone.sink->state();
    if (state.status == SoundSink::Status::Failed) microphone.fail(state.failure);
    if (microphone.failure) state = {.status = SoundSink::Status::Failed, .failure = *microphone.failure};
    return state;
}

float MicrophoneUse::level() {
    SharedMicrophone& microphone = *m_microphone;
    if (!microphone.sink) return 0;
    if (const double now = clockTime(); now != microphone.levelAt) {
        const auto fallen = static_cast<float>((now - microphone.levelAt) / meterFalls);
        microphone.levelAt = now;
        microphone.level = std::max({meterOf(microphone.sink->takePeak()), microphone.level - fallen, 0.0F});
    }
    return microphone.level;
}

std::shared_ptr<SoundReader> MicrophoneUse::listen(const SoundWish& wish) {
    if (m_microphone->sink) return m_microphone->sink->listen(wish);
    SoundSink off;
    off.failed(m_microphone->failure.value_or(
        MicrophoneFailure{.message = "the microphone is off while the app is in the background"}));
    return off.listen(wish);
}

const std::string& MicrophoneUse::id() const {
    m_microphone->identify();
    return m_microphone->id;
}

void setMicrophoneBackend(std::unique_ptr<MicrophoneBackend> backend) {
    Microphones& own = all();
    for (const auto& microphone : own.inUse)
        microphone->fail({.problem = MicrophoneProblem::Unplugged, .message = std::string{noneThere}});
    if (own.backend) own.backend->shutdown();
    own.backend = std::move(backend);
    own.ownBackend = own.backend != nullptr;
    own.watching = false;
    if (own.devices) ++own.version;
    own.devices.reset();
    requestFrame();
}

void usePlatformMicrophones(std::unique_ptr<MicrophoneBackend> (*make)()) {
    if (all().ownBackend) return;
    setMicrophoneBackend(make ? make() : nullptr);
    all().ownBackend = false;
}

std::string microphonesUnsupported() { return all().backend ? all().backend->unsupported() : std::string{}; }

const std::vector<MicrophoneDevice>* microphones() {
    Microphones& own = all();
    if (!std::exchange(own.watching, true)) {
        if (own.backend && own.backend->unsupported().empty()) {
            own.backend->watch([](std::vector<MicrophoneDevice> found) {
                Microphones& now = all();
                if (now.devices == found) return;
                now.devices = std::move(found);
                ++now.version;
                requestFrame();
            });
        } else {
            own.devices.emplace();
            ++own.version;
        }
    }
    return own.devices ? &*own.devices : nullptr;
}

std::uint64_t microphonesVersion() { return all().version; }

const MicrophoneDevice* chooseMicrophone(const std::vector<MicrophoneDevice>& devices, std::string_view wanted,
                                         std::string_view inUse) {
    const auto named = [&](std::string_view id) {
        const auto it = std::ranges::find(devices, id, &MicrophoneDevice::id);
        return it == devices.end() ? nullptr : &*it;
    };
    if (wanted != "default") return named(wanted);
    if (const MicrophoneDevice* const kept = inUse.empty() ? nullptr : named(inUse)) return kept;
    const auto it = std::ranges::find_if(devices, &MicrophoneDevice::isDefault);
    if (it != devices.end()) return &*it;
    return devices.empty() ? nullptr : &devices.front();
}

void setMicrophonesForeground(bool foreground) {
    Microphones& own = all();
    if (foreground == own.foreground) return;
    own.foreground = foreground;
    if (own.backend) own.backend->setForeground(foreground);
    for (const auto& microphone : own.inUse) {
        if (foreground)
            microphone->follow();
        else
            microphone->close();
    }
}

bool microphonesForeground() { return all().foreground; }

std::size_t microphonesOn() {
    return static_cast<std::size_t>(std::ranges::count_if(all().inUse, [](const auto& m) { return !!m->sink; }));
}

} // namespace imlui::microphone
