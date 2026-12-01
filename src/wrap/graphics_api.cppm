// The graphics API a window renders with: what ApplicationWindow's `renderer` prop (or IMLUI_RENDERER) asks for, and
// what the window ended up with. No third-party code: the renderers themselves are imlui.platform.opengl_backend and
// imlui.platform.gpu_backend.
export module imlui.platform.graphics_api;

import std;

export namespace imlui::platform {

/// A renderer: asked for (any value) or in use (OpenGL, Direct3D12, Vulkan, Metal).
enum class GraphicsApi {
    Auto,       ///< the platform's default (defaultGraphicsApi())
    OpenGL,     ///< OpenGL 3.3 core (imgui_impl_opengl3)
    Gpu,        ///< SDL_GPU with the driver SDL picks for the platform (imgui_impl_sdlgpu3)
    Direct3D12, ///< SDL_GPU on Direct3D 12 (Windows)
    Vulkan,     ///< SDL_GPU on Vulkan
    Metal,      ///< SDL_GPU on Metal (macOS, iOS)
};

/// The prop's value for `api`: "auto", "opengl", "gpu", "direct3d12", "vulkan", "metal".
[[nodiscard]] std::string_view graphicsApiName(GraphicsApi api);
/// The API a prop value names (graphicsApiName's names, any case); nullopt for anything else.
[[nodiscard]] std::optional<GraphicsApi> parseGraphicsApi(std::string_view name);
/// What GraphicsApi::Auto means on this platform.
[[nodiscard]] GraphicsApi defaultGraphicsApi();
/// The API is SDL_GPU (with SDL's driver or a given one).
[[nodiscard]] bool isGpuApi(GraphicsApi api);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

constexpr std::array<std::pair<GraphicsApi, std::string_view>, 6> names{{
    {GraphicsApi::Auto, "auto"},
    {GraphicsApi::OpenGL, "opengl"},
    {GraphicsApi::Gpu, "gpu"},
    {GraphicsApi::Direct3D12, "direct3d12"},
    {GraphicsApi::Vulkan, "vulkan"},
    {GraphicsApi::Metal, "metal"},
}};

} // namespace

std::string_view graphicsApiName(GraphicsApi api) {
    for (const auto& [value, name] : names)
        if (value == api) return name;
    return "auto";
}

std::optional<GraphicsApi> parseGraphicsApi(std::string_view name) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    for (const auto& [value, known] : names)
        if (std::ranges::equal(name, known, {}, lower)) return value;
    return std::nullopt;
}

GraphicsApi defaultGraphicsApi() {
    // Windows: SDL_GPU on Direct3D 12. Its memory stays flat where OpenGL's driver keeps a framebuffer pool per window
    // size and creeps by a few MB an hour (the soak tests), for a higher start (about 15 MB of working set on a small
    // app) and about 0.2 s more to open. Named rather than "gpu": SDL may pick Vulkan, about twice Direct3D 12's memory.
    // Elsewhere OpenGL 3.3 until SDL_GPU is checked there. See docs/architecture.md (Renderers, the default).
#if defined(_WIN32)
    return GraphicsApi::Direct3D12;
#else
    return GraphicsApi::OpenGL;
#endif
}

bool isGpuApi(GraphicsApi api) {
    return api == GraphicsApi::Gpu || api == GraphicsApi::Direct3D12 || api == GraphicsApi::Vulkan ||
           api == GraphicsApi::Metal;
}

} // namespace imlui::platform
