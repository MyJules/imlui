// The ImGui context's key: a number that tells one ImGui context from every other the process made, for the stores that
// keep per-context state (caches, the frame something happened on) outside the context.
//
// The context's address can't do that: a context made after another is destroyed is often allocated where it was (the
// tests make one per harness, an Android app may make a new one for a new window), and a store that compared addresses
// took the new context for the old one, its frame counts (which start again from 0) for the old one's, and kept what
// it held (a Back press taken "on this frame", layout entries "used" in a frame still to come). A key is never given
// twice: a context gets the next one the first time it is asked for, and loses it when it is destroyed (an ImGui
// shutdown hook, and forgetContext() for a context destroyed before its first frame, which runs no hooks).
// Main thread only, like ImGui.
export module imlui.runtime.context_key;

import std;

import imgui;

export namespace imlui {

/// The current ImGui context's key: never 0, never another context's (one made before or after it); 0 without a
/// current context. Cheap (one comparison while the context stays current).
[[nodiscard]] std::uint64_t contextKey();

/// Forgets `context`'s key: call right before destroying it (ImGui::DestroyContext), so that a context made at its
/// address gets a new key. A context that ran a frame forgets its key on its own (in its shutdown); one that didn't
/// runs no shutdown hook. Harmless for a context that has no key.
void forgetContext(ImGuiContext* context);

} // namespace imlui

module :private;

namespace imlui {

namespace {

struct Keyed {
    ImGuiContext* context;
    std::uint64_t key;
};

std::vector<Keyed> keyed; ///< the live contexts that have a key (one, outside of the tests)
std::uint64_t lastKey = 0;
ImGuiContext* current = nullptr; ///< the context contextKey() asked for last, and its key
std::uint64_t currentKey = 0;

void forget(ImGuiContext* context) {
    std::erase_if(keyed, [&](const Keyed& k) { return k.context == context; });
    if (current == context) {
        current = nullptr;
        currentKey = 0;
    }
}

} // namespace

std::uint64_t contextKey() {
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (context == current) return currentKey; // nullptr: 0
    const auto it = std::ranges::find(keyed, context, &Keyed::context);
    std::uint64_t key = 0;
    if (it != keyed.end()) {
        key = it->key;
    } else {
        key = ++lastKey;
        keyed.push_back({context, key});
        ImGuiContextHook hook{};
        hook.Type = ImGuiContextHookType_Shutdown;
        hook.Callback = [](ImGuiContext* gone, ImGuiContextHook*) { forget(gone); };
        ImGui::AddContextHook(context, &hook);
    }
    current = context;
    currentKey = key;
    return key;
}

void forgetContext(ImGuiContext* context) {
    if (context) forget(context);
}

} // namespace imlui
