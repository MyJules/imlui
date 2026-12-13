// The UI tests io_test.cpp watches in a pseudo console. The terminal is the only backend here, so `--watch` alone is
// the terminal's.
import imlui.testing;
import imlui.embedded.terminal_watch;
import imlui.embedded.terminal_watch_tests;

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(
        argc, argv, imlui::embedded::terminal_watch::packages(), imlui::embedded::terminal_watch_tests::packages())};
    return tests.run();
}
