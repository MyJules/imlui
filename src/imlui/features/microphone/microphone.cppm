// Microphone: a microphone that is on, as an element nobody sees: its status, and its level for a meter.
//
// It is on only while an element that is `active` renders, in a window that isn't minimized, in the foreground: as a
// Camera. What stands in the way is `status`, in a Camera's words, and gone by itself where it can be: a microphone
// another app has for itself is tried again after a while, one that is plugged in is taken at once, and a permission
// granted later is followed.
//
// It needs no element to record: whoever wants the sound in C++ holds a MicrophoneUse of its own
// (imlui.features.microphone.microphones).
export module imlui.features.microphone.microphone;

import std;

import imlui.app.permission_question;
import imlui.features.microphone.backend;
import imlui.features.microphone.microphones;
import imlui.features.microphone.sound_sink;
import imlui.log;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.enum_names;

export namespace imlui::microphone {

/// The `microphone` permission as whatever turns one on goes by it: the app's one question.
[[nodiscard]] permissions::Question& microphonePermission();

/// A microphone that is on while the element renders. Non-visual.
///
/// Props:   device = "default" (positional; or an id of microphones()), active = true
/// Read-only: status ("off", "asking", "denied", "missing", "starting", "running", "busy", "error"), currentDevice (an
///          id), level (0 to 1)
/// Signals: onError(self, message)
class Microphone final : public Element {
public:
    enum class Status {
        Off,      ///< not active, or not rendered
        Asking,   ///< the user is being asked for the permission
        Denied,   ///< it was refused
        Missing,  ///< there is no such microphone
        Starting, ///< on, without sound yet
        Running,
        Busy, ///< another app has it for itself
        Error ///< anything else: onError's message
    };

    static void declare(TypeBuilder<Microphone>& type);

    Microphone();

    void render(imlui::Frame& frame) override;
    void tick(double now) override;
    void dropped() override;
    void destroyed() override;

    [[nodiscard]] const std::string& device() const { return m_device; }
    void setDevice(std::string device);
    [[nodiscard]] bool active() const { return m_active; }
    void setActive(bool active);

    [[nodiscard]] Status status() const { return m_status; }
    [[nodiscard]] const std::string& currentDevice() const { return m_currentDevice; }
    [[nodiscard]] double level() const { return m_level; }

private:
    void turnOff();
    /// Takes the microphone, follows it, or says why there is none.
    void follow(double now);
    /// The one to use, or null with `status` told.
    [[nodiscard]] const MicrophoneDevice* wantedDevice();
    void followSound(double now);
    /// Without a microphone for now: `status`, and the message told once.
    void stand(Status status, const std::string& message);
    void clearSound();
    template <class T>
    void set(T Microphone::* member, const T& value, std::string_view property);

    std::string m_device = "default";
    bool m_active = true;
    Status m_status = Status::Off;
    std::string m_currentDevice;
    double m_level = 0;

    std::unique_ptr<MicrophoneUse> m_use;
    int m_ticksUnseen = 0;    ///< since the last render
    bool m_seen = false;      ///< it was rendered at all
    bool m_takeAsked = false; ///< a microphone was found to take: once the element is rendered again
    bool m_takeShown = false; ///< and it was
    // After a microphone failed, until it runs again.
    bool m_failed = false;
    double m_retryAt = 0;           ///< app clock; infinite: once the list changes
    std::uint64_t m_failedWith = 0; ///< microphonesVersion() then
};

} // namespace imlui::microphone

template <>
struct imlui::EnumNames<imlui::microphone::Microphone::Status> {
    using Status = imlui::microphone::Microphone::Status;
    static constexpr std::string_view name = "MicrophoneStatus";
    static constexpr std::string_view doc =
        "Where a Microphone is: off (not active or not rendered), asking (for the permission), denied, missing (no "
        "such "
        "microphone), starting, running, busy (another app has it for itself) or error.";
    static constexpr std::pair<Status, std::string_view> values[] = {
        {Status::Off, "off"},         {Status::Asking, "asking"},     {Status::Denied, "denied"},
        {Status::Missing, "missing"}, {Status::Starting, "starting"}, {Status::Running, "running"},
        {Status::Busy, "busy"},       {Status::Error, "error"},
    };
};

module :private;

namespace imlui::microphone {

namespace {

/// How long until a microphone that another app has, or that went, is tried again (seconds).
constexpr double tryAgainAfter = 2.0;
/// How often `level` is looked at while it is on (seconds): a meter that moves.
constexpr double levelInterval = 1.0 / 30;
/// Ticks without a render() before it counts as unseen: a tick comes before its frame's rendering.
constexpr int unseenTicks = 2;

} // namespace

permissions::Question& microphonePermission() {
    static permissions::Question question{"microphone"};
    return question;
}

void Microphone::declare(TypeBuilder<Microphone>& type) {
    type.doc(
            "A microphone that is on, and how loud it is: `Microphone { }` in the tree, and a meter bound to its "
            "`level`. Non-visual. The microphone is on only while an `active` one renders: a hidden page, a minimized "
            "window and an app in the background turn it off, and it comes back by itself. Several share one "
            "microphone. The first asks the user for the `microphone` permission, which the app declares in its "
            "`PERMISSIONS`. While it is on the app draws 30 frames a second, for the meter. In a terminal there are no "
            "microphones.")
        .property("device", &Microphone::device, &Microphone::setDevice)
        .doc("The positional value: which microphone. `\"default\"` (default) is the system's default one when it is "
             "turned on, kept until it is unplugged; or the `id` of one of `microphones()`.")
        .property("active", &Microphone::active, &Microphone::setActive)
        .doc("Whether it may turn the microphone on (`true`).")
        .property("status", &Microphone::status)
        .doc("Read-only: `\"off\"` (not `active`, or not rendered), `\"asking\"` (the user is being asked for the "
             "permission), `\"denied\"` (it isn't granted: `requestPermission(\"microphone\")` or "
             "`openAppSettings(\"microphone\")`), `\"missing\"` (no such microphone, or it was unplugged), "
             "`\"starting\"`, `\"running\"`, `\"busy\"` (another app has it for itself) or `\"error\"`. It goes on by "
             "itself when the permission is granted, a microphone is plugged in, or the other app lets go of it.")
        .property("currentDevice", &Microphone::currentDevice)
        .doc("Read-only: the `id` of the microphone that is on, `\"\"` when none is: which one `\"default\"` is.")
        .property("level", &Microphone::level)
        .doc("Read-only: how loud it is, for a meter: `0` is silence (60 dB below the loudest it can record, or less), "
             "`1` the loudest, where it is cut off. It rises at once and falls slowly. `0` while it isn't running.")
        .defaultProperty("device")
        .signal<std::string>("onError", {"message"})
        .doc("Called when `status` becomes `\"denied\"`, `\"missing\"`, `\"busy\"` or `\"error\"`, with what is wrong. "
             "Without a handler an `\"error\"` is reported as a script error, and the others are written to the log.")
        .nonVisual();
}

Microphone::Microphone() { setTicking(true); }

void Microphone::dropped() {
    m_seen = false; // until it is rendered again
    turnOff();
}

void Microphone::destroyed() {
    m_use.reset();
    setTicking(false);
}

void Microphone::render(imlui::Frame& /*frame*/) {
    m_seen = true;
    m_ticksUnseen = 0;
    if (std::exchange(m_takeAsked, false)) m_takeShown = true;
    if (m_active && m_status == Status::Off) requestFrame(); // the next tick turns it on
}

void Microphone::tick(double now) {
    ++m_ticksUnseen;
    if (!m_active || !m_seen || m_ticksUnseen > unseenTicks || !microphonesForeground())
        turnOff();
    else
        follow(now);
    // In a minimized window only the ticks go on, and only those asked for: until it is off.
    if (m_status != Status::Off && m_ticksUnseen > 1) requestFrame();
    if (m_use) requestFrameAfter(levelInterval);
}

void Microphone::turnOff() {
    m_use.reset();
    m_failed = false;
    m_takeAsked = m_takeShown = false;
    clearSound();
    set(&Microphone::m_status, Status::Off, "status");
}

void Microphone::clearSound() {
    set(&Microphone::m_currentDevice, std::string{}, "currentDevice");
    set(&Microphone::m_level, 0.0, "level");
}

void Microphone::stand(Status status, const std::string& message) {
    m_use.reset();
    clearSound();
    if (m_status == status) return;
    set(&Microphone::m_status, status, "status");
    if (emit("onError", message)) return;
    if (status == Status::Error)
        luaui::reportError("Microphone: " + message);
    else
        log::info("microphone: {}", message); // the machine's or the user's doing, not the script's
}

const MicrophoneDevice* Microphone::wantedDevice() {
    if (const std::string why = microphonesUnsupported(); !why.empty()) {
        stand(Status::Error, why);
        return nullptr;
    }
    const auto allowed = microphonePermission().access();
    if (!allowed) {
        stand(Status::Error, allowed.error());
        return nullptr;
    }
    if (*allowed == permissions::Access::Denied) {
        stand(Status::Denied, "the microphone isn't allowed");
        return nullptr;
    }
    if (*allowed == permissions::Access::Asking) {
        m_use.reset();
        clearSound();
        set(&Microphone::m_status, Status::Asking, "status");
        return nullptr;
    }
    const std::vector<MicrophoneDevice>* const all = microphones();
    if (!all) {
        if (!m_failed) set(&Microphone::m_status, Status::Starting, "status");
        return nullptr;
    }
    const MicrophoneDevice* const device =
        chooseMicrophone(*all, m_device, m_use ? std::string_view{m_use->id()} : std::string_view{});
    if (!device)
        stand(Status::Missing, all->empty() ? "there is no microphone" : "there is no microphone '" + m_device + "'");
    return device;
}

void Microphone::follow(double now) {
    if (m_failedWith != microphonesVersion()) m_failed = false;
    if (m_failed && !m_use && now < m_retryAt) {
        requestFrameAfter(m_retryAt - now); // infinite: no request
        return;
    }
    const MicrophoneDevice* const device = wantedDevice();
    if (!device) return;
    if (!m_use || m_use->id() != device->id) {
        // Only once a frame rendered the element after it was found: a tick alone comes in a minimized window too.
        if (!std::exchange(m_takeShown, false)) {
            m_takeAsked = true;
            requestFrame();
            return;
        }
        m_use = std::make_unique<MicrophoneUse>(device->id);
    }
    set(&Microphone::m_currentDevice, device->id, "currentDevice");
    followSound(now);
}

void Microphone::followSound(double now) {
    const SoundSink::State state = m_use->state();
    switch (state.status) {
    case SoundSink::Status::Asking: set(&Microphone::m_status, Status::Asking, "status"); return;
    case SoundSink::Status::Starting:
        // Tried again: what is wrong stays told until it isn't.
        if (!m_failed) set(&Microphone::m_status, Status::Starting, "status");
        return;
    case SoundSink::Status::Running:
        m_failed = false;
        set(&Microphone::m_level, static_cast<double>(m_use->level()), "level");
        set(&Microphone::m_status, Status::Running, "status");
        return;
    case SoundSink::Status::Failed: break;
    }
    m_failed = true;
    m_failedWith = microphonesVersion();
    m_retryAt = std::numeric_limits<double>::infinity();
    switch (state.failure.problem) {
    case MicrophoneProblem::Busy: stand(Status::Busy, state.failure.message); break;
    case MicrophoneProblem::Unplugged: stand(Status::Missing, state.failure.message); break;
    // Not by the clock: a browser would ask the user again and again.
    case MicrophoneProblem::Denied: stand(Status::Denied, state.failure.message); return;
    case MicrophoneProblem::Failed: stand(Status::Error, state.failure.message); return;
    }
    m_retryAt = now + tryAgainAfter;
    requestFrameAfter(tryAgainAfter);
}

template <class T>
void Microphone::set(T Microphone::* member, const T& value, std::string_view property) {
    if (this->*member == value) return;
    this->*member = value;
    notify(property);
}

void Microphone::setDevice(std::string device) {
    if (device == m_device) return;
    m_device = std::move(device);
    m_use.reset();
    m_failed = false;
}

void Microphone::setActive(bool active) {
    if (active && !m_active) microphonePermission().askAgain();
    m_active = active;
}

} // namespace imlui::microphone
