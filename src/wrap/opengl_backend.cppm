// The OpenGL 3.3 core renderer: an SDL GL context on the window, imgui_impl_opengl3 and imgui_impl_sdl3 for OpenGL.
// The only module that includes GL headers. On Android it is OpenGL ES 3.0 (every device since Android 4.3 has it,
// and there is no desktop OpenGL): an ES context, ES headers, and ImGui's ES 3 shaders (external/CMakeLists.txt
// defines IMGUI_IMPL_OPENGL_ES3 for the backend).
module;

#include <SDL3/SDL.h>
#if defined(__ANDROID__)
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
import imlui.platform.render_backend;
import imlui.platform.vertical_blank;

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

    void setVsync(bool on) override;
    void newFrame() override;
    void draw(ImDrawData* data, std::array<float, 3> clear) override;
    void renderPlatformWindows() override;
    bool present() override;

private:
    /// The few GL entry points called here, from the context's driver (SDL_GL_GetProcAddress), so nothing links the
    /// system's GL library (a Linux system without its dev package has no libGL.so to link; imgui_impl_opengl3 loads
    /// its own the same way).
    struct Gl {
        const GLubyte*(APIENTRY* getString)(GLenum) = nullptr;
        void(APIENTRY* viewport)(GLint, GLint, GLsizei, GLsizei) = nullptr;
        void(APIENTRY* clearColor)(GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
        void(APIENTRY* clear)(GLbitfield) = nullptr;
        GLenum(APIENTRY* getError)() = nullptr;
    };

    SDL_Window* m_window = nullptr;
    SDL_GLContext m_context = nullptr;
    Gl m_gl;
    bool m_vsync = true;
    std::optional<VerticalBlank> m_blank; ///< while attached
    /// How long this frame's draw() waited for the driver to finish the swap before it.
    std::chrono::duration<double> m_blocked{};
    bool m_platformReady = false;
    bool m_rendererReady = false;
    std::string m_device;  ///< GL_RENDERER, for description() and info()
    std::string m_version; ///< GL_VERSION, for info()
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

OpenGLBackend::~OpenGLBackend() { detach(); }

namespace {

#if defined(__ANDROID__)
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
#if defined(__ANDROID__)
    info.gles = true;
#endif
    info.version = m_version;
    info.device = m_device;
    return info;
}

SDL_WindowFlags OpenGLBackend::prepareWindow() {
    // Read by SDL_CreateWindow (the pixel format) and when the context is created; they stay set for the
    // multi-viewport windows imgui_impl_sdl3 creates.
#if defined(__ANDROID__)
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
    m_context = SDL_GL_CreateContext(window);
    if (!m_context) {
        log::write(log::Level::Warn, std::format("SDL_GL_CreateContext: {}", SDL_GetError()), "sdl");
        return false;
    }
    m_window = window;
    SDL_GL_MakeCurrent(window, m_context);
    setVsync(vsync);
    m_blank.emplace();
    const auto load = [](auto& entry, const char* name) {
        entry = reinterpret_cast<std::remove_reference_t<decltype(entry)>>(SDL_GL_GetProcAddress(name));
        return entry != nullptr;
    };
    if (!(load(m_gl.getString, "glGetString") && load(m_gl.viewport, "glViewport") &&
          load(m_gl.clearColor, "glClearColor") && load(m_gl.clear, "glClear") && load(m_gl.getError, "glGetError"))) {
        log::write(log::Level::Warn, std::format("SDL_GL_GetProcAddress: {}", SDL_GetError()), "sdl");
        detach();
        return false;
    }
    if (const auto* renderer = reinterpret_cast<const char*>(m_gl.getString(GL_RENDERER))) m_device = renderer;
    if (const auto* version = reinterpret_cast<const char*>(m_gl.getString(GL_VERSION))) m_version = version;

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
    return true;
}

void OpenGLBackend::detach() {
    if (m_rendererReady) ImGui_ImplOpenGL3_Shutdown();
    if (m_platformReady) ImGui_ImplSDL3_Shutdown();
    m_rendererReady = m_platformReady = false;
    m_blank.reset();
    if (m_context) SDL_GL_DestroyContext(m_context);
    m_context = nullptr;
    m_window = nullptr;
    m_gl = {};
}

void OpenGLBackend::setVsync(bool on) {
    m_vsync = on;
    SDL_GL_SetSwapInterval(on ? 1 : 0);
}

void OpenGLBackend::newFrame() { ImGui_ImplOpenGL3_NewFrame(); }

void OpenGLBackend::draw(ImDrawData* data, std::array<float, 3> clear) {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(m_window, &w, &h);
    if (m_vsync) {
        // A driver that swaps on a thread of its own answers when it is done with the last frame.
        const auto start = std::chrono::steady_clock::now();
        m_gl.getError();
        m_blocked += std::chrono::steady_clock::now() - start;
    }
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

bool OpenGLBackend::present() {
    SDL_GL_SwapWindow(m_window);
    // The driver may swap later, on a thread of its own, and spin until it did: the time until then is slept here, and
    // the next frame sees the input up to the blank (imlui.platform.vertical_blank).
    if (m_vsync) m_blank->wait(m_window, m_blocked.count());
    m_blocked = {};
    return true;
}

} // namespace imlui::platform
