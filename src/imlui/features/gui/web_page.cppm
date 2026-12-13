// Module wrapper around the page a web app runs in: what a phone's screen covers of it (the display cutout, the gesture
// bar: CSS's env(safe-area-inset-*), which SDL doesn't read), the color of the browser's bars around it, or of an
// installed app's status or title bar, and the WebGL context it takes away and gives back. The JavaScript side is
// web/imlui.lib.js. Elsewhere the functions do nothing.
module;

#include <cstdint>

#include <SDL3/SDL.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
extern "C" void imlui_web_watch_insets();
extern "C" void imlui_web_set_color(std::uint32_t rgb);
extern "C" void imlui_web_watch_graphics(bool on);
#endif

export module imlui.platform.web_page;

import std;

export namespace imlui::platform {

/// What the screen covers on each side, in window coordinates.
struct PageInsets {
    int top = 0, right = 0, bottom = 0, left = 0;
    bool operator==(const PageInsets&) const = default;
};

/// Follows the page's insets for `window`, which fills the page: each change is an SDL_EVENT_WINDOW_SAFE_AREA_CHANGED.
/// pageInsets() is right from here on. nullptr: the window is gone, no more events.
void watchPageInsets(SDL_Window* window);
[[nodiscard]] PageInsets pageInsets();

/// Follows the WebGL context of `window`'s canvas, which the browser may take away at any time (a GPU reset, too many
/// contexts in its tabs): an SDL_EVENT_RENDER_DEVICE_LOST then, and an SDL_EVENT_RENDER_DEVICE_RESET when it gives it
/// back, empty. The page tells the user when that takes long. nullptr: the window is gone, no more events.
void watchPageGraphics(SDL_Window* window);

/// The app's background (0xRRGGBB), for the bars around the page.
void setPageColor(std::uint32_t rgb);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

#if defined(__EMSCRIPTEN__)

namespace {
SDL_Window* watched = nullptr;
PageInsets insets;
SDL_Window* graphicsWindow = nullptr;
} // namespace

void reportPageInsets(PageInsets reported) {
    if (reported == insets) return;
    insets = reported;
    if (!watched) return;
    SDL_Event event{};
    event.type = SDL_EVENT_WINDOW_SAFE_AREA_CHANGED;
    event.window.windowID = SDL_GetWindowID(watched);
    SDL_PushEvent(&event);
}

void watchPageInsets(SDL_Window* window) {
    watched = window;
    if (window) imlui_web_watch_insets();
}

PageInsets pageInsets() { return insets; }

void reportPageGraphics(bool lost) {
    if (!graphicsWindow) return;
    SDL_Event event{};
    event.type = lost ? SDL_EVENT_RENDER_DEVICE_LOST : SDL_EVENT_RENDER_DEVICE_RESET;
    event.render.windowID = SDL_GetWindowID(graphicsWindow);
    SDL_PushEvent(&event);
}

void watchPageGraphics(SDL_Window* window) {
    graphicsWindow = window;
    imlui_web_watch_graphics(window != nullptr);
}

void setPageColor(std::uint32_t rgb) { imlui_web_set_color(rgb); }

#else

void watchPageInsets(SDL_Window*) {}
PageInsets pageInsets() { return {}; }
void watchPageGraphics(SDL_Window*) {}
void setPageColor(std::uint32_t) {}

#endif

} // namespace imlui::platform

#if defined(__EMSCRIPTEN__)
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_insets_changed(int top, int right, int bottom, int left) {
    imlui::platform::reportPageInsets({.top = top, .right = right, .bottom = bottom, .left = left});
}
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_graphics_changed(bool lost) { imlui::platform::reportPageGraphics(lost); }
#endif
