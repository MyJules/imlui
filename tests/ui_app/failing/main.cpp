// imlui_ui_app_failing: the UI test runner on the sample app with tests that fail on purpose (failing/), for
// failing_run.cmake, which checks the runner reports each failure and exits with 1. Not a CTest of its own.
import std;
import imlui.testing;
import imlui.embedded.ui_app;
import imlui.embedded.ui_app_failing;

int main(int argc, char** argv) {
    imlui::testing::UiTestsConfig config = imlui::testing::defaultConfig(
        argc, argv, imlui::embedded::ui_app::packages(), imlui::embedded::ui_app_failing::packages());
    config.maxFrames = 200; // "never ends" fails quickly
    imlui::testing::UiTests tests{std::move(config)};
    return tests.run();
}
