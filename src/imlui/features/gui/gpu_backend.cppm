// The SDL_GPU renderer (Direct3D 12, Vulkan or Metal): an SDL GPU device that claims the window, imgui_impl_sdlgpu3
// and imgui_impl_sdl3 for SDL_GPU. With imlui.platform.gpu_texture_uploads (its texture uploads) and
// imlui.platform.gpu_shader_pictures (pictures through a shader), the only modules that include SDL_gpu.h.
module;

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_vulkan.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlgpu3.h"

#if defined(__ANDROID__)
#include <android/native_window.h>
#endif

export module imlui.platform.gpu_backend;

import std;

import imlui.log;
import imlui.platform.startup;
import imlui.platform.gpu_shader_pictures;
import imlui.platform.gpu_texture_uploads;
import imlui.platform.graphics_api;
import imlui.platform.render_backend;
import imlui.platform.surface_claim;

export namespace imlui::platform {

class GpuBackend final : public RenderBackend {
public:
    /// A device for `requested` (GraphicsApi::Gpu: the driver SDL picks, Direct3D 12 first on Windows), or null (and
    /// a warning logged) when SDL has no such driver or the GPU can't run it.
    [[nodiscard]] static std::unique_ptr<GpuBackend> create(GraphicsApi requested);
    /// create(requested), started on another thread for the window to open with once the program has loaded, which it
    /// does meanwhile: the device is most of a window's opening time (about 0.25 s on Direct3D 12). Direct3D 12 only,
    /// whose creation touches nothing of SDL's video state (Vulkan's loads its library into it); for another API, or
    /// on another platform, the future is invalid (nothing started). SDL's video must be initialized.
    struct Background {
        std::unique_ptr<GpuBackend> backend; ///< null: no device (logged)
        double startedMs = 0, finishedMs = 0; ///< on the startup timeline (imlui.platform.startup)
    };
    [[nodiscard]] static std::future<Background> createInBackground(GraphicsApi requested);

    ~GpuBackend() override;
    GpuBackend(const GpuBackend&) = delete;
    GpuBackend& operator=(const GpuBackend&) = delete;

    [[nodiscard]] GraphicsApi api() const override { return m_info.api; }
    [[nodiscard]] std::string description() const override;
    [[nodiscard]] RendererInfo info() const override { return m_info; }
    SDL_WindowFlags prepareWindow() override;

    bool attach(SDL_Window* window, bool vsync) override;
    void detach() override;
    [[nodiscard]] bool lost() override;
    bool restart(SDL_Window* window, bool vsync) override;
    [[nodiscard]] int maxTextureSize() override;

    void setVsync(bool on) override;
    void newFrame() override;
    void draw(ImDrawData* data, std::array<float, 3> clear) override;
    void renderPlatformWindows() override;
    bool present() override;
    void captureNextPresent(std::function<void(FrameCapture)> done) override { m_capture = std::move(done); }

private:
    /// A device for `requested`, or null (and a warning logged). `again`: one was lost.
    [[nodiscard]] static SDL_GPUDevice* createDevice(GraphicsApi requested, bool again = false);
    explicit GpuBackend(SDL_GPUDevice* device);
    /// Reads m_info from the device.
    void readInfo();
    /// A call that should work on any frame failed: logged once, and several in a row are a lost device.
    void frameFailed(std::string_view what);
    /// The present mode for vsync on (VSYNC) or off (MAILBOX, else IMMEDIATE, where the window supports them).
    [[nodiscard]] SDL_GPUPresentMode presentMode(bool vsync) const;
    /// Android: gives up the claim on a surface that was lost (imlui.platform.surface_claim), and claims the window
    /// again on its new one (a new Vulkan surface and swapchain). True when the window is claimed.
    bool reclaim();

    [[nodiscard]] SurfaceClaim::Calls surfaceCalls();

    /// The off-screen copy of a frame captureNextPresent() reads back: a texture like the swapchain's that the frame is
    /// drawn into too (a swapchain texture can't be read), and the buffer it's downloaded to.
    struct CaptureTarget {
        SDL_GPUTexture* texture = nullptr;
        SDL_GPUTransferBuffer* download = nullptr;
        SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_INVALID;
        std::uint32_t width = 0, height = 0;
    };
    /// Records the draw of `data` into `target`, cleared to `clear`, in `commands` (after
    /// ImGui_ImplSDLGPU3_PrepareDrawData).
    void recordDraw(ImDrawData* data, SDL_GPUCommandBuffer* commands, SDL_GPUTexture* target, SDL_FColor clear);
    /// ImGui_ImplSDLGPU3_RenderWindow(), which would keep from the shader pictures what it records into.
    void renderPlatformWindow(ImGuiViewport* viewport);
    /// Records the frame's draw into a new CaptureTarget of `width` x `height` and its download, in `commands` (after
    /// ImGui_ImplSDLGPU3_PrepareDrawData). Its texture and buffer are null, and `error` says why, when it can't.
    [[nodiscard]] CaptureTarget recordCapture(SDL_GPUCommandBuffer* commands, std::uint32_t width, std::uint32_t height,
                                              std::string& error);
    /// The pixels of `target` once `fence` is signaled, and its texture and buffer released.
    [[nodiscard]] FrameCapture finishCapture(CaptureTarget target, SDL_GPUFence* fence);

    SDL_GPUDevice* m_device = nullptr; ///< null after a restart() that failed
    RendererInfo m_info;               ///< the device's, also while there is none
    /// The fence of an empty submission made by attach(). Once signaled it stays so for as long as the device lives
    /// (see lost()).
    SDL_GPUFence* m_canary = nullptr;
    bool m_canarySignaled = false;
    bool m_lost = false;
    std::optional<int> m_maxTextureSize; ///< maxTextureSize(), once asked
    SDL_Window* m_window = nullptr;
    SurfaceClaim m_claim{surfaceCalls()}; ///< on m_window
    bool m_platformReady = false;
    bool m_rendererReady = false;
    ImDrawData* m_drawData = nullptr; ///< what draw() was given last: ImGui's, valid until the next NewFrame
    /// Creates and updates ImGui's textures, a frame's in a batch; while the backends are attached.
    std::unique_ptr<GpuTextureUploader> m_uploader;
    std::unique_ptr<GpuShaderPictures> m_shaderPictures; ///< while the backends are attached
    /// draw()'s textures failed (GpuTextureUploads::failed): the frame isn't drawn, as ImGui's backend would assert
    /// making them its way. Counts as a failed frame (frameFailed()), and present() then keeps the count going.
    bool m_texturesFailed = false;
    std::array<float, 3> m_clear{};
    bool m_failureLogged = false; ///< a frame that couldn't be presented was logged once
    int m_failures = 0;           ///< frameFailed()s in a row
    static constexpr int maxFailures = 3;
    bool m_vsync = true;          ///< setVsync()'s, for a window claimed again
    int m_reclaims = 0;           ///< reclaim()s since a frame was last shown
    static constexpr int maxReclaims = 3;
    std::function<void(FrameCapture)> m_capture; ///< captureNextPresent()'s, until a frame is shown
    /// The claimed window's present mode: VSYNC as SDL_ClaimWindowForGPUDevice makes the swapchain. Unknown after
    /// SDL_SetGPUSwapchainParameters failed (its Vulkan driver keeps the new mode though the rebuild failed): the next
    /// setVsync() asks SDL whatever the mode.
    std::optional<SDL_GPUPresentMode> m_presentMode = SDL_GPU_PRESENTMODE_VSYNC;
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

// The few of Vulkan's types and functions the largest texture size takes, without its headers (not a build dependency).
#if defined(_WIN32)
#define IMLUI_VULKAN_CALL __stdcall // VKAPI_PTR
#else
#define IMLUI_VULKAN_CALL
#endif
struct VulkanInstanceData;
struct VulkanPhysicalDeviceData;
using VulkanInstance = VulkanInstanceData*;
using VulkanPhysicalDevice = VulkanPhysicalDeviceData*;
/// VkInstanceCreateInfo.
struct VulkanInstanceCreateInfo {
    int type = 1; ///< VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO
    const void* next = nullptr;
    std::uint32_t flags = 0;
    const void* application = nullptr;
    std::uint32_t layerCount = 0;
    const char* const* layers = nullptr;
    std::uint32_t extensionCount = 0;
    const char* const* extensions = nullptr;
};
/// The start of VkPhysicalDeviceProperties, then room for the rest of it (824 bytes).
struct VulkanDeviceProperties {
    std::uint32_t apiVersion = 0, driverVersion = 0, vendor = 0, device = 0;
    int deviceType = 0;
    std::array<char, 256> name{};
    std::array<std::uint8_t, 16> pipelineCache{};
    alignas(8) std::uint32_t maxImageDimension1D = 0; ///< VkPhysicalDeviceLimits starts here
    std::uint32_t maxImageDimension2D = 0;
    std::array<std::byte, 1024> rest{};
};

/// The longest side of a 2D texture on the Vulkan device called `name`; what every Vulkan device has when it isn't
/// found. An instance of its own asks, a few ms (SDL's isn't given out).
int vulkanMaxTextureSize(std::string_view name) {
    constexpr int guaranteed = 4096;
    if (!SDL_Vulkan_LoadLibrary(nullptr)) return guaranteed;
    struct Unload {
        ~Unload() { SDL_Vulkan_UnloadLibrary(); }
    } unload;
    using Function = void(IMLUI_VULKAN_CALL*)();
    const auto getProc = reinterpret_cast<Function(IMLUI_VULKAN_CALL*)(VulkanInstance, const char*)>(
        SDL_Vulkan_GetVkGetInstanceProcAddr());
    if (!getProc) return guaranteed;
    const auto load = [&](auto& entry, VulkanInstance instance, const char* function) {
        entry = reinterpret_cast<std::remove_reference_t<decltype(entry)>>(getProc(instance, function));
        return entry != nullptr;
    };
    int(IMLUI_VULKAN_CALL * createInstance)(const VulkanInstanceCreateInfo*, const void*, VulkanInstance*) = nullptr;
    const VulkanInstanceCreateInfo info;
    VulkanInstance instance = nullptr;
    if (!load(createInstance, nullptr, "vkCreateInstance") || createInstance(&info, nullptr, &instance) != 0)
        return guaranteed;
    void(IMLUI_VULKAN_CALL * destroyInstance)(VulkanInstance, const void*) = nullptr;
    int(IMLUI_VULKAN_CALL * enumerateDevices)(VulkanInstance, std::uint32_t*, VulkanPhysicalDevice*) = nullptr;
    void(IMLUI_VULKAN_CALL * getProperties)(VulkanPhysicalDevice, VulkanDeviceProperties*) = nullptr;
    int size = guaranteed;
    if (load(enumerateDevices, instance, "vkEnumeratePhysicalDevices") &&
        load(getProperties, instance, "vkGetPhysicalDeviceProperties")) {
        std::array<VulkanPhysicalDevice, 16> devices{};
        auto count = static_cast<std::uint32_t>(devices.size());
        enumerateDevices(instance, &count, devices.data());
        count = std::min(count, static_cast<std::uint32_t>(devices.size()));
        for (const VulkanPhysicalDevice device : std::span{devices}.first(count)) {
            VulkanDeviceProperties properties;
            getProperties(device, &properties);
            if (name == properties.name.data()) size = static_cast<int>(properties.maxImageDimension2D);
        }
    }
    if (load(destroyInstance, instance, "vkDestroyInstance")) destroyInstance(instance, nullptr);
    return size;
}

} // namespace

std::unique_ptr<GpuBackend> GpuBackend::create(GraphicsApi requested) {
    SDL_GPUDevice* device = createDevice(requested);
    startup::mark("GPU device");
    return device ? std::unique_ptr<GpuBackend>{new GpuBackend{device}} : nullptr;
}

SDL_GPUDevice* GpuBackend::createDevice(GraphicsApi requested, bool again) {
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
    bool supported = true;
    if (again && requested == GraphicsApi::Direct3D12) {
        // While anything in the process still holds the removed device, Direct3D 12 refuses a new one, and SDL's
        // creation then reads memory it has freed. Its check for the driver fails cleanly; naming a DXIL shader is what
        // has it create a device to look at.
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL_BOOLEAN, true);
        supported = SDL_GPUSupportsProperties(props);
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL_BOOLEAN, false);
    }
    SDL_GPUDevice* device = supported ? SDL_CreateGPUDeviceWithProperties(props) : nullptr;
    SDL_DestroyProperties(props);
    if (!device) {
        log::write(log::Level::Warn,
                   std::format("SDL_GPU ({}): no device: {}", driver ? driver : "any driver", SDL_GetError()), "sdl");
    }
    return device;
}

std::future<GpuBackend::Background> GpuBackend::createInBackground(GraphicsApi requested) {
#if defined(_WIN32)
    // A driver named in SDL_HINT_GPU_DRIVER wins over the one asked for: it could be Vulkan.
    if (requested != GraphicsApi::Direct3D12 || SDL_GetHint(SDL_HINT_GPU_DRIVER)) return {};
    return std::async(std::launch::async, [] {
        Background made;
        made.startedMs = startup::now();
        // Not create(): the startup timeline is the main thread's (the window marks this when it takes the device).
        if (SDL_GPUDevice* device = createDevice(GraphicsApi::Direct3D12))
            made.backend = std::unique_ptr<GpuBackend>{new GpuBackend{device}};
        made.finishedMs = startup::now();
        // What SDL keeps for this thread (its error message: "Failed loading WinPixEventRuntime.dll"): SDL frees it only
        // for the threads it made itself.
        SDL_CleanupTLS();
        return made;
    });
#else
    (void)requested;
    return {};
#endif
}

GpuBackend::GpuBackend(SDL_GPUDevice* device) : m_device{device} { readInfo(); }

GpuBackend::~GpuBackend() {
    detach();
    if (m_device) SDL_DestroyGPUDevice(m_device);
}

std::string GpuBackend::description() const {
    const std::string_view driver = m_info.driver.empty() ? "?" : std::string_view{m_info.driver};
    return m_info.device.empty() ? std::format("SDL_GPU {}", driver)
                                 : std::format("SDL_GPU {} ({})", driver, m_info.device);
}

void GpuBackend::readInfo() {
    RendererInfo info;
    if (const char* driver = SDL_GetGPUDeviceDriver(m_device)) info.driver = driver;
    info.api = info.driver == "direct3d12" ? GraphicsApi::Direct3D12
               : info.driver == "vulkan"   ? GraphicsApi::Vulkan
               : info.driver == "metal"    ? GraphicsApi::Metal
                                           : GraphicsApi::Gpu; // a driver SDL added later
    const SDL_PropertiesID props = SDL_GetGPUDeviceProperties(m_device);
    if (const char* version = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, nullptr))
        info.version = version;
    if (const char* name = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_NAME_STRING, nullptr)) info.device = name;
    m_info = std::move(info);
}

SDL_WindowFlags GpuBackend::prepareWindow() {
    // Any window will do: SDL_ClaimWindowForGPUDevice makes the swapchain (and for Metal the view) itself.
    return 0;
}

bool GpuBackend::attach(SDL_Window* window, bool vsync) {
    m_window = window;
    const bool claimed = m_claim.take();
    startup::mark("swapchain (SDL_ClaimWindowForGPUDevice)");
    if (!claimed) {
        log::write(log::Level::Warn, std::format("SDL_ClaimWindowForGPUDevice: {}", SDL_GetError()), "sdl");
        m_window = nullptr;
        return false;
    }
    m_presentMode = SDL_GPU_PRESENTMODE_VSYNC;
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
    startup::mark("ImGui's SDL_GPU backend");
    if (!m_rendererReady) {
        log::warn("the ImGui SDL_GPU backends didn't start");
        detach();
        return false;
    }
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(m_device);
    m_canary = commands ? SDL_SubmitGPUCommandBufferAndAcquireFence(commands) : nullptr;
    if (!m_canary) {
        log::write(log::Level::Warn, std::format("the SDL_GPU device takes no commands: {}", SDL_GetError()), "sdl");
        detach();
        return false;
    }
    m_uploader = std::make_unique<GpuTextureUploader>(m_device);
    m_shaderPictures = std::make_unique<GpuShaderPictures>(m_device, info.ColorTargetFormat);
    return true;
}

bool GpuBackend::lost() {
    // SDL_GPU has no call that tells, and ImGui's backend asserts (which ends the app) or writes to null when the device
    // gives it no buffer or texture, so this is asked before every call of its that uses the device. The canary answers
    // without a driver call on Direct3D 12: removing a device sets all its fences to UINT64_MAX, which isn't the value
    // SDL waits for, so a fence that was signaled no longer is. With Vulkan, vkGetFenceStatus may say
    // VK_ERROR_DEVICE_LOST, which is false here too; if it doesn't, the frames fail (frameFailed()).
    if (m_lost || !m_canary) return m_lost;
    if (SDL_QueryGPUFence(m_device, m_canary))
        m_canarySignaled = true;
    else if (m_canarySignaled)
        m_lost = true;
    return m_lost;
}

void GpuBackend::frameFailed(std::string_view what) {
    if (!std::exchange(m_failureLogged, true))
        log::write(log::Level::Warn, std::format("{}: {}", what, SDL_GetError()), "sdl");
    if (++m_failures >= maxFailures) m_lost = true;
}

bool GpuBackend::restart(SDL_Window* window, bool vsync) {
    detach();
    if (m_device) SDL_DestroyGPUDevice(m_device);
    m_lost = m_failureLogged = false;
    m_failures = m_reclaims = 0;
    m_maxTextureSize.reset();
    // The driver it ran on, which may have been SDL's choice: the window's description and the app's info stay right.
    m_device = createDevice(m_info.api, true);
    if (!m_device) return false;
    readInfo(); // the GPU may be another one now
    return attach(window, vsync);
}

void GpuBackend::detach() {
    // Nothing of the device's may still be in use by a frame in flight when the backend releases its objects.
    if (m_device && (m_rendererReady || m_claim.held())) SDL_WaitForGPUIdle(m_device);
    if (m_canary) SDL_ReleaseGPUFence(m_device, m_canary);
    m_canary = nullptr;
    m_canarySignaled = false;
    m_uploader.reset();
    m_shaderPictures.reset();
    m_texturesFailed = false;
    if (m_rendererReady) ImGui_ImplSDLGPU3_Shutdown();
    if (m_platformReady) ImGui_ImplSDL3_Shutdown();
    m_rendererReady = m_platformReady = false;
    m_claim.release();
    m_window = nullptr;
    m_drawData = nullptr;
}

int GpuBackend::maxTextureSize() {
    // SDL_GPU doesn't tell. Direct3D 12's feature level 11_0 and the Metal GPUs SDL_GPU runs on have 16384; Vulkan's
    // drivers have at least 4096 and say how much more.
    if (!m_maxTextureSize)
        m_maxTextureSize = m_info.api == GraphicsApi::Vulkan ? vulkanMaxTextureSize(m_info.device) : 16384;
    return *m_maxTextureSize;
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
    if (!m_claim.held() || lost()) return;
#if defined(__ANDROID__)
    if (m_claim.lost()) return; // the claim of the next frame has it
#endif
    // Only a change: SDL's Vulkan driver waits for the GPU and rebuilds the swapchain on every call, Metal's waits,
    // and Direct3D 12's does both when the present mode changes.
    const SDL_GPUPresentMode mode = presentMode(on);
    if (mode == m_presentMode) return;
    if (SDL_SetGPUSwapchainParameters(m_device, m_window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode)) {
        m_presentMode = mode;
    } else {
        m_presentMode.reset();
        log::write(log::Level::Warn, std::format("SDL_SetGPUSwapchainParameters: {}", SDL_GetError()), "sdl");
    }
}

void GpuBackend::newFrame() {
    if (lost()) return;
    ImGui_ImplSDLGPU3_NewFrame(); // creates the pipeline before the first frame
    if (m_shaderPictures) m_shaderPictures->newFrame();
}

void GpuBackend::draw(ImDrawData* data, std::array<float, 3> clear) {
    // The frame is recorded in present(): a frame drawn again before it's shown only replaces the draw data. The
    // textures it asked for are created and updated now, so a frame that is replaced still gets its new glyphs and
    // images, and a texture to destroy goes, as with OpenGL. A frame's uploads go in a batch through a staging buffer
    // that is kept (GpuTextureUploader), not a command buffer and a transfer buffer each as
    // ImGui_ImplSDLGPU3_UpdateTexture() does them: hundreds of images at once kept SDL's and the driver's memory at
    // hundreds of those for good. Should the device not take them all, the frame isn't drawn (m_texturesFailed): a
    // device that keeps failing is a lost one.
    m_drawData = data;
    m_clear = clear;
    m_texturesFailed = false;
    if (lost() || !m_uploader || !data || !data->Textures) return;
    const ImVector<ImTextureData*>& textures = *data->Textures;
    m_texturesFailed = m_uploader->update(std::span{textures.Data, static_cast<std::size_t>(textures.Size)}).failed;
    if (m_texturesFailed) frameFailed("texture uploads");
}

void GpuBackend::renderPlatformWindows() {
    // ImGui::RenderPlatformWindowsDefault(), asking before each window. (SDL_GPU presents as it submits: ImGui's backend
    // has no swap.)
    if (m_texturesFailed) return; // see present()
    ImGuiPlatformIO& io = ImGui::GetPlatformIO();
    for (ImGuiViewport* viewport : std::span{io.Viewports.begin(), io.Viewports.end()}.subspan(1)) {
        if (lost()) return;
        if (!(viewport->Flags & ImGuiViewportFlags_IsMinimized) && io.Renderer_RenderWindow)
            renderPlatformWindow(viewport);
    }
}

void GpuBackend::renderPlatformWindow(ImGuiViewport* viewport) {
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(m_device);
    if (!commands) return; // present() is about to find out
    SDL_Window* window =
        SDL_GetWindowFromID(static_cast<SDL_WindowID>(reinterpret_cast<std::uintptr_t>(viewport->PlatformHandle)));
    SDL_GPUTexture* target = nullptr;
    SDL_AcquireGPUSwapchainTexture(commands, window, &target, nullptr, nullptr);
    if (target) {
        ImGui_ImplSDLGPU3_PrepareDrawData(viewport->DrawData, commands);
        recordDraw(viewport->DrawData, commands, target, {0.0f, 0.0f, 0.0f, 1.0f});
    }
    SDL_SubmitGPUCommandBuffer(commands);
}

void GpuBackend::recordDraw(ImDrawData* data, SDL_GPUCommandBuffer* commands, SDL_GPUTexture* target,
                            SDL_FColor clear) {
    SDL_GPUColorTargetInfo color{};
    color.texture = target;
    color.clear_color = clear;
    color.load_op = SDL_GPU_LOADOP_CLEAR;
    color.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &color, 1, nullptr);
    m_shaderPictures->recordsInto(commands, pass);
    ImGui_ImplSDLGPU3_RenderDrawData(data, commands, pass);
    SDL_EndGPURenderPass(pass);
}

SurfaceClaim::Calls GpuBackend::surfaceCalls() {
    return {
        .source = [this]() -> void* {
#if defined(__ANDROID__)
            return SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER,
                                          nullptr);
#else
            return m_window; // its surface lasts as long as it does
#endif
        },
        .takesPictures =
            [](void* source) {
#if defined(__ANDROID__)
                // An error for one that Android abandoned.
                return ANativeWindow_getWidth(static_cast<ANativeWindow*>(source)) >= 0;
#else
                return source != nullptr;
#endif
            },
        .claim = [this] { return SDL_ClaimWindowForGPUDevice(m_device, m_window); },
        .release = [this] { SDL_ReleaseWindowFromGPUDevice(m_device, m_window); }, // waits for the GPU
    };
}

bool GpuBackend::reclaim() {
    m_claim.release();
    // No surface yet (between surfaceDestroyed and the next surfaceCreated): tried again at the next frame.
    if (!SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr))
        return false;
    if (!m_claim.take()) {
        log::write(log::Level::Warn, std::format("SDL_ClaimWindowForGPUDevice (again): {}", SDL_GetError()), "sdl");
        return false;
    }
    m_presentMode = SDL_GPU_PRESENTMODE_VSYNC;
    setVsync(m_vsync);
    log::info("the window's surface was lost: SDL_GPU claimed the window again");
    return true;
}

bool GpuBackend::present() {
    if (lost()) return true; // nor may SDL resize the swapchain of a lost device: it fails half-way
    // Not drawn: its textures aren't all there. Not a frame shown either, so frameFailed()'s count goes on.
    if (m_texturesFailed) return true;
#if defined(__ANDROID__)
    // Claimed again, this frame shows; else there is no surface yet, and nothing to show on.
    if ((!m_claim.held() || m_claim.lost()) && !reclaim()) return true;
#endif
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(m_device);
    if (!commands) {
        frameFailed("SDL_AcquireGPUCommandBuffer");
        return true;
    }
    // Waits for a swapchain image (the vertical blank with vsync). None while the window is minimized or hidden.
    SDL_GPUTexture* target = nullptr;
    std::uint32_t width = 0, height = 0;
    const bool acquired = SDL_WaitAndAcquireGPUSwapchainTexture(commands, m_window, &target, &width, &height);
#if defined(__ANDROID__)
    if (!target && !(SDL_GetWindowFlags(m_window) & SDL_WINDOW_HIDDEN)) {
        // The surface went since the look above. SDL may call that a success, and would destroy the surface at the next
        // call: the claim is given up now. This frame is lost; once the window is claimed again the next one shows.
        if (!acquired && !std::exchange(m_failureLogged, true))
            log::write(log::Level::Warn, std::format("SDL_WaitAndAcquireGPUSwapchainTexture: {}", SDL_GetError()),
                       "sdl");
        SDL_SubmitGPUCommandBuffer(commands); // empty
        if (lost()) return true;
        return !reclaim() || ++m_reclaims > maxReclaims; // a surface that keeps failing: no frame loop on it
    }
#endif
    if (!acquired) {
        SDL_SubmitGPUCommandBuffer(commands);
        frameFailed("SDL_WaitAndAcquireGPUSwapchainTexture");
        return true;
    }
    CaptureTarget capture;
    std::string captureError;
    const bool capturing = m_capture && target && m_drawData && !lost();
    if (target && m_drawData && !lost()) { // asked again: the wait above is where a frame spends its time
        // The vertices and indices go up in a copy pass, which can't be inside the render pass.
        ImGui_ImplSDLGPU3_PrepareDrawData(m_drawData, commands);
        if (capturing) capture = recordCapture(commands, width, height, captureError);
        recordDraw(m_drawData, commands, target, {m_clear[0], m_clear[1], m_clear[2], 1.0f});
    }
    if (capturing) {
        // Waited for at once: a capture is a tool's, not a frame loop's (the frame is shown as it's read back).
        SDL_GPUFence* fence = capture.texture ? SDL_SubmitGPUCommandBufferAndAcquireFence(commands) : nullptr;
        const bool submitted = fence || (!capture.texture && SDL_SubmitGPUCommandBuffer(commands));
        FrameCapture frame = capture.texture ? finishCapture(capture, fence) : FrameCapture::failed(captureError);
        if (capture.texture && !fence)
            frame.error = std::format("SDL_SubmitGPUCommandBufferAndAcquireFence: {}", SDL_GetError());
        std::exchange(m_capture, nullptr)(std::move(frame));
        if (!submitted) {
            frameFailed("SDL_SubmitGPUCommandBuffer");
            return true;
        }
    } else if (!SDL_SubmitGPUCommandBuffer(commands)) {
        frameFailed("SDL_SubmitGPUCommandBuffer");
        return true;
    }
    m_failures = 0;
    if (target) m_reclaims = 0;
    return true;
}

GpuBackend::CaptureTarget GpuBackend::recordCapture(SDL_GPUCommandBuffer* commands, std::uint32_t width,
                                                    std::uint32_t height, std::string& error) {
    CaptureTarget c;
    c.format = SDL_GetGPUSwapchainTextureFormat(m_device, m_window);
    c.width = width;
    c.height = height;
    SDL_GPUTextureCreateInfo texture{};
    texture.type = SDL_GPU_TEXTURETYPE_2D;
    texture.format = c.format; // the pipeline ImGui's backend made is for this format
    texture.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    texture.width = width;
    texture.height = height;
    texture.layer_count_or_depth = 1;
    texture.num_levels = 1;
    texture.sample_count = SDL_GPU_SAMPLECOUNT_1;
    c.texture = SDL_CreateGPUTexture(m_device, &texture);
    SDL_GPUTransferBufferCreateInfo buffer{};
    buffer.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    buffer.size = SDL_CalculateGPUTextureFormatSize(c.format, width, height, 1);
    c.download = c.texture ? SDL_CreateGPUTransferBuffer(m_device, &buffer) : nullptr;
    if (!c.texture || !c.download) {
        error = std::format("can't make the capture's texture: {}", SDL_GetError());
        if (c.texture) SDL_ReleaseGPUTexture(m_device, c.texture);
        return {};
    }
    recordDraw(m_drawData, commands, c.texture, {m_clear[0], m_clear[1], m_clear[2], 1.0f});
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureRegion region{};
    region.texture = c.texture;
    region.w = width;
    region.h = height;
    region.d = 1;
    SDL_GPUTextureTransferInfo to{};
    to.transfer_buffer = c.download;
    SDL_DownloadFromGPUTexture(copy, &region, &to);
    SDL_EndGPUCopyPass(copy);
    return c;
}

FrameCapture GpuBackend::finishCapture(CaptureTarget c, SDL_GPUFence* fence) {
    FrameCapture frame;
    if (fence) {
        SDL_WaitForGPUFences(m_device, true, &fence, 1);
        SDL_ReleaseGPUFence(m_device, fence);
        const bool bgra =
            c.format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || c.format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
        const bool rgba =
            c.format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM || c.format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB;
        const auto* pixels = static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(m_device, c.download, false));
        if (!pixels) {
            frame.error = std::format("SDL_MapGPUTransferBuffer: {}", SDL_GetError());
        } else if (!bgra && !rgba) {
            frame.error = std::format("can't read a swapchain of format {}", static_cast<int>(c.format));
        } else {
            frame.width = static_cast<int>(c.width);
            frame.height = static_cast<int>(c.height);
            frame.rgba.assign(pixels, pixels + std::size_t{c.width} * c.height * 4);
            for (std::size_t i = 0; i < frame.rgba.size(); i += 4) {
                if (bgra) std::swap(frame.rgba[i], frame.rgba[i + 2]);
                frame.rgba[i + 3] = 255; // the window is opaque, whatever the blending left in alpha
            }
        }
        if (pixels) SDL_UnmapGPUTransferBuffer(m_device, c.download);
    }
    SDL_ReleaseGPUTransferBuffer(m_device, c.download);
    SDL_ReleaseGPUTexture(m_device, c.texture);
    return frame;
}

} // namespace imlui::platform
