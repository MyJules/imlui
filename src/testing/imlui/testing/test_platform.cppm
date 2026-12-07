// What a UI test must not reach of the user's system: the browser. A URL a test opens is only noted. Used by the headless
// harness (HeadlessFrame) and by the watch mode, whose window would otherwise open it. (The clipboard, the other such
// thing, is imlui.platform.clipboard's: injectClipboard(), neverUseSystemClipboard().)
export module imlui.testing.test_platform;

import std;

import imgui;

export namespace imlui::testing {

/// Makes ImGui's "open in the shell" (a Link, ui.openUrl()) the test's own in the current context, with nothing opened
/// yet. It stays: a platform backend that starts later (the Engine's window opens after the first test's script loaded)
/// sets the system's, and the next frame sets the test's again before anything runs.
void useTestPlatform();
/// The URLs opened.
[[nodiscard]] std::vector<std::string>& openedUrls();

} // namespace imlui::testing

module :private;

namespace imlui::testing {

std::vector<std::string>& openedUrls() {
    static std::vector<std::string> urls;
    return urls;
}

namespace {

void install() {
    ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
    platform.Platform_OpenInShellFn = [](ImGuiContext*, const char* url) {
        openedUrls().emplace_back(url);
        return true;
    };
}

void installBeforeFrame(ImGuiContext*, ImGuiContextHook*) { install(); }

} // namespace

void useTestPlatform() {
    openedUrls().clear();
    install();
    ImGuiContext* context = ImGui::GetCurrentContext();
    for (const ImGuiContextHook& h : context->Hooks)
        if (h.Callback == installBeforeFrame) return;
    ImGuiContextHook hook;
    hook.Type = ImGuiContextHookType_NewFramePre;
    hook.Callback = installBeforeFrame;
    ImGui::AddContextHook(context, &hook);
}

} // namespace imlui::testing
