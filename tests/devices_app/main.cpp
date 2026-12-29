// The UI tests of an app with a camera and a microphone: a setUp gives every test made-up ones, none plugged in.
import std;
import imlui.testing;
import imlui.testing.made_up_cameras;
import imlui.testing.made_up_microphones;
import imlui.embedded.devices_app;
import imlui.embedded.devices_app_tests;

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(argc, argv, imlui::embedded::devices_app::packages(),
                                                                imlui::embedded::devices_app_tests::packages())};
    tests.setUp([](imlui::testing::TestHost& host) {
        host.registerSingleton("madeUpCameras", std::make_shared<imlui::testing::MadeUpCameras>());
        host.registerSingleton("madeUpMicrophones", std::make_shared<imlui::testing::MadeUpMicrophones>());
    });
    return tests.run();
}
