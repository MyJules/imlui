// The interface between platform::Window and a renderer: OpenGL 3.3 (imlui.platform.opengl_backend) or SDL_GPU
// (imlui.platform.gpu_backend). The window owns the SDL window, the events and the ImGui context; a backend owns what
// draws into the window (a GL context, a GPU device and its claim on the window) and the ImGui backends that go with
// it. Only the wrappers in src/wrap see it: SDL and ImGui types are in its interface.
module;

#include <SDL3/SDL.h>
#include "imgui.h"

export module imlui.platform.render_backend;

import std;

import imlui.platform.graphics_api;

export namespace imlui::platform {

class RenderBackend {
public:
    RenderBackend() = default;
    virtual ~RenderBackend();
    RenderBackend(const RenderBackend&) = delete;
    RenderBackend& operator=(const RenderBackend&) = delete;

    /// The API in use: OpenGL, Direct3D12, Vulkan or Metal (never Auto or Gpu).
    [[nodiscard]] virtual GraphicsApi api() const = 0;
    /// What the log says about it: the API and the device (`OpenGL 3.3 (NVIDIA GeForce ...)`).
    [[nodiscard]] virtual std::string description() const = 0;
    /// What it is, for the app (RendererInfo; Window::rendererInfo() fills in `requested` and `fallback`). After
    /// attach(): the device and version come from the context or the device.
    [[nodiscard]] virtual RendererInfo info() const = 0;
    /// Sets what SDL_CreateWindow reads for this renderer (OpenGL's pixel format attributes) and returns the window
    /// flags it needs (SDL_WINDOW_OPENGL for OpenGL). Called before each window attach() is given.
    virtual SDL_WindowFlags prepareWindow() = 0;

    /// Starts rendering into `window`, created after prepareWindow() with its flags: the context or the device's claim
    /// on it, and the ImGui platform (imgui_impl_sdl3) and renderer backends. Returns false (and logs why) when it
    /// can't; then nothing is left to undo.
    virtual bool attach(SDL_Window* window, bool vsync) = 0;
    /// Undoes attach(), before the window is destroyed. The ImGui context stays.
    virtual void detach() = 0;

    /// The device or context is gone with everything made on it (a driver update, a GPU reset, an unplugged GPU), not
    /// just a window that can't be drawn into for now (minimized, or Android's surface away). Drawing does nothing from
    /// then on; only restart() helps. Cheap: asked several times a frame.
    [[nodiscard]] virtual bool lost() = 0;
    /// After a loss: detach(), then attach() to `window` (its flags as before) with a device or context of its own
    /// again. ImGui's textures that have their pixels are uploaded again by the next frame; the owner of the others
    /// drops them before it. False (and the reason logged) when it can't now; it may be called again.
    virtual bool restart(SDL_Window* window, bool vsync) = 0;
    /// The longest side in pixels a texture may have on this device.
    [[nodiscard]] virtual int maxTextureSize() = 0;

    /// Waits for vertical blanks when presenting (or not).
    virtual void setVsync(bool on) = 0;
    /// The renderer backend's part of ImGui::NewFrame (before the platform backend's).
    virtual void newFrame() = 0;
    /// Draws `data` (ImGui::Render()'s) over a background cleared to `clear` (sRGB, 0..1), into the frame present()
    /// shows. Creates and updates the textures the frame asked for (new glyphs, images), also when the frame is drawn
    /// again before it's shown, which replaces it.
    virtual void draw(ImDrawData* data, std::array<float, 3> clear) = 0;
    /// Draws the secondary viewports (multi-viewports) for the frame draw() ended last.
    virtual void renderPlatformWindows() = 0;
    /// The app is back on the screen (Android): the window may have another surface than the one drawn into last.
    /// Default: nothing (SDL_GPU's looks for itself, imlui.platform.surface_claim).
    virtual void surfaceRenewed() {}
    /// Shows the frame draw() drew last. False when it isn't (all) on the screen, but the next frame can be (on Android
    /// SDL_GPU claimed the window again after its surface was lost, or OpenGL ES's is new or had the old size): the
    /// window then renders another one without waiting for input.
    virtual bool present() = 0;
    /// Reads back the window's next frame that present() shows, its main window only, and calls `done` with it from
    /// inside that present(); a later request replaces an earlier one that hasn't run. A frame that isn't shown (lost,
    /// minimized) waits for the next. Default: `done` at once with an error (a backend that can't).
    virtual void captureNextPresent(std::function<void(FrameCapture)> done);
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

RenderBackend::~RenderBackend() = default;

void RenderBackend::captureNextPresent(std::function<void(FrameCapture)> done) {
    if (done) done(FrameCapture::failed("this renderer can't read its frames back"));
}

} // namespace imlui::platform
