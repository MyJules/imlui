// Which frames an app sees of those OpenGL ES swapped into Android's surface: a page that doesn't move draws no other
// by itself, so one that isn't on the screen has to be followed by another. Knows neither SDL nor EGL, for its tests.
export module imlui.platform.surface_frames;

export namespace imlui::platform {

class SurfaceFrames {
public:
    /// Frames of the wrong size in a row after which shown() asks for no more: a surface that never gets the window's
    /// size must not keep an idle app drawing.
    static constexpr int maxMisfits = 3;

    /// The window may have another surface, whose first frame can be lost: SDL makes the EGL surface on Java's thread,
    /// and on the Android emulator its first buffer only reaches the renderer with that thread's next EGL call.
    void renewed() {
        m_first = true;
        m_misfits = 0;
    }

    /// Whether the frame just swapped is the one to stay on the screen; false: draw it once more. `fits`: the surface
    /// had the window's size. It takes a new one (a rotation) with its next buffer, so the frame drawn first is cut
    /// off.
    [[nodiscard]] bool shown(bool fits);

private:
    bool m_first = false; ///< not at the start: SDL makes that surface on the thread that draws
    int m_misfits = 0;
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

bool SurfaceFrames::shown(bool fits) {
    const bool first = m_first;
    m_first = false;
    if (fits) {
        m_misfits = 0;
        return !first;
    }
    if (m_misfits >= maxMisfits) return true;
    ++m_misfits;
    return false;
}

} // namespace imlui::platform
