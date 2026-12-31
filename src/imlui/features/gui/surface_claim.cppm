// SDL_GPU's claim of a window whose surface the system takes away and makes anew, as Android does whenever the app
// leaves the screen, from another thread and in the middle of a frame.
//
// SDL makes a new Vulkan surface by itself, but destroys the lost one first and keeps its handle when there is no new
// one to be had: whatever comes next, another frame or giving the window back, destroys it a second time, and the app
// is gone (SDL 3.4.20, VULKAN_INTERNAL_AcquireSwapchainTexture). So SDL is never asked for an image of a surface that
// was lost before: the claim is given up first, while SDL's handle is still a surface, and made again on the window's
// new one. Knows no SDL, so its tests can lose the surface at every step.
export module imlui.platform.surface_claim;

import std;

export namespace imlui::platform {

class SurfaceClaim {
public:
    /// What it takes of SDL and the system.
    struct Calls {
        /// What the window's surface is made of now (Android's ANativeWindow), null while there is nothing.
        std::function<void*()> source;
        /// Whether `source`, of which the held claim's surface was made, still takes pictures. One that doesn't never
        /// does again.
        std::function<bool(void* source)> takesPictures;
        std::function<bool()> claim; ///< makes a surface; the error is SDL's
        std::function<void()> release;
    };

    explicit SurfaceClaim(Calls calls) : m_calls{std::move(calls)} {}

    [[nodiscard]] bool held() const { return m_held; }
    /// Claims the window; false when it can't be, with nothing held.
    bool take();
    /// Gives the window back; nothing when it isn't held.
    void release();
    /// Whether the held claim's surface was lost: to ask before SDL is asked for an image or a new swapchain. One that
    /// is lost right after the answer is no harm: SDL then gives no image, once, and does nothing to the surface until
    /// it is asked again.
    [[nodiscard]] bool lost() const;

private:
    Calls m_calls;
    /// What the held claim's surface was made of, which keeps it alive: no other has its address.
    void* m_source = nullptr;
    bool m_held = false;
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

bool SurfaceClaim::take() {
    if (m_held) return true;
    m_source = m_calls.source();
    m_held = m_calls.claim();
    // Another one came while the surface was made: which of the two it is of isn't known.
    if (m_held && m_calls.source() != m_source) release();
    return m_held;
}

void SurfaceClaim::release() {
    if (std::exchange(m_held, false)) m_calls.release();
}

bool SurfaceClaim::lost() const {
    // The system takes the source from the window before the surface goes, so the first look tells nearly always.
    return m_held && (m_calls.source() != m_source || !m_calls.takesPictures(m_source));
}

} // namespace imlui::platform
