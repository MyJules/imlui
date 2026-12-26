// An SDL_GPU device of a test's own, without a window, and the pixels of its textures read back: for the texture uploads
// (gpu_texture_uploads_test.cpp). Test-only (built into imlui_tests).
module;

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>

#include "imgui.h"

export module imlui.test.gpu_device;

import std;

export namespace imlui::test {

class GpuDevice {
public:
    /// `driver` as SDL names it ("vulkan"), or the one SDL picks (Direct3D 12 first on Windows); none when the machine
    /// has no GPU it can drive.
    explicit GpuDevice(const char* driver = nullptr);
    ~GpuDevice();
    GpuDevice(const GpuDevice&) = delete;
    GpuDevice& operator=(const GpuDevice&) = delete;

    [[nodiscard]] SDL_GPUDevice* get() const { return m_device; }
    /// Why there is none (SDL_GetError()).
    [[nodiscard]] const std::string& error() const { return m_error; }
    /// The RGBA pixels of the texture ImGui knows by `id` (an SDL_GPUTexture*), `width` x `height`, row after row; empty
    /// when the device can't read it.
    [[nodiscard]] std::vector<std::uint8_t> read(ImTextureID id, int width, int height) const;

private:
    SDL_GPUDevice* m_device = nullptr;
    bool m_video = false; ///< SDL's video subsystem started for it
    std::string m_error;
};

} // namespace imlui::test

module :private;

namespace imlui::test {

GpuDevice::GpuDevice(const char* driver) {
    // SDL_GPU's drivers ask for the video subsystem, window or not.
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        m_error = SDL_GetError();
        return;
    }
    m_video = true;
    m_device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXBC | SDL_GPU_SHADERFORMAT_MSL,
                                   false, driver);
    if (!m_device) m_error = SDL_GetError();
}

GpuDevice::~GpuDevice() {
    if (m_device) SDL_DestroyGPUDevice(m_device);
    // All of SDL, as platform::Window does: SDL_QuitSubSystem leaves allocations the exit-time leak report counts.
    if (m_video) SDL_Quit();
}

std::vector<std::uint8_t> GpuDevice::read(ImTextureID id, int width, int height) const {
    const std::size_t size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    info.size = static_cast<Uint32>(size);
    SDL_GPUTransferBuffer* buffer = SDL_CreateGPUTransferBuffer(m_device, &info);
    if (!buffer) return {};
    std::vector<std::uint8_t> pixels;
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(m_device);
    if (commands) {
        SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
        SDL_GPUTextureRegion from{};
        from.texture = reinterpret_cast<SDL_GPUTexture*>(static_cast<std::uintptr_t>(id));
        from.w = static_cast<Uint32>(width);
        from.h = static_cast<Uint32>(height);
        from.d = 1;
        SDL_GPUTextureTransferInfo to{};
        to.transfer_buffer = buffer;
        SDL_DownloadFromGPUTexture(pass, &from, &to);
        SDL_EndGPUCopyPass(pass);
        if (SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands)) {
            SDL_WaitForGPUFences(m_device, true, &fence, 1);
            SDL_ReleaseGPUFence(m_device, fence);
            if (const auto* mapped = static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(m_device, buffer, false))) {
                pixels.assign(mapped, mapped + size);
                SDL_UnmapGPUTransferBuffer(m_device, buffer);
            }
        }
    }
    SDL_ReleaseGPUTransferBuffer(m_device, buffer);
    return pixels;
}

} // namespace imlui::test
