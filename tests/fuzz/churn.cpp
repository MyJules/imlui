// Fuzz target `churn`: the leak suite's randomized churn (tests/support/churn.cppm) driven by the input bytes instead
// of a seed. The bytes pick the script (a tree of the built-in element types with their props) and up to 48 actions
// on it (state writes, props set through ids, theme switches, zoom, resizes, time, hot reloads, input), each choice
// reading a byte or a few; zeros, once the input runs out, make the simplest choices. Each input runs in a fresh
// headless harness (tests/support/headless_frame.cppm). A Lua error (other than a deliberately failing reload's)
// aborts, as does a crash; the samples of the leak suite aren't taken (too slow for a fuzzer).
import std;

import imgui;
import imlui.lua.errors;
import imlui.test.churn;
import imlui.test.headless_frame;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.runtime.background;
import imlui.runtime.main_thread;

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

namespace {

namespace churn = imlui::test::churn;

std::string& clipboard() {
    static std::string text;
    return text;
}

[[noreturn]] void fail(std::string_view what) {
    std::cerr << "churn: " << what << std::endl;
    std::abort();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace imlui;
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    // Clicks land anywhere: a Link opens nothing, the clipboard stays here.
    ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
    platform.Platform_OpenInShellFn = [](ImGuiContext*, const char*) { return false; };
    platform.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) { clipboard() = text; };
    platform.Platform_GetClipboardTextFn = [](ImGuiContext*) { return clipboard().c_str(); };
    h.start();

    static const churn::Model model = churn::readModel(h.types()); // the built-in types: the same for every input
    churn::Random random{std::span<const std::uint8_t>{data, size}};
    const int actions = static_cast<int>(random.below(49));
    const churn::Generated g = churn::generate(model, random, actions);
    const std::string script = g.program.setup();

    float themeScale = 0.0f;
    const auto frame = [&] { // as the Engine renders one: the posted functions, the pending theme, then the frame
        // The background tasks (image decodes) finished first: an input runs the same every time.
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (backgroundTaskCount() > 0 && std::chrono::steady_clock::now() < until)
            std::this_thread::yield();
        runPosted();
        if (!applyPendingTheme() && dpiScale() != themeScale) reapplyTheme();
        themeScale = dpiScale();
        h.renderFrame("root");
    };
    if (std::string e = h.reload(script); !e.empty()) fail("the script failed: " + e + "\n" + script);
    frame();
    for (const churn::Action& a : g.actions)
        for (const churn::Op& op : a.ops)
            if (std::string e = churn::execute(h, op, script, frame); !e.empty())
                fail(e + "\nin " + churn::describe(op) + "\n" + script);
    setZoom(1.0f);
    setTheme(Theme{});
    applyPendingTheme();
    luaui::clearErrors();
    return 0;
}
