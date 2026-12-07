// The SDL_GPU renderer (Direct3D 12, Vulkan or Metal): an SDL GPU device that claims the window, imgui_impl_sdlgpu3
// and imgui_impl_sdl3 for SDL_GPU. The only module that includes SDL_gpu.h.
module;

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlgpu3.h"

export module imlui.platform.gpu_backend;

import std;

import imlui.log;
import imlui.platform.graphics_api;
import imlui.platform.render_backend;

export namespace imlui::platform {

class GpuBackend final : public RenderBackend {
public:
    /// A device for `requested` (GraphicsApi::Gpu: the driver SDL picks, Direct3D 12 first on Windows), or null (and
    /// a warning logged) when SDL has no such driver or the GPU can't run it.
    [[nodiscard]] static std::unique_ptr<GpuBackend> create(GraphicsApi requested);

    ~GpuBackend() override;
    GpuBackend(const GpuBackend&) = delete;
    GpuBackend& operator=(const GpuBackend&) = delete;

    [[nodiscard]] GraphicsApi api() const override;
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
    explicit GpuBackend(SDL_GPUDevice* device);
    /// The present mode for vsync on (VSYNC) or off (MAILBOX, else IMMEDIATE, where the window supports them).
    [[nodiscard]] SDL_GPUPresentMode presentMode(bool vsync) const;
    /// Android: claims the window again (a new Vulkan surface and swapchain) after its surface was lost. True when
    /// the window is claimed.
    bool reclaim();

    SDL_GPUDevice* m_device = nullptr;
    SDL_Window* m_window = nullptr;
    bool m_claimed = false;
    bool m_platformReady = false;
    bool m_rendererReady = false;
    ImDrawData* m_drawData = nullptr; ///< what draw() was given last: ImGui's, valid until the next NewFrame
    std::array<float, 3> m_clear{};
    bool m_failureLogged = false; ///< a frame that couldn't be presented was logged once
    bool m_vsync = true;          ///< setVsync()'s, for a window claimed again
    int m_reclaims = 0;           ///< reclaim()s since a frame was last shown
    static constexpr int maxReclaims = 3;
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

std::unique_ptr<GpuBackend> GpuBackend::create(GraphicsApi requested) {
    const char* driver = nullptr;
    switch (requested) {
    case GraphicsApi::Direct3D12: driver = "direct3d12"; break;
    case GraphicsApi::Vulkan: driver = "vulkan"; break;
    case GraphicsApi::Metal: driver = "metal"; break;
    default: break; // SDL's order: Metal, Direct3D 12, Vulkan (the first the platform has and the GPU runs)
    }
    const SDL_PropertiesID props = SDL_CreateProperties();
    // The shader formats imgui_impl_sdlgpu3 ships (imgui_impl_sdlgpu3_shaders.h): one of them for each driver.
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXBC_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_METALLIB_BOOLEAN, true);
    // The debug layers aren't installed on a user's machine (and SDL fails over them only for some drivers).
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, false);
    // At most 8 storage resources across the shader stages (ImGui's shaders have none). On Windows 11, SDL then doesn't
    // create a Direct3D 12 device only to look at its features and throw it away before the real one, which takes as
    // long again; and Intel's Haswell and Broadwell GPUs get a device.
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_D3D12_ALLOW_FEWER_RESOURCE_SLOTS_BOOLEAN, true);
    // A software Vulkan (lavapipe) is slower than OpenGL on the same machine, which the window falls back to.
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_VULKAN_REQUIRE_HARDWARE_ACCELERATION_BOOLEAN, true);
#if defined(__ANDROID__)
    // Vulkan features SDL_GPU asks for by default and imgui_impl_sdlgpu3 never uses (no clip distances, no indirect
    // draws, no anisotropic sampler), which mobile GPUs often lack: without them more devices get a device instead of
    // the OpenGL ES fallback. Depth clamping stays: the backend's pipeline turns depth clipping off, which needs it.
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_INDIRECT_DRAW_FIRST_INSTANCE_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_ANISOTROPY_BOOLEAN, false);
#endif
    if (driver) SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, driver);
    SDL_GPUDevice* device = SDL_CreateGPUDeviceWithProperties(props);
    SDL_DestroyProperties(props);
    if (!device) {
        log::write(log::Level::Warn,
                   std::format("SDL_GPU ({}): no device: {}", driver ? driver : "any driver", SDL_GetError()), "sdl");
        return nullptr;
    }
    return std::unique_ptr<GpuBackend>{new GpuBackend{device}};
}

GpuBackend::GpuBackend(SDL_GPUDevice* device) : m_device{device} {}

GpuBackend::~GpuBackend() {
    detach();
    if (m_device) SDL_DestroyGPUDevice(m_device);
}

GraphicsApi GpuBackend::api() const {
    const std::string_view driver = SDL_GetGPUDeviceDriver(m_device);
    if (driver == "direct3d12") return GraphicsApi::Direct3D12;
    if (driver == "vulkan") return GraphicsApi::Vulkan;
    if (driver == "metal") return GraphicsApi::Metal;
    return GraphicsApi::Gpu; // a driver SDL added later
}

std::string GpuBackend::description() const {
    const char* driver = SDL_GetGPUDeviceDriver(m_device);
    const char* name =
        SDL_GetStringProperty(SDL_GetGPUDeviceProperties(m_device), SDL_PROP_GPU_DEVICE_NAME_STRING, nullptr);
    return name ? std::format("SDL_GPU {} ({})", driver ? driver : "?", name)
                : std::format("SDL_GPU {}", driver ? driver : "?");
}

RendererInfo GpuBackend::info() const {
    RendererInfo info;
    info.api = api();
    if (const char* driver = SDL_GetGPUDeviceDriver(m_device)) info.driver = driver;
    const SDL_PropertiesID props = SDL_GetGPUDeviceProperties(m_device);
    if (const char* version = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, nullptr))
        info.version = version;
    if (const char* name = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_NAME_STRING, nullptr)) info.device = name;
    return info;
}

SDL_WindowFlags GpuBackend::prepareWindow() {
    // Any window will do: SDL_ClaimWindowForGPUDevice makes the swapchain (and for Metal the view) itself.
    return 0;
}

bool GpuBackend::attach(SDL_Window* window, bool vsync) {
    if (!SDL_ClaimWindowForGPUDevice(m_device, window)) {
        log::write(log::Level::Warn, std::format("SDL_ClaimWindowForGPUDevice: {}", SDL_GetError()), "sdl");
        return false;
    }
    m_window = window;
    m_claimed = true;
    // SDR: an 8-bit UNORM swapchain (B8G8R8A8 on Direct3D 12 and most Vulkan drivers), not an sRGB one, so the
    // colors are written as they are, as OpenGL's default framebuffer has them: both renderers show the same pixels.
    setVsync(vsync);

    ImGui_ImplSDLGPU3_InitInfo info{};
    info.Device = m_device;
    info.ColorTargetFormat = SDL_GetGPUSwapchainTextureFormat(m_device, window);
    info.MSAASamples = SDL_GPU_SAMPLECOUNT_1;
    info.SwapchainComposition = SDL_GPU_SWAPCHAINCOMPOSITION_SDR;
    // The secondary viewports' windows: no vertical blank of their own, like OpenGL's (swap interval 0).
    info.PresentMode = presentMode(false);
    m_platformReady = ImGui_ImplSDL3_InitForSDLGPU(window);
    m_rendererReady = m_platformReady && ImGui_ImplSDLGPU3_Init(&info);
    if (!m_rendererReady) {
        log::warn("the ImGui SDL_GPU backends didn't start");
        detach();
        return false;
    }
    return true;
}

void GpuBackend::detach() {
    // Nothing of the device's may still be in use by a frame in flight when the backend releases its objects.
    if (m_device && (m_rendererReady || m_claimed)) SDL_WaitForGPUIdle(m_device);
    if (m_rendererReady) ImGui_ImplSDLGPU3_Shutdown();
    if (m_platformReady) ImGui_ImplSDL3_Shutdown();
    m_rendererReady = m_platformReady = false;
    if (m_claimed) SDL_ReleaseWindowFromGPUDevice(m_device, m_window);
    m_claimed = false;
    m_window = nullptr;
    m_drawData = nullptr;
}

SDL_GPUPresentMode GpuBackend::presentMode(bool vsync) const {
    if (vsync || !m_window) return SDL_GPU_PRESENTMODE_VSYNC;
    // MAILBOX shows the newest frame at the next vertical blank without waiting for it and without tearing;
    // IMMEDIATE may tear (a windowed app's frames go through the compositor on Windows and macOS anyway).
    if (SDL_WindowSupportsGPUPresentMode(m_device, m_window, SDL_GPU_PRESENTMODE_MAILBOX))
        return SDL_GPU_PRESENTMODE_MAILBOX;
    if (SDL_WindowSupportsGPUPresentMode(m_device, m_window, SDL_GPU_PRESENTMODE_IMMEDIATE))
        return SDL_GPU_PRESENTMODE_IMMEDIATE;
    return SDL_GPU_PRESENTMODE_VSYNC; // every driver has it
}

void GpuBackend::setVsync(bool on) {
    m_vsync = on;
    if (!m_claimed) return;
    if (!SDL_SetGPUSwapchainParameters(m_device, m_window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, presentMode(on)))
        log::write(log::Level::Warn, std::format("SDL_SetGPUSwapchainParameters: {}", SDL_GetError()), "sdl");
}

void GpuBackend::newFrame() { ImGui_ImplSDLGPU3_NewFrame(); }

void GpuBackend::draw(ImDrawData* data, std::array<float, 3> clear) {
    // The frame is recorded in present(): a frame drawn again before it's shown only replaces the draw data. The
    // textures it asked for are created and updated now (each upload is a command buffer of its own), so a frame
    // that is replaced still gets its new glyphs and images, and a texture to destroy goes, as with OpenGL.
    m_drawData = data;
    m_clear = clear;
    if (data && data->Textures)
        for (ImTextureData* texture : *data->Textures)
            if (texture->Status != ImTextureStatus_OK) ImGui_ImplSDLGPU3_UpdateTexture(texture);
}

void GpuBackend::renderPlatformWindows() { ImGui::RenderPlatformWindowsDefault(); }

bool GpuBackend::reclaim() {
    if (!m_window) return false;
    // SDL_GPU's Vulkan driver makes a new surface only when acquiring or presenting says VK_ERROR_SURFACE_LOST_KHR.
    // Android destroys the window's surface in the background (SDL keeps the Vulkan surface, on the old, abandoned
    // ANativeWindow); when the window's size changed meanwhile (a rotation), the first acquire after it rebuilds the
    // swapchain first, on the old surface: vkGetPhysicalDeviceSurfaceCapabilitiesKHR fails with SURFACE_LOST there,
    // which SDL doesn't take as a lost surface, so every later acquire fails the same way and the app stays black.
    // Releasing the window and claiming it again makes the surface from the current ANativeWindow.
    if (m_claimed) {
        SDL_WaitForGPUIdle(m_device);
        SDL_ReleaseWindowFromGPUDevice(m_device, m_window);
        m_claimed = false;
    }
    // No surface yet (between surfaceDestroyed and the next surfaceCreated): tried again at the next frame.
    if (!SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr))
        return false;
    if (!SDL_ClaimWindowForGPUDevice(m_device, m_window)) {
        log::write(log::Level::Warn, std::format("SDL_ClaimWindowForGPUDevice (again): {}", SDL_GetError()), "sdl");
        return false;
    }
    m_claimed = true;
    setVsync(m_vsync);
    log::info("the window's surface was lost: SDL_GPU claimed the window again");
    return true;
}

bool GpuBackend::present() {
#if defined(__ANDROID__)
    if (!m_claimed) return !reclaim(); // claimed again: the next frame shows (else no surface yet: nothing to show on)
#endif
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(m_device);
    if (!commands) {
        if (!std::exchange(m_failureLogged, true))
            log::write(log::Level::Warn, std::format("SDL_AcquireGPUCommandBuffer: {}", SDL_GetError()), "sdl");
        return true;
    }
    // Waits for a swapchain image (the vertical blank with vsync). None while the window is minimized or hidden.
    SDL_GPUTexture* target = nullptr;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, m_window, &target, nullptr, nullptr)) {
        if (!std::exchange(m_failureLogged, true))
            log::write(log::Level::Warn, std::format("SDL_WaitAndAcquireGPUSwapchainTexture: {}", SDL_GetError()),
                       "sdl");
#if defined(__ANDROID__)
        SDL_SubmitGPUCommandBuffer(commands); // empty, as a frame without a swapchain image
        // The surface is gone (see reclaim()): this frame is lost; once the window is claimed again the next one shows.
        return !reclaim() || ++m_reclaims > maxReclaims; // a surface that keeps failing: no frame loop on it
#endif
    }
    if (target && m_drawData) {
        // The vertices and indices go up in a copy pass, which can't be inside the render pass.
        ImGui_ImplSDLGPU3_PrepareDrawData(m_drawData, commands);
        SDL_GPUColorTargetInfo color{};
        color.texture = target;
        color.clear_color = SDL_FColor{m_clear[0], m_clear[1], m_clear[2], 1.0f};
        color.load_op = SDL_GPU_LOADOP_CLEAR;
        color.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &color, 1, nullptr);
        ImGui_ImplSDLGPU3_RenderDrawData(m_drawData, commands, pass);
        SDL_EndGPURenderPass(pass);
    }
    SDL_SubmitGPUCommandBuffer(commands);
    if (target) m_reclaims = 0;
    return true;
}

} // namespace imlui::platform
