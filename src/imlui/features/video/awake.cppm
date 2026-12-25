// The screen kept on while a video is watched. Each video that plays where it is seen holds it; the first asks the
// system, the last lets go. The window backend asks (OsServices::keepScreenOn), in a browser the page's wake lock
// (web/video.lib.js); where there is neither, the count is all there is.
// Main thread only.
export module imlui.features.video.awake;

import std;

import imlui.platform.os_services;

export namespace imlui::video {

/// One video's hold on the screen.
class ScreenHold {
public:
    ScreenHold() = default;
    ~ScreenHold() { hold(false); }
    ScreenHold(const ScreenHold&) = delete;
    ScreenHold& operator=(const ScreenHold&) = delete;
    ScreenHold(ScreenHold&&) = delete;
    ScreenHold& operator=(ScreenHold&&) = delete;

    void hold(bool on);
    [[nodiscard]] bool holds() const { return m_holds; }

private:
    bool m_holds = false;
};

/// How many hold it.
[[nodiscard]] int screenHolds();

} // namespace imlui::video

module :private;

#if defined(__EMSCRIPTEN__)
extern "C" void imlui_web_video_awake(bool on); // web/video.lib.js
#endif

namespace imlui::video {

namespace {

int heldBy = 0;

void keepScreenOn(bool on) {
#if defined(__EMSCRIPTEN__)
    imlui_web_video_awake(on);
#else
    if (const auto keep = platform::osServices().keepScreenOn) keep(on);
#endif
}

} // namespace

void ScreenHold::hold(bool on) {
    if (on == m_holds) return;
    m_holds = on;
    heldBy += on ? 1 : -1;
    if (heldBy == (on ? 1 : 0)) keepScreenOn(on);
}

int screenHolds() { return heldBy; }

} // namespace imlui::video
