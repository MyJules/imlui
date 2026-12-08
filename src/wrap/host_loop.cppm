// Module wrapper around an event loop the host owns: in a browser the app can't block waiting for events, the page
// calls it once per display frame instead. Emscripten's API only in this file.
module;

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
extern "C" bool imlui_web_is_mobile(); // web/imlui.lib.js
#endif

export module imlui.platform.host_loop;

import std;

export namespace imlui::platform {

/// True where the host calls the app per frame (a browser) and the app must not block: Engine::run() then starts the
/// loop and returns.
#if defined(__EMSCRIPTEN__)
constexpr bool hostOwnsLoop = true;
#else
constexpr bool hostOwnsLoop = false;
#endif

/// Calls `step` once per display frame from now on, until it returns false. Returns at once; the process stays alive
/// after main() returned. One loop at a time. Only where hostOwnsLoop; elsewhere it does nothing.
void startHostLoop(std::function<bool()> step);

/// Whether the host is a browser on a phone or a tablet. Only there: not on a phone's own OS.
[[nodiscard]] bool mobileBrowser();

} // namespace imlui::platform

module :private;

namespace imlui::platform {

#if defined(__EMSCRIPTEN__)

namespace {

std::function<bool()>& hostStep() {
    static std::function<bool()> step;
    return step;
}

void runHostStep() {
    if (hostStep()()) return;
    emscripten_cancel_main_loop();
    hostStep() = nullptr;
}

} // namespace

void startHostLoop(std::function<bool()> step) {
    hostStep() = std::move(step);
    emscripten_set_main_loop(runHostStep, 0, false); // 0: requestAnimationFrame
}

bool mobileBrowser() { return imlui_web_is_mobile(); }

#else

void startHostLoop(std::function<bool()>) {}

bool mobileBrowser() { return false; }

#endif

} // namespace imlui::platform
