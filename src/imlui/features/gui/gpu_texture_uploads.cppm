// ImGui's textures (ImTextureData: the font atlas, the image cache's images) on an SDL_GPU device: a frame's uploads
// batched through one staging buffer that is kept and reused. imgui_impl_sdlgpu3's ImGui_ImplSDLGPU3_UpdateTexture()
// submits a command buffer of its own for each texture, from one transfer buffer mapped with cycling: an app that shows
// hundreds of new images in a frame has hundreds of command buffers and transfer buffers in flight at once, and SDL's
// pools and the driver keep that memory for good (Direct3D 12 on NVIDIA: what upload memory a process had stays
// committed after it is released, whatever its buffers' sizes; measured). So the staging memory is one buffer of at
// most maxStagingBytes, and a batch larger than it goes in several submissions, each waiting for the one before.
//
// A video's frame is the exception: a large update of a texture already there, again and again. In bands it would wait
// for the GPU between them at every frame, so large updates have a staging buffer of their own, as large as the
// frame's: one copy into it, one submission, and the wait is for the frame before, long done. It goes with the texture.
//
// The textures are the backend's kind (ImTextureID the SDL_GPUTexture*, no BackendUserData), so its shutdown and its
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
    int copies = 0;      ///< copies into textures: a rectangle each, or a band of rows of one too large for its buffer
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
    /// An update of a rectangle larger than maxStagingBytes (a video's frame; a new texture isn't one) goes through a
    /// second buffer, the size of the frame's large updates together and at most this (a 3840 x 2160 frame is 33 MB):
    /// what is more goes in several submissions, as above.
    static constexpr std::size_t maxLargeStagingBytes = std::size_t{64} << 20;
    /// The updates (frames drawn) without a large one after which that buffer is released; at once when a texture
    /// larger than maxStagingBytes is destroyed (the video closed, or its size changed).
    static constexpr int largeStagingIdleUpdates = 120;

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
    [[nodiscard]] std::size_t stagingBytes() const { return m_staging.capacity; }
    /// The large updates' buffer's size; 0 while there is none.
    [[nodiscard]] std::size_t largeStagingBytes() const { return m_large.capacity; }

private:
    struct Staging {
        SDL_GPUTransferBuffer* buffer = nullptr;
        std::size_t capacity = 0;
        SDL_GPUFence* fence = nullptr; ///< the last submission's from it, until it is waited for
    };
    struct Batch;

    /// Waits until the GPU is done with `staging`. False when the device can't tell.
    bool waitFor(Staging& staging);
    /// Makes `staging` hold at least `bytes`, with a new buffer of `capacity` when it doesn't. False when the device
    /// gives none.
    bool reserve(Staging& staging, std::size_t bytes, std::size_t capacity);
    /// Lets its buffer and fence go, once the GPU is done with them: SDL gives a fence that is released earlier to the
    /// next submission, whose wait then ends too soon.
    void release(Staging& staging);
    /// Copies the batch's small or large rectangles through `staging`, as many submissions as they take. False when the
    /// device failed.
    bool upload(Batch& batch, bool large, Staging& staging, GpuTextureUploads& result);

    SDL_GPUDevice* m_device;
    Staging m_staging;
    Staging m_large;               ///< the large updates'
    int m_updatesWithoutLarge = 0; ///< update() calls since m_large was last used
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
    std::size_t copies = 0;            ///< its copies not submitted yet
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

std::size_t uploadPitch(int width) { return uploadAlign(static_cast<std::size_t>(width) * 4, uploadRowAlignment); }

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

/// What a frame's textures ask for.
struct GpuTextureUploader::Batch {
    std::vector<UploadTexture> textures;
    std::vector<UploadCopy> small; ///< through the staging buffer that is kept
    std::vector<UploadCopy> large; ///< updates larger than it

    /// `rect` of texture `texture` as copies: whole, or in bands of rows that each fit its buffer.
    void add(std::size_t texture, ImTextureRect rect) {
        if (rect.w == 0 || rect.h == 0) return;
        const std::size_t pitch = uploadPitch(rect.w);
        const bool isLarge = !textures[texture].created && pitch * rect.h > maxStagingBytes;
        std::vector<UploadCopy>& copies = isLarge ? large : small;
        const std::size_t band = std::max<std::size_t>(1, (isLarge ? maxLargeStagingBytes : maxStagingBytes) / pitch);
        for (std::size_t y = 0; y < rect.h; y += band) {
            const std::size_t rows = std::min<std::size_t>(band, rect.h - y);
            const ImTextureRect part{rect.x, static_cast<unsigned short>(rect.y + y), rect.w,
                                     static_cast<unsigned short>(rows)};
            copies.push_back({texture, part, pitch, 0});
            ++textures[texture].copies;
        }
    }
    /// The bytes `copies` take in a staging buffer.
    static std::size_t bytes(std::span<const UploadCopy> copies) {
        std::size_t needed = 0;
        for (const UploadCopy& copy : copies)
            needed = uploadAlign(needed, uploadOffsetAlignment) + copy.size();
        return needed;
    }
};

GpuTextureUploader::GpuTextureUploader(SDL_GPUDevice* device) : m_device{device} {}

GpuTextureUploader::~GpuTextureUploader() {
    release(m_staging);
    release(m_large);
}

void GpuTextureUploader::release(Staging& staging) {
    waitFor(staging);
    if (staging.buffer) SDL_ReleaseGPUTransferBuffer(m_device, staging.buffer);
    staging = {};
}

bool GpuTextureUploader::waitFor(Staging& staging) {
    if (!staging.fence) return true;
    const bool ok = SDL_WaitForGPUFences(m_device, true, &staging.fence, 1);
    if (!ok) uploadFailed("SDL_WaitForGPUFences");
    SDL_ReleaseGPUFence(m_device, staging.fence);
    staging.fence = nullptr;
    return ok;
}

bool GpuTextureUploader::reserve(Staging& staging, std::size_t bytes, std::size_t capacity) {
    if (bytes <= staging.capacity || capacity <= staging.capacity) return true; // the latter: already the largest
    release(staging);
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = static_cast<Uint32>(capacity);
    staging.buffer = SDL_CreateGPUTransferBuffer(m_device, &info);
    if (!staging.buffer) {
        uploadFailed("SDL_CreateGPUTransferBuffer");
        return false;
    }
    staging.capacity = capacity;
    return true;
}

bool GpuTextureUploader::upload(Batch& batch, bool large, Staging& staging, GpuTextureUploads& result) {
    std::vector<UploadCopy>& copies = large ? batch.large : batch.small;
    if (copies.empty()) return true;
    const std::size_t needed = Batch::bytes(copies);
    // The large one as large as it has to be: a power of two would be twice a frame.
    const std::size_t capacity = large ? std::min(uploadAlign(needed, minStagingBytes), maxLargeStagingBytes)
                                       : std::clamp(std::bit_ceil(needed), minStagingBytes, maxStagingBytes);
    if (!reserve(staging, needed, capacity)) return false;
    for (std::size_t next = 0; next < copies.size();) {
        // The staging buffer is written again only once the GPU has copied from it: no cycling, which would make SDL
        // keep another buffer for good.
        auto* mapped = waitFor(staging)
                           ? static_cast<std::byte*>(SDL_MapGPUTransferBuffer(m_device, staging.buffer, false))
                           : nullptr;
        if (!mapped) {
            uploadFailed("SDL_MapGPUTransferBuffer");
            return false;
        }
        const std::size_t first = next;
        std::size_t used = 0;
        for (; next < copies.size(); ++next) {
            UploadCopy& copy = copies[next];
            const std::size_t offset = uploadAlign(used, uploadOffsetAlignment);
            if (offset + copy.size() > staging.capacity) break;
            ImTextureData& data = *batch.textures[copy.texture].data;
            const std::size_t row = std::size_t{copy.rect.w} * static_cast<std::size_t>(data.BytesPerPixel);
            if (row == copy.pitch && copy.rect.w == data.Width) {
                std::memcpy(mapped + offset, data.GetPixelsAt(copy.rect.x, copy.rect.y), copy.size());
            } else {
                for (int y = 0; y < copy.rect.h; ++y)
                    std::memcpy(mapped + offset + static_cast<std::size_t>(y) * copy.pitch,
                                data.GetPixelsAt(copy.rect.x, copy.rect.y + y), row);
            }
            copy.offset = offset;
            used = offset + copy.size();
        }
        SDL_UnmapGPUTransferBuffer(m_device, staging.buffer);
        SDL_GPUCommandBuffer* commands = next > first ? SDL_AcquireGPUCommandBuffer(m_device) : nullptr;
        if (!commands) {
            uploadFailed(next > first ? "SDL_AcquireGPUCommandBuffer" : "a copy larger than the staging buffer");
            return false;
        }
        SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
        for (const UploadCopy& copy : std::span{copies}.subspan(first, next - first)) {
            const UploadTexture& texture = batch.textures[copy.texture];
            SDL_GPUTextureTransferInfo from{};
            from.transfer_buffer = staging.buffer;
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
            // No cycling: an update writes into the texture earlier frames drew, after them on the GPU (ImGui's only
            // where they drew nothing, a video's over the frame before).
            SDL_UploadToGPUTexture(pass, &from, &to, false);
        }
        SDL_EndGPUCopyPass(pass);
        staging.fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
        if (!staging.fence) {
            uploadFailed("SDL_SubmitGPUCommandBufferAndAcquireFence");
            return false;
        }
        ++result.submissions;
        result.copies += static_cast<int>(next - first);
        result.bytes += used;
        for (const UploadCopy& copy : std::span{copies}.subspan(first, next - first))
            if (UploadTexture& texture = batch.textures[copy.texture]; --texture.copies == 0)
                uploadFinish(texture, result);
    }
    return true;
}

GpuTextureUploads GpuTextureUploader::update(std::span<ImTextureData* const> textures) {
    GpuTextureUploads result;
    Batch batch;
    for (ImTextureData* data : textures) {
        if (data->Status != ImTextureStatus_WantCreate && data->Status != ImTextureStatus_WantUpdates) continue;
        if (data->Format != ImTextureFormat_RGBA32) {
            if (!std::exchange(uploadFormatLogged, true))
                log::warn("SDL_GPU: a texture that isn't RGBA32 was left out");
            continue;
        }
        const std::size_t index = batch.textures.size();
        UploadTexture& texture = batch.textures.emplace_back(UploadTexture{data});
        if (data->Status == ImTextureStatus_WantCreate) {
            texture.created = uploadCreateTexture(m_device, *data);
            texture.skipped = !texture.created; // wants creating again next frame
            if (texture.skipped) result.failed = true;
        }
        if (texture.skipped || !data->Pixels) continue;
        if (data->Status == ImTextureStatus_WantCreate) {
            // The whole texture, also where nothing is drawn yet: it starts cleared.
            batch.add(index,
                      {0, 0, static_cast<unsigned short>(data->Width), static_cast<unsigned short>(data->Height)});
        } else if (!data->Updates.empty()) {
            for (const ImTextureRect& rect : data->Updates)
                batch.add(index, rect);
        } else {
            batch.add(index, data->UpdateRect);
        }
    }
    for (UploadTexture& texture : batch.textures)
        if (texture.copies == 0 && !texture.skipped) uploadFinish(texture, result); // nothing to copy

    if (!batch.large.empty()) {
        m_updatesWithoutLarge = 0;
    } else if (m_large.buffer && ++m_updatesWithoutLarge >= largeStagingIdleUpdates) {
        release(m_large);
    }
    // A submission completes the textures whose last copy is in it.
    if (!upload(batch, false, m_staging, result) || !upload(batch, true, m_large, result)) {
        // What wasn't submitted wants it again next frame; a texture made for it goes (SDL frees it when the GPU is
        // done with what was submitted).
        result.failed = true;
        for (UploadTexture& texture : batch.textures)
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
        // Perhaps a video's: another one still playing makes its buffer again with its next frame.
        if (uploadPitch(data->Width) * static_cast<std::size_t>(data->Height) > maxStagingBytes) release(m_large);
    }
    return result;
}

} // namespace imlui::platform
