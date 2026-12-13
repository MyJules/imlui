// ImGui's textures (ImTextureData: the font atlas, the image cache's images) on an SDL_GPU device: a frame's uploads
// batched through one staging buffer that is kept and reused. imgui_impl_sdlgpu3's ImGui_ImplSDLGPU3_UpdateTexture()
// submits a command buffer of its own for each texture, from one transfer buffer mapped with cycling: an app that shows
// hundreds of new images in a frame has hundreds of command buffers and transfer buffers in flight at once, and SDL's
// pools and the driver keep that memory for good (Direct3D 12 on NVIDIA: what upload memory a process had stays
// committed after it is released, whatever its buffers' sizes; measured). So the staging memory is one buffer of at
// most maxStagingBytes, and a batch larger than it goes in several submissions, each waiting for the one before. The
// textures are the backend's kind (ImTextureID the SDL_GPUTexture*, no BackendUserData), so its shutdown and its
// catch-up in ImGui_ImplSDLGPU3_PrepareDrawData() handle them as their own.
module;

#include <SDL3/SDL_gpu.h>
#include "imgui.h"

export module imlui.platform.gpu_texture_uploads;

import std;

import imlui.log;

export namespace imlui::platform {

/// What GpuTextureUploader::update() did.
struct GpuTextureUploads {
    int created = 0;     ///< textures created (WantCreate)
    int updated = 0;     ///< textures updated (WantUpdates)
    int destroyed = 0;   ///< textures destroyed (WantDestroy)
    int copies = 0;      ///< copies into textures: a rectangle each, or a band of rows of one too large for the buffer
    int submissions = 0; ///< command buffers submitted
    std::size_t bytes = 0; ///< staged, rows padded as Direct3D 12 copies them
    /// The device didn't take it all: a texture it didn't create, or a batch it didn't take (SDL_GetError() says why;
    /// logged once). The textures not done still want it, so the frame mustn't be drawn: ImGui's backend would make
    /// them its way in ImGui_ImplSDLGPU3_PrepareDrawData() and assert where the device gives it nothing.
    bool failed = false;
};

/// Does what ImGui's texture list asks of an SDL_GPU device, a frame at a time, through a staging buffer of its own.
/// Main thread only, as the renderer.
class GpuTextureUploader {
public:
    /// The most the staging buffer holds: a batch larger than it takes several submissions, a rectangle larger than it
    /// bands of rows. The buffer stays for the device's life, and so, by the driver, does what a larger one would
    /// cost (331 icons of 96 x 96: 4 MiB kept 3 MB more than 1 MiB, which takes 16 submissions for them). Each
    /// submission after a batch's first waits for the GPU to finish the one before, so a very large texture (a photo
    /// of tens of MB) uploads in 1 MiB bands with a wait each.
    static constexpr std::size_t maxStagingBytes = std::size_t{1} << 20;
    /// The least it is made with: the first batch's size rounded up to a power of two, at least this.
    static constexpr std::size_t minStagingBytes = std::size_t{256} << 10;

    /// `device` outlives the uploader, which is destroyed once the GPU is idle (SDL_WaitForGPUIdle).
    explicit GpuTextureUploader(SDL_GPUDevice* device);
    ~GpuTextureUploader();
    GpuTextureUploader(const GpuTextureUploader&) = delete;
    GpuTextureUploader& operator=(const GpuTextureUploader&) = delete;

    /// Does what `textures` ask (ImDrawData::Textures): creates the WantCreate ones and copies their pixels, copies the
    /// WantUpdates ones' rectangles (`Updates`, else `UpdateRect`), a copy pass per submission; then destroys the
    /// WantDestroy ones not used for a frame. Each status goes on as ImGui's backends do it. RGBA32 textures only (what
    /// the backend takes); another is left as it is and logged once.
    [[nodiscard]] GpuTextureUploads update(std::span<ImTextureData* const> textures);
    /// The staging buffer's size; 0 before the first upload.
    [[nodiscard]] std::size_t stagingBytes() const { return m_capacity; }

private:
    /// Waits until the GPU is done with the staging buffer. False when the device can't tell.
    bool waitForStaging();
    /// A staging buffer of at least `bytes` (at most maxStagingBytes). False when the device gives none.
    bool reserve(std::size_t bytes);

    SDL_GPUDevice* m_device;
    SDL_GPUTransferBuffer* m_staging = nullptr;
    std::size_t m_capacity = 0;
    SDL_GPUFence* m_fence = nullptr; ///< the last submission's, until it is waited for
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

/// Direct3D 12's alignments for a copy from a buffer into a texture (D3D12_TEXTURE_DATA_PITCH_ALIGNMENT and
/// D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT). SDL copies a region laid out otherwise into an upload buffer of its own
/// first, one per copy, on a driver without unrestricted pitches. Vulkan and Metal take them as they come.
constexpr std::size_t uploadRowAlignment = 256;
constexpr std::size_t uploadOffsetAlignment = 512;

constexpr std::size_t uploadAlign(std::size_t value, std::size_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

/// A texture that wants creating or updating.
struct UploadTexture {
    ImTextureData* data = nullptr;
    SDL_GPUTexture* created = nullptr; ///< for WantCreate; null when the device made none
    bool skipped = false;              ///< WantCreate without a texture: left as it is
    bool done = false;                 ///< its copies are all submitted, its status OK
};

/// A copy into a texture: a rectangle, or a band of its rows, and where it is staged.
struct UploadCopy {
    std::size_t texture = 0; ///< in the batch
    ImTextureRect rect{};
    std::size_t pitch = 0;  ///< bytes from one row to the next in the staging buffer
    std::size_t offset = 0; ///< in it, once staged
    [[nodiscard]] std::size_t size() const { return pitch * std::size_t{rect.h}; }
};

bool uploadFailureLogged = false;
bool uploadFormatLogged = false;

void uploadFailed(std::string_view what) {
    if (!std::exchange(uploadFailureLogged, true))
        log::write(log::Level::Warn, std::format("texture uploads: {}: {}", what, SDL_GetError()), "sdl");
}

SDL_GPUTexture* uploadGpuTexture(const ImTextureData& texture) {
    return reinterpret_cast<SDL_GPUTexture*>(static_cast<std::uintptr_t>(texture.GetTexID()));
}

/// `rect` of texture `texture` as copies: whole, or in bands of rows that each fit the largest staging buffer.
void uploadAddCopies(std::vector<UploadCopy>& copies, std::size_t texture, ImTextureRect rect) {
    if (rect.w == 0 || rect.h == 0) return;
    const std::size_t pitch = uploadAlign(std::size_t{rect.w} * 4, uploadRowAlignment);
    const std::size_t band = std::max<std::size_t>(1, GpuTextureUploader::maxStagingBytes / pitch);
    for (std::size_t y = 0; y < rect.h; y += band) {
        const std::size_t rows = std::min<std::size_t>(band, rect.h - y);
        const ImTextureRect part{rect.x, static_cast<unsigned short>(rect.y + y), rect.w,
                                 static_cast<unsigned short>(rows)};
        copies.push_back({texture, part, pitch, 0});
    }
}

SDL_GPUTexture* uploadCreateTexture(SDL_GPUDevice* device, const ImTextureData& data) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = static_cast<Uint32>(data.Width);
    info.height = static_cast<Uint32>(data.Height);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture* texture = SDL_CreateGPUTexture(device, &info);
    if (!texture) uploadFailed(std::format("SDL_CreateGPUTexture ({} x {})", data.Width, data.Height));
    return texture;
}

/// Its copies are submitted: the texture is ready to draw.
void uploadFinish(UploadTexture& texture, GpuTextureUploads& result) {
    if (texture.created) {
        texture.data->SetTexID(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(texture.created)));
        ++result.created;
    } else {
        ++result.updated;
    }
    texture.data->SetStatus(ImTextureStatus_OK);
    texture.done = true;
}

} // namespace

GpuTextureUploader::GpuTextureUploader(SDL_GPUDevice* device) : m_device{device} {}

GpuTextureUploader::~GpuTextureUploader() {
    if (m_fence) SDL_ReleaseGPUFence(m_device, m_fence);
    if (m_staging) SDL_ReleaseGPUTransferBuffer(m_device, m_staging);
}

bool GpuTextureUploader::waitForStaging() {
    if (!m_fence) return true;
    const bool ok = SDL_WaitForGPUFences(m_device, true, &m_fence, 1);
    if (!ok) uploadFailed("SDL_WaitForGPUFences");
    SDL_ReleaseGPUFence(m_device, m_fence);
    m_fence = nullptr;
    return ok;
}

bool GpuTextureUploader::reserve(std::size_t bytes) {
    if (bytes <= m_capacity) return true;
    const std::size_t capacity = std::clamp(std::bit_ceil(bytes), minStagingBytes, maxStagingBytes);
    if (capacity <= m_capacity) return true; // already the largest
    // SDL frees the old one once the GPU is done with it.
    if (m_staging) SDL_ReleaseGPUTransferBuffer(m_device, m_staging);
    m_capacity = 0;
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = static_cast<Uint32>(capacity);
    m_staging = SDL_CreateGPUTransferBuffer(m_device, &info);
    if (!m_staging) {
        uploadFailed("SDL_CreateGPUTransferBuffer");
        return false;
    }
    m_capacity = capacity;
    return true;
}

GpuTextureUploads GpuTextureUploader::update(std::span<ImTextureData* const> textures) {
    GpuTextureUploads result;
    std::vector<UploadTexture> batch;
    std::vector<UploadCopy> copies;
    for (ImTextureData* data : textures) {
        if (data->Status != ImTextureStatus_WantCreate && data->Status != ImTextureStatus_WantUpdates) continue;
        if (data->Format != ImTextureFormat_RGBA32) {
            if (!std::exchange(uploadFormatLogged, true)) log::warn("SDL_GPU: a texture that isn't RGBA32 was left out");
            continue;
        }
        const std::size_t index = batch.size();
        UploadTexture& texture = batch.emplace_back(UploadTexture{data});
        if (data->Status == ImTextureStatus_WantCreate) {
            texture.created = uploadCreateTexture(m_device, *data);
            texture.skipped = !texture.created; // wants creating again next frame
            if (texture.skipped) result.failed = true;
        }
        if (texture.skipped || !data->Pixels) continue;
        if (data->Status == ImTextureStatus_WantCreate) {
            // The whole texture, also where nothing is drawn yet: it starts cleared.
            uploadAddCopies(copies, index,
                            {0, 0, static_cast<unsigned short>(data->Width), static_cast<unsigned short>(data->Height)});
        } else if (!data->Updates.empty()) {
            for (const ImTextureRect& rect : data->Updates)
                uploadAddCopies(copies, index, rect);
        } else {
            uploadAddCopies(copies, index, data->UpdateRect);
        }
    }

    // A submission completes the textures whose last copy is in it.
    std::vector<std::optional<std::size_t>> lastCopy(batch.size());
    for (std::size_t i = 0; i < copies.size(); ++i)
        lastCopy[copies[i].texture] = i;
    for (std::size_t i = 0; i < batch.size(); ++i)
        if (!lastCopy[i] && !batch[i].skipped) uploadFinish(batch[i], result); // nothing to copy

    std::size_t needed = 0;
    for (const UploadCopy& copy : copies)
        needed = uploadAlign(needed, uploadOffsetAlignment) + copy.size();
    bool ok = copies.empty() || reserve(needed);
    for (std::size_t next = 0; ok && next < copies.size();) {
        // The staging buffer is written again only once the GPU has copied from it: no cycling, which would make SDL
        // keep another buffer for good.
        auto* staging = waitForStaging() ? static_cast<std::byte*>(SDL_MapGPUTransferBuffer(m_device, m_staging, false))
                                         : nullptr;
        if (!staging) {
            uploadFailed("SDL_MapGPUTransferBuffer");
            ok = false;
            break;
        }
        const std::size_t first = next;
        std::size_t used = 0;
        for (; next < copies.size(); ++next) {
            UploadCopy& copy = copies[next];
            const std::size_t offset = uploadAlign(used, uploadOffsetAlignment);
            if (offset + copy.size() > m_capacity) break;
            ImTextureData& data = *batch[copy.texture].data;
            const std::size_t row = std::size_t{copy.rect.w} * static_cast<std::size_t>(data.BytesPerPixel);
            for (int y = 0; y < copy.rect.h; ++y)
                std::memcpy(staging + offset + static_cast<std::size_t>(y) * copy.pitch,
                            data.GetPixelsAt(copy.rect.x, copy.rect.y + y), row);
            copy.offset = offset;
            used = offset + copy.size();
        }
        SDL_UnmapGPUTransferBuffer(m_device, m_staging);
        SDL_GPUCommandBuffer* commands = next > first ? SDL_AcquireGPUCommandBuffer(m_device) : nullptr;
        if (!commands) {
            uploadFailed(next > first ? "SDL_AcquireGPUCommandBuffer" : "a copy larger than the staging buffer");
            ok = false;
            break;
        }
        SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
        for (const UploadCopy& copy : std::span{copies}.subspan(first, next - first)) {
            const UploadTexture& texture = batch[copy.texture];
            SDL_GPUTextureTransferInfo from{};
            from.transfer_buffer = m_staging;
            from.offset = static_cast<Uint32>(copy.offset);
            from.pixels_per_row = static_cast<Uint32>(copy.pitch / 4);
            from.rows_per_layer = copy.rect.h;
            SDL_GPUTextureRegion to{};
            to.texture = texture.created ? texture.created : uploadGpuTexture(*texture.data);
            to.x = copy.rect.x;
            to.y = copy.rect.y;
            to.w = copy.rect.w;
            to.h = copy.rect.h;
            to.d = 1;
            // No cycling: an update writes into the texture earlier frames drew (only where they drew nothing).
            SDL_UploadToGPUTexture(pass, &from, &to, false);
        }
        SDL_EndGPUCopyPass(pass);
        m_fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
        if (!m_fence) {
            uploadFailed("SDL_SubmitGPUCommandBufferAndAcquireFence");
            ok = false;
            break;
        }
        ++result.submissions;
        result.copies += static_cast<int>(next - first);
        result.bytes += used;
        for (std::size_t i = 0; i < batch.size(); ++i)
            if (lastCopy[i] && !batch[i].done && *lastCopy[i] < next) uploadFinish(batch[i], result);
    }
    if (!ok) {
        // What wasn't submitted wants it again next frame; a texture made for it goes (SDL frees it when the GPU is
        // done with what was submitted).
        result.failed = true;
        for (UploadTexture& texture : batch)
            if (!texture.done && texture.created)
                SDL_ReleaseGPUTexture(m_device, std::exchange(texture.created, nullptr));
    }

    // As imgui_impl_sdlgpu3: once a frame went by without it. SDL frees the texture when the GPU is done with it.
    for (ImTextureData* data : textures) {
        if (data->Status != ImTextureStatus_WantDestroy || data->UnusedFrames <= 0) continue;
        if (data->GetTexID() != ImTextureID_Invalid)
            if (SDL_GPUTexture* texture = uploadGpuTexture(*data)) SDL_ReleaseGPUTexture(m_device, texture);
        data->SetTexID(ImTextureID_Invalid);
        data->SetStatus(ImTextureStatus_Destroyed);
        ++result.destroyed;
    }
    return result;
}

} // namespace imlui::platform
