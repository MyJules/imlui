// imlui_ui_app_tests: the UI test runner on the sample app (main.lua) and its scripted UI tests (tests/), as an app's
// UI test executable is written. imlui_add_ui_tests (tests/ui_app/CMakeLists.txt) makes a CTest of each test.
import std;
import imlui.testing;
import imlui.embedded.ui_app;
import imlui.embedded.ui_app_tests;

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(argc, argv, imlui::embedded::ui_app::packages(),
                                                                imlui::embedded::ui_app_tests::packages())};
    return tests.run();
}
