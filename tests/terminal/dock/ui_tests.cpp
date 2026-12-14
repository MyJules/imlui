// UI tests of an app with docked windows.
import std;
import imlui;
import imlui.testing;
import imlui.embedded.dock_demo;
import imlui.embedded.dock_ui_tests;

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(argc, argv, imlui::embedded::dock_demo::packages(),
                                                                imlui::embedded::dock_ui_tests::packages())};
    return tests.run();
}
