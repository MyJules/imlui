// The UI tests of an app with a camera and a microphone, which records: a setUp gives every test made-up ones, none
// plugged in, and recordings that fail when it says so.
import std;
import imlui.features.recording.recorder;
import imlui.features.recording.whole_mp4;
import imlui.testing;
import imlui.testing.made_up_cameras;
import imlui.testing.made_up_microphones;
import imlui.testing.recording_trouble;
import imlui.types.script_object;
import imlui.types.type_builder;
import imlui.embedded.devices_app;
import imlui.embedded.devices_app_tests;

namespace {

/// What the tests look at besides the app.
class RecordingFiles final : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<RecordingFiles>& type) {
        type.method("canRecord", &RecordingFiles::canRecord)
            .method("exists", &RecordingFiles::exists, {"path"})
            .method("lengthOfMp4", &RecordingFiles::lengthOfMp4, {"path"});
    }

    [[nodiscard]] bool canRecord() const {
        const std::string why = imlui::recording::recorderUnsupported();
        if (!why.empty()) std::println("no recordings are tested: {}", why);
        return why.empty();
    }
    [[nodiscard]] bool exists(const std::string& path) const { return std::filesystem::exists(fromUtf8(path)); }
    [[nodiscard]] double lengthOfMp4(const std::string& path) const {
        return imlui::recording::lengthOfMp4(fromUtf8(path)).value_or(0);
    }

private:
    static std::filesystem::path fromUtf8(const std::string& path) { return std::u8string{path.begin(), path.end()}; }
};

} // namespace

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(argc, argv, imlui::embedded::devices_app::packages(),
                                                                imlui::embedded::devices_app_tests::packages())};
    tests.setUp([](imlui::testing::TestHost& host) {
        host.registerSingleton("madeUpCameras", std::make_shared<imlui::testing::MadeUpCameras>());
        host.registerSingleton("madeUpMicrophones", std::make_shared<imlui::testing::MadeUpMicrophones>());
        host.registerSingleton("recordingTrouble", std::make_shared<imlui::testing::RecordingTrouble>());
        host.registerSingleton("recordingFiles", std::make_shared<RecordingFiles>());
    });
    return tests.run();
}
