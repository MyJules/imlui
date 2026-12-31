// The OpenGL 3.3 core renderer: an SDL GL context on the window, imgui_impl_opengl3 and imgui_impl_sdl3 for OpenGL.
// With imlui.platform.opengl_shader_pictures (pictures through a shader), the only module that includes GL headers. On
// Android it is OpenGL ES 3.0 (every device since Android 4.3 has it, and there is no desktop OpenGL): an ES context,
// ES headers, and ImGui's ES 3 shaders (external/CMakeLists.txt defines IMGUI_IMPL_OPENGL_ES3 for the backend).
module;

#include <SDL3/SDL.h>
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
#if defined(__ANDROID__)
#include <EGL/egl.h> // the enums and types, for fitsSurface()
#endif
#include <GLES3/gl3.h> // the ES types and enums; the functions are loaded below, as on the desktop
// The Gl table's calling convention: the desktop headers call it APIENTRY, the ES headers GL_APIENTRY.
#if !defined(APIENTRY)
#define APIENTRY GL_APIENTRY
#endif
#else
#include <SDL3/SDL_opengl.h>
#endif
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

export module imlui.platform.opengl_backend;

import std;

import imlui.log;
import imlui.platform.graphics_api;
import imlui.platform.opengl_shader_pictures;
import imlui.platform.render_backend;
import imlui.platform.surface_frames;

export namespace imlui::platform {

class OpenGLBackend final : public RenderBackend {
public:
    OpenGLBackend() = default;
    ~OpenGLBackend() override;
    OpenGLBackend(const OpenGLBackend&) = delete;
    OpenGLBackend& operator=(const OpenGLBackend&) = delete;

    [[nodiscard]] GraphicsApi api() const override { return GraphicsApi::OpenGL; }
    [[nodiscard]] std::string description() const override;
    [[nodiscard]] RendererInfo info() const override;
    SDL_WindowFlags prepareWindow() override;

    bool attach(SDL_Window* window, bool vsync) override;
    void detach() override;
    [[nodiscard]] bool lost() override { return false; } // SDL's events tell (Android, a browser); see Window
    bool restart(SDL_Window* window, bool vsync) override;
    [[nodiscard]] int maxTextureSize() override { return m_maxTextureSize; }

    void setVsync(bool on) override;
    void newFrame() override;
    void draw(ImDrawData* data, std::array<float, 3> clear) override;
    void renderPlatformWindows() override;
    void surfaceRenewed() override { m_frames.renewed(); }
    bool present() override;
    void captureNextPresent(std::function<void(FrameCapture)> done) override { m_capture = std::move(done); }

private:
    /// The few GL entry points called here, from the context's driver (SDL_GL_GetProcAddress), so nothing links the
    /// system's GL library (a Linux system without its dev package has no libGL.so to link; imgui_impl_opengl3 loads
    /// its own the same way).
    struct Gl {
        const GLubyte*(APIENTRY* getString)(GLenum) = nullptr;
        void(APIENTRY* viewport)(GLint, GLint, GLsizei, GLsizei) = nullptr;
        void(APIENTRY* clearColor)(GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
        void(APIENTRY* clear)(GLbitfield) = nullptr;
        void(APIENTRY* getIntegerv)(GLenum, GLint*) = nullptr;
        // For captureNextPresent(): loaded with the others, but a driver without them only can't capture.
        void(APIENTRY* readPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*) = nullptr;
        void(APIENTRY* pixelStorei)(GLenum, GLint) = nullptr;
    };

    /// The back buffer's pixels, read before the swap (the default framebuffer, which ImGui's backend leaves bound).
    [[nodiscard]] FrameCapture readBackBuffer() const;

    /// Whether the surface drawn into has the window's size (Android's gets a new one with its next buffer).
    [[nodiscard]] bool fitsSurface() const;

    /// Shuts the ImGui backends down; the context stays.
    void stopImGui();

    SDL_Window* m_window = nullptr;
    SDL_GLContext m_context = nullptr;
    Gl m_gl;
    bool m_platformReady = false;
    bool m_rendererReady = false;
    std::string m_device;  ///< GL_RENDERER, for description() and info()
    std::string m_version; ///< GL_VERSION, for info()
    int m_maxTextureSize = 0;
    SurfaceFrames m_frames;
    std::function<void(FrameCapture)> m_capture;            ///< captureNextPresent()'s, until a frame is shown
    std::unique_ptr<OpenGLShaderPictures> m_shaderPictures; ///< while the backends run; none in a browser
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

OpenGLBackend::~OpenGLBackend() { detach(); }

namespace {

#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
constexpr std::string_view apiName = "OpenGL ES 3.0";
constexpr const char* glslVersion = "#version 300 es"; // ImGui's shaders for ES 3
#else
constexpr std::string_view apiName = "OpenGL 3.3";
constexpr const char* glslVersion = "#version 330";
#endif

} // namespace

std::string OpenGLBackend::description() const {
    return m_device.empty() ? std::string{apiName} : std::format("{} ({})", apiName, m_device);
}

RendererInfo OpenGLBackend::info() const {
    RendererInfo info;
    info.api = GraphicsApi::OpenGL;
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
    info.gles = true;
#endif
    info.version = m_version;
    info.device = m_device;
    return info;
}

SDL_WindowFlags OpenGLBackend::prepareWindow() {
    // Read by SDL_CreateWindow (the pixel format) and when the context is created; they stay set for the
    // multi-viewport windows imgui_impl_sdl3 creates.
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
    // An ES context through EGL. No forward-compatible flag: it's a desktop OpenGL flag, which EGL_KHR_create_context
    // makes an error for an ES context.
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    return SDL_WINDOW_OPENGL;
}

bool OpenGLBackend::attach(SDL_Window* window, bool vsync) {
    if (!m_context) m_context = SDL_GL_CreateContext(window); // restart() may have one
    if (!m_context) {
        log::write(log::Level::Warn, std::format("SDL_GL_CreateContext: {}", SDL_GetError()), "sdl");
        return false;
    }
    m_window = window;
    SDL_GL_MakeCurrent(window, m_context);
    SDL_GL_SetSwapInterval(vsync ? 1 : 0);
    const auto load = [](auto& entry, const char* name) {
        entry = reinterpret_cast<std::remove_reference_t<decltype(entry)>>(SDL_GL_GetProcAddress(name));
        return entry != nullptr;
    };
    if (!(load(m_gl.getString, "glGetString") && load(m_gl.viewport, "glViewport") &&
          load(m_gl.clearColor, "glClearColor") && load(m_gl.clear, "glClear") &&
          load(m_gl.getIntegerv, "glGetIntegerv"))) {
        log::write(log::Level::Warn, std::format("SDL_GL_GetProcAddress: {}", SDL_GetError()), "sdl");
        detach();
        return false;
    }
    load(m_gl.readPixels, "glReadPixels");
    load(m_gl.pixelStorei, "glPixelStorei");
    if (const auto* renderer = reinterpret_cast<const char*>(m_gl.getString(GL_RENDERER))) m_device = renderer;
    if (const auto* version = reinterpret_cast<const char*>(m_gl.getString(GL_VERSION))) m_version = version;
    GLint maxTextureSize = 0;
    m_gl.getIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    m_maxTextureSize = maxTextureSize;

    // Clipboard and the IME are the platform backend's (ImGui's platform IO): it starts SDL's text input on the window
    // while ImGui wants text (a focused text field) and stops it after, and places the IME's candidate window at the
    // caret.
    m_platformReady = ImGui_ImplSDL3_InitForOpenGL(window, m_context);
    m_rendererReady = m_platformReady && ImGui_ImplOpenGL3_Init(glslVersion);
    if (!m_rendererReady) {
        log::warn("the ImGui OpenGL backends didn't start");
        detach();
        return false;
    }
#if !defined(__EMSCRIPTEN__) // whose videos come in RGB
    m_shaderPictures = std::make_unique<OpenGLShaderPictures>();
#endif
    return true;
}

void OpenGLBackend::stopImGui() {
    m_shaderPictures.reset();
    if (m_rendererReady) ImGui_ImplOpenGL3_Shutdown();
    if (m_platformReady) ImGui_ImplSDL3_Shutdown();
    m_rendererReady = m_platformReady = false;
}

void OpenGLBackend::detach() {
    stopImGui();
    if (m_context) SDL_GL_DestroyContext(m_context);
    m_context = nullptr;
    m_window = nullptr;
    m_gl = {};
}

bool OpenGLBackend::restart(SDL_Window* window, bool vsync) {
    // What the ImGui backend deletes here went with the old context; the new one has no objects yet, and GL ignores
    // names it doesn't know.
    stopImGui();
#if !defined(__EMSCRIPTEN__)
    // Android: SDL has made a context in place of the lost one and made it current. Otherwise a new one is made here.
    const SDL_GLContext current = SDL_GL_GetCurrentContext();
    if (m_context) SDL_GL_DestroyContext(m_context);
    m_context = current != m_context ? current : nullptr;
#endif // A browser gives the same context back, empty.
    return attach(window, vsync);
}

void OpenGLBackend::setVsync(bool on) { SDL_GL_SetSwapInterval(on ? 1 : 0); }

void OpenGLBackend::newFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    if (m_shaderPictures) m_shaderPictures->newFrame();
}

void OpenGLBackend::draw(ImDrawData* data, std::array<float, 3> clear) {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(m_window, &w, &h);
    m_gl.viewport(0, 0, w, h);
    m_gl.clearColor(clear[0], clear[1], clear[2], 1.0f);
    m_gl.clear(GL_COLOR_BUFFER_BIT);
    // The textures the frame asked for are created and updated in here.
    ImGui_ImplOpenGL3_RenderDrawData(data);
}

void OpenGLBackend::renderPlatformWindows() {
    // Each secondary window has a context of its own (swap interval 0: no extra vertical blank per window); then the
    // app window's is current again.
    ImGui::RenderPlatformWindowsDefault();
    SDL_GL_MakeCurrent(m_window, m_context);
}

FrameCapture OpenGLBackend::readBackBuffer() const {
    FrameCapture frame;
    if (!m_gl.readPixels || !m_gl.pixelStorei) {
        frame.error = "the OpenGL driver has no glReadPixels";
        return frame;
    }
    SDL_GetWindowSizeInPixels(m_window, &frame.width, &frame.height);
    if (frame.width <= 0 || frame.height <= 0) {
        frame.error = "the window has no pixels";
        return frame;
    }
    const auto row = static_cast<std::size_t>(frame.width) * 4;
    std::vector<std::uint8_t> bottomUp(row * static_cast<std::size_t>(frame.height));
    m_gl.pixelStorei(GL_PACK_ALIGNMENT, 1);
    m_gl.readPixels(0, 0, frame.width, frame.height, GL_RGBA, GL_UNSIGNED_BYTE, bottomUp.data());
    // GL's rows start at the bottom; the alpha the blending left in the buffer isn't the window's (it's opaque).
    frame.rgba.resize(bottomUp.size());
    for (std::size_t y = 0; y < static_cast<std::size_t>(frame.height); ++y)
        std::memcpy(frame.rgba.data() + y * row, bottomUp.data() + (bottomUp.size() - (y + 1) * row), row);
    for (std::size_t i = 3; i < frame.rgba.size(); i += 4)
        frame.rgba[i] = 255;
    return frame;
}

bool OpenGLBackend::present() {
    if (m_capture) std::exchange(m_capture, nullptr)(readBackBuffer());
    const bool fits = fitsSurface(); // before the swap, which takes the next buffer
    SDL_GL_SwapWindow(m_window);
    return m_frames.shown(fits);
}

bool OpenGLBackend::fitsSurface() const {
#if defined(__ANDROID__)
    // SDL_EGL_GetWindowSurface() knows none on Android.
    static const auto current =
        reinterpret_cast<EGLSurface(EGLAPIENTRY*)(EGLint)>(SDL_EGL_GetProcAddress("eglGetCurrentSurface"));
    static const auto query = reinterpret_cast<EGLBoolean(EGLAPIENTRY*)(EGLDisplay, EGLSurface, EGLint, EGLint*)>(
        SDL_EGL_GetProcAddress("eglQuerySurface"));
    if (!current || !query) return true;
    const EGLDisplay display = SDL_EGL_GetCurrentDisplay();
    const EGLSurface surface = current(EGL_DRAW);
    EGLint width = 0, height = 0;
    if (!query(display, surface, EGL_WIDTH, &width) || !query(display, surface, EGL_HEIGHT, &height))
        return true; // not known: as if it did
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(m_window, &w, &h);
    return width == w && height == h;
#else
    return true;
#endif
}

} // namespace imlui::platform
