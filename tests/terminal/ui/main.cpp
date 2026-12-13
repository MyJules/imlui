// The demo app's UI tests, the same files in the terminal and in a window (imlui_add_ui_tests(... BACKENDS ...)).
import imlui.testing;
import imlui.embedded.terminal_demo;
import imlui.embedded.terminal_ui_tests;

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(
        argc, argv, imlui::embedded::terminal_demo::packages(), imlui::embedded::terminal_ui_tests::packages())};
    return tests.run();
}
