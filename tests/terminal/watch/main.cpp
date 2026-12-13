// The UI tests io_test.cpp watches in a pseudo console. The terminal is the only backend here, so `--watch` alone is
// the terminal's.
import std;
import imgui;
import imlui;
import imlui.testing;
import imlui.embedded.terminal_watch;
import imlui.embedded.terminal_watch_tests;
#ifdef _WIN32
import imlui.tests.terminal.pseudo_console;
#endif

namespace {

/// An app's own C++ code, which fails in ways a script can't.
class Trouble final : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<Trouble>& type) {
        type.method("throwInAFrame", &Trouble::throwInAFrame).method("abort", &Trouble::abort);
    }
    /// Where no script runs: an exception in an element is a script error, which a test just fails with.
    void throwInAFrame() {
        ImGuiContextHook hook;
        hook.Type = ImGuiContextHookType_EndFramePre;
        hook.Callback = [](ImGuiContext*, ImGuiContextHook*) { throw std::runtime_error{"thrown on purpose"}; };
        ImGui::AddContextHook(ImGui::GetCurrentContext(), &hook);
    }
    void abort() {
#ifdef _WIN32
        imlui::terminal::test::dieQuietly();
#endif
        std::abort();
    }
};

/// Draws over everything, as a slider's value does in some skins, beside what the overlay draws there.
class OnTop final : public imlui::Element {
public:
    static void declare(imlui::TypeBuilder<OnTop>& type) { type.nonVisual(); }
    void render(imlui::Frame&) override {
        constexpr std::string_view text = "on top";
        ImGui::GetForegroundDrawList()->AddText({40 * 8.0f, 16.0f}, imgui::col32(255, 255, 255), text.data(),
                                                text.data() + text.size());
    }
};

} // namespace

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(
        argc, argv, imlui::embedded::terminal_watch::packages(), imlui::embedded::terminal_watch_tests::packages())};
    Trouble trouble;
    tests.registerSingleton("trouble", trouble);
    tests.registerType<OnTop>("OnTop");
    return tests.run();
}
