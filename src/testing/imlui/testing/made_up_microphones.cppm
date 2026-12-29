// MadeUpMicrophones: microphones for an app's tests, without one, as MadeUpCameras is for cameras
// (imlui.testing.made_up_cameras; docs/ui-tests.md, "Made-up cameras and microphones"). In the target
// imlui::testing_microphone, which brings the microphone feature: a test links it, the app it tests doesn't.
export module imlui.testing.made_up_microphones;

import std;

import imlui.features.microphone.backend;
import imlui.features.microphone.microphones;
import imlui.features.microphone.sound_sink;
import imlui.testing.fake_microphone;
import imlui.types.lua_convert;
import imlui.types.script_object;
import imlui.types.type_builder;

export namespace imlui::testing {

/// A microphone to plug in.
struct MadeUpMicrophone {
    std::string id{};
    std::string name{};      ///< for the user to read; empty: the id
    bool isDefault = false;  ///< the one an app gets that doesn't choose; without any, the first
    double loudness = 0.5;   ///< of the tone it hears, from 0 (silence) to 1

    bool operator==(const MadeUpMicrophone&) const = default;
};

/// The computer's microphones while there is one of these: none at first, never a real one. They hear a steady tone,
/// which nobody else does. Main thread.
class MadeUpMicrophones final : public ScriptObject {
public:
    static void declare(TypeBuilder<MadeUpMicrophones>& type);

    MadeUpMicrophones();
    ~MadeUpMicrophones() override;

    /// Plugs one in; one of the same id is replaced, so this changes its loudness too. Throws std::invalid_argument, a
    /// script error in Lua, as the others do for an id that was never plugged in.
    void plug(MadeUpMicrophone microphone);
    void unplug(const std::string& id);
    /// Another program has it for itself: it can't be turned on. One that is on stays on.
    void setBusy(const std::string& id, bool busy);
    [[nodiscard]] bool isOn(const std::string& id) const;

private:
    std::shared_ptr<FakeMicrophones> m_microphones = std::make_shared<FakeMicrophones>();
};

} // namespace imlui::testing

template <>
struct imlui::LuaFields<imlui::testing::MadeUpMicrophone> {
    using T = imlui::testing::MadeUpMicrophone;
    static constexpr std::string_view name = "MadeUpMicrophone";
    static constexpr std::tuple fields{field("id", &T::id), field("name", &T::name), field("default", &T::isDefault),
                                       field("loudness", &T::loudness)};
};

module :private;

namespace imlui::testing {

namespace {

/// The one whose microphones are the computer's: the last made. A test's may be made before the last test's is gone.
const MadeUpMicrophones* current = nullptr;

} // namespace

void MadeUpMicrophones::declare(TypeBuilder<MadeUpMicrophones>& type) {
    type.method("plug", &MadeUpMicrophones::plug, {"microphone"})
        .method("unplug", &MadeUpMicrophones::unplug, {"id"})
        .method("setBusy", &MadeUpMicrophones::setBusy, {"id", "busy"})
        .method("isOn", &MadeUpMicrophones::isOn, {"id"});
}

MadeUpMicrophones::MadeUpMicrophones() {
    current = this;
    microphone::setMicrophoneBackend(FakeMicrophones::backend(m_microphones));
}

MadeUpMicrophones::~MadeUpMicrophones() {
    if (current != this) return;
    current = nullptr;
    microphone::setMicrophoneBackend(nullptr);
}

void MadeUpMicrophones::plug(MadeUpMicrophone microphone) {
    if (microphone.id.empty()) throw std::invalid_argument{"a made-up microphone needs an id"};
    m_microphones->plug({.device = {.id = microphone.id,
                                    .name = microphone.name.empty() ? microphone.id : microphone.name,
                                    .isDefault = microphone.isDefault},
                         .loudness = static_cast<float>(std::clamp(microphone.loudness, 0.0, 1.0))});
}

void MadeUpMicrophones::unplug(const std::string& id) { m_microphones->unplug(id); }

void MadeUpMicrophones::setBusy(const std::string& id, bool busy) {
    m_microphones->with(id, [&](FakeMicrophone& m) {
        m.refuses = busy ? std::optional{microphone::MicrophoneProblem::Busy} : std::nullopt;
    });
}

bool MadeUpMicrophones::isOn(const std::string& id) const { return m_microphones->on(id) > 0; }

} // namespace imlui::testing
