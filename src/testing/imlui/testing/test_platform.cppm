// What a UI test must not reach of the user's system: the clipboard and the browser. A test copies into a clipboard of
// its own, and a URL it opens is only noted. Used by the headless harness (HeadlessFrame) and by the watch mode, whose
// window would otherwise have the system's.
export module imlui.testing.test_platform;

import std;

import imgui;

export namespace imlui::testing {

/// Makes ImGui's clipboard and its "open in the shell" (a Link, ui.openUrl()) the test's own in the current context,
/// both empty. What imlui copies goes through them. They stay: a platform backend that starts later (the Engine's
/// window opens after the first test's script loaded) sets the system's, and the next frame sets the test's again
/// before anything runs.
void useTestPlatform();
/// What was copied.
[[nodiscard]] std::string& clipboardText();
/// The URLs opened.
[[nodiscard]] std::vector<std::string>& openedUrls();

} // namespace imlui::testing

module :private;

namespace imlui::testing {

std::string& clipboardText() {
    static std::string text;
    return text;
}

std::vector<std::string>& openedUrls() {
    static std::vector<std::string> urls;
    return urls;
}

namespace {

void install() {
    ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
    platform.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* s) { clipboardText() = s ? s : ""; };
    platform.Platform_GetClipboardTextFn = [](ImGuiContext*) { return clipboardText().c_str(); };
    platform.Platform_OpenInShellFn = [](ImGuiContext*, const char* url) {
        openedUrls().emplace_back(url);
        return true;
    };
}

void installBeforeFrame(ImGuiContext*, ImGuiContextHook*) { install(); }

} // namespace

void useTestPlatform() {
    clipboardText().clear();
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
