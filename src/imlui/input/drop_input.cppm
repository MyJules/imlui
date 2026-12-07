// What another program drags over the app's windows and drops on them: files or text. ImGui knows nothing of it (the
// system sends no mouse events meanwhile).
//
// The platform (imlui.platform.drop_events, from SDL's events) and the test tooling (native.injectDrop) feed it at any
// time; the Renderer's DragDrop takes it once a frame. What is dragged is known only once it is dropped.
//
// The system is told that the app takes drops only once something does (wantDrops(), from an element with `onDropped`):
// until then, and again for a new Lua state, the user sees that nothing can be dropped there. Positions are ImGui's
// (the screen's with multi-viewports on). Main thread only.
export module imlui.input.drop_input;

import std;

import imgui;

export namespace imlui::drop {

/// What was dropped: files, or else text.
struct Content {
    std::vector<std::string> files; ///< paths (UTF-8)
    std::string text;
};

/// Something is dragged over the app, at `at`.
void over(ImVec2 at);
/// It left, or the drag was cancelled.
void leave();
/// It was dropped at `at`.
void dropped(ImVec2 at, Content content);

/// What a frame sees.
struct Frame {
    bool over = false; ///< something is dragged over the app, at `at`, or was dropped there
    ImVec2 at{0.0f, 0.0f};
    std::optional<Content> content; ///< it was dropped: what it is
};
/// Whether take() has something to say.
[[nodiscard]] inline bool waiting();
/// What happened since the last call: a drop is seen once, a drag until it leaves.
[[nodiscard]] Frame take();

/// Something in the app takes drops: the system is told (cheap after the first call).
inline void wantDrops();
/// Nothing does any more (a new Lua state).
void unwantDrops();
/// Whether something does.
[[nodiscard]] bool dropsWanted();
/// Called with dropsWanted() when it changes (the platform).
void setWantHandler(void (*handler)(bool wanted));

/// Back to the start, but for the handler: nothing over the app, nothing wanted. For tests.
void reset();

} // namespace imlui::drop

namespace imlui::drop {

struct DropState {
    Frame now;
    std::optional<Frame> drop; ///< dropped and not taken yet: apart from `now`, the next drag may have entered since
    bool wanted = false;
    void (*handler)(bool) = nullptr;
};
DropState state;

void setWanted(bool wanted);

inline bool waiting() { return state.now.over || state.drop.has_value(); }

inline void wantDrops() {
    if (!state.wanted) [[unlikely]]
        setWanted(true);
}

} // namespace imlui::drop

module :private;

namespace imlui::drop {

void setWanted(bool wanted) {
    if (state.wanted == wanted) return;
    state.wanted = wanted;
    if (state.handler) state.handler(wanted);
}

void over(ImVec2 at) { state.now = {.over = true, .at = at, .content = std::nullopt}; }

void leave() { state.now = {}; }

void dropped(ImVec2 at, Content content) {
    state.now = {};
    state.drop = Frame{.over = true, .at = at, .content = std::move(content)};
}

Frame take() {
    if (state.drop) return *std::exchange(state.drop, std::nullopt);
    return state.now;
}

void unwantDrops() { setWanted(false); }

bool dropsWanted() { return state.wanted; }

void setWantHandler(void (*handler)(bool wanted)) { state.handler = handler; }

void reset() {
    state.now = {};
    state.drop.reset();
    setWanted(false);
}

} // namespace imlui::drop
