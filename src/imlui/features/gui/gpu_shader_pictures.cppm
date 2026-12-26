// Pictures drawn through a shader of their owner's on SDL_GPU (imlui.image.shader_picture): Direct3D 12 and Vulkan.
//
// ImGui's backend gives a draw callback the device alone, so the renderer says what it records into (recordsInto()),
// for every window it draws. A callback binds the shader's pipeline, the constants and the planes after the first; the
// first is the draw command's texture, which the backend binds itself. The buffers, the viewport and the vertices'
// constants are ImGui's, which a change of the pipeline leaves as they are. So is the vertex shader on Vulkan; on
// Direct3D 12 it is the PictureShader's, which does the same in DXIL.
module;

#include <SDL3/SDL_gpu.h>
#include "imgui.h"
#include "imgui_impl_sdlgpu3_shaders.h"

export module imlui.platform.gpu_shader_pictures;

import std;

import imlui.diag.cache_registry;
import imlui.image.shader_picture;
import imlui.log;

export namespace imlui::platform {

class GpuShaderPictures final : public ShaderPictures {
public:
    /// `device` outlives it, `target` is the format of what it draws into. Destroyed once the GPU is idle.
    GpuShaderPictures(SDL_GPUDevice* device, SDL_GPUTextureFormat target);
    ~GpuShaderPictures() override;
    GpuShaderPictures(const GpuShaderPictures&) = delete;
    GpuShaderPictures& operator=(const GpuShaderPictures&) = delete;
    GpuShaderPictures(GpuShaderPictures&&) = delete;
    GpuShaderPictures& operator=(GpuShaderPictures&&) = delete;

    [[nodiscard]] std::unique_ptr<ShaderPicture> make(const PictureShader& shader,
                                                      std::span<const PlaneFormat> planes) override;
    /// Before each ImGui_ImplSDLGPU3_RenderDrawData().
    void recordsInto(SDL_GPUCommandBuffer* commands, SDL_GPURenderPass* pass);
    /// As a frame starts: what went in the one before is let go.
    void newFrame();

    struct State;

private:
    [[nodiscard]] SDL_GPUGraphicsPipeline* pipelineOf(const PictureShader& shader);

    std::shared_ptr<State> m_state; ///< the pictures' too, weakly
    diag::CacheRegistration m_registration;
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

/// Direct3D 12's alignments for a copy into a texture (imlui.platform.gpu_texture_uploads).
constexpr std::size_t planeRowAlignment = 256;
constexpr std::size_t planeOffsetAlignment = 512;

constexpr std::size_t planeAlign(std::size_t value, std::size_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}
std::size_t planePitch(const PlaneFormat& plane) { return planeAlign(plane.rowBytes(), planeRowAlignment); }

/// `halves`: two bytes are uploaded as half floats (toHalfFloats()).
SDL_GPUTextureFormat gpuFormat(const PlaneFormat& plane, bool halves) {
    if (plane.bytes == 2 && halves)
        return plane.channels == 2 ? SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT : SDL_GPU_TEXTUREFORMAT_R16_FLOAT;
    if (plane.bytes == 2)
        return plane.channels == 2 ? SDL_GPU_TEXTUREFORMAT_R16G16_UNORM : SDL_GPU_TEXTUREFORMAT_R16_UNORM;
    return plane.channels == 2 ? SDL_GPU_TEXTUREFORMAT_R8G8_UNORM : SDL_GPU_TEXTUREFORMAT_R8_UNORM;
}

bool gpuSamples(SDL_GPUDevice* device, SDL_GPUTextureFormat format) {
    return SDL_GPUTextureSupportsFormat(device, format, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER);
}

bool shaderPictureFailed(std::string_view what) {
    static bool logged = false;
    if (!std::exchange(logged, true))
        log::write(log::Level::Warn, std::format("a picture's shader: {}: {}", what, SDL_GetError()), "sdl");
    return false;
}

/// What a picture has on the device.
struct GpuPlanes {
    std::vector<PlaneFormat> formats;
    std::vector<SDL_GPUTexture*> textures;
    SDL_GPUTransferBuffer* staging = nullptr;
    SDL_GPUFence* fence = nullptr; ///< of the last copy from `staging`
    bool halves = false;           ///< gpuFormat()'s
    bool gone = false;             ///< its picture is
};

} // namespace

struct GpuShaderPictures::State {
    SDL_GPUDevice* device = nullptr;
    SDL_GPUTextureFormat target = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUCommandBuffer* commands = nullptr;
    SDL_GPURenderPass* pass = nullptr;
    SDL_GPUSampler* sampler = nullptr;
    std::vector<std::pair<const PictureShader*, SDL_GPUGraphicsPipeline*>> pipelines;
    std::vector<std::unique_ptr<GpuPlanes>> planes;

    void release(const GpuPlanes& p) const {
        for (SDL_GPUTexture* texture : p.textures)
            SDL_ReleaseGPUTexture(device, texture);
        if (p.staging) SDL_ReleaseGPUTransferBuffer(device, p.staging);
        if (!p.fence) return;
        SDL_WaitForGPUFences(device, true, &p.fence, 1); // released earlier, SDL gives it to the next submission
        SDL_ReleaseGPUFence(device, p.fence);
    }
};

namespace {

/// What a draw callback is given, copied into the draw list.
struct GpuShaderDraw {
    const GpuShaderPictures::State* state = nullptr;
    SDL_GPUGraphicsPipeline* pipeline = nullptr;
    std::array<SDL_GPUTexture*, ShaderPicture::mostPlanes - 1> textures{}; ///< after the first
    std::uint32_t count = 0;                                               ///< of `textures`
    ShaderPicture::Constants constants{};
};

void bindGpuShader(const ImDrawList*, const ImDrawCmd* command) {
    GpuShaderDraw draw;
    std::memcpy(&draw, command->UserCallbackData, sizeof draw); // not aligned there
    const GpuShaderPictures::State& state = *draw.state;
    SDL_BindGPUGraphicsPipeline(state.pass, draw.pipeline);
    SDL_PushGPUFragmentUniformData(state.commands, 0, &draw.constants, sizeof draw.constants);
    std::array<SDL_GPUTextureSamplerBinding, ShaderPicture::mostPlanes - 1> bindings{};
    for (std::size_t i = 0; i < draw.count; ++i)
        bindings[i] = {.texture = draw.textures[i], .sampler = state.sampler};
    if (draw.count > 0) SDL_BindGPUFragmentSamplers(state.pass, 1, bindings.data(), draw.count);
}

class GpuShaderPicture final : public ShaderPicture {
public:
    GpuShaderPicture(std::weak_ptr<GpuShaderPictures::State> state, GpuPlanes& planes, GpuShaderDraw draw)
        : m_state{std::move(state)}, m_planes{&planes}, m_draw{draw} {}
    ~GpuShaderPicture() override {
        if (alive()) m_planes->gone = true;
    }
    GpuShaderPicture(const GpuShaderPicture&) = delete;
    GpuShaderPicture& operator=(const GpuShaderPicture&) = delete;
    GpuShaderPicture(GpuShaderPicture&&) = delete;
    GpuShaderPicture& operator=(GpuShaderPicture&&) = delete;

    [[nodiscard]] bool alive() const override { return !m_state.expired(); }
    [[nodiscard]] bool update(std::span<const std::uint8_t> pixels) override;
    [[nodiscard]] ImTextureRef texture() const override {
        return {static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(m_planes->textures.front()))};
    }
    void begin(ImDrawList& list, const Constants& constants) const override {
        GpuShaderDraw draw = m_draw;
        draw.constants = constants;
        list.AddCallback(&bindGpuShader, &draw, sizeof draw);
    }

private:
    std::weak_ptr<GpuShaderPictures::State> m_state;
    GpuPlanes* m_planes; ///< the state's
    GpuShaderDraw m_draw;
};

bool GpuShaderPicture::update(std::span<const std::uint8_t> pixels) {
    const auto state = m_state.lock();
    if (!state) return false;
    GpuPlanes& p = *m_planes;
    SDL_GPUDevice* const device = state->device;
    if (p.fence) { // the picture before's copy, long done
        const bool done = SDL_WaitForGPUFences(device, true, &p.fence, 1);
        SDL_ReleaseGPUFence(device, std::exchange(p.fence, nullptr));
        if (!done) return shaderPictureFailed("SDL_WaitForGPUFences");
    }
    auto* const mapped = static_cast<std::uint8_t*>(SDL_MapGPUTransferBuffer(device, p.staging, false));
    if (!mapped) return shaderPictureFailed("SDL_MapGPUTransferBuffer");
    std::vector<SDL_GPUTextureTransferInfo> copies;
    std::size_t offset = 0;
    for (const PlaneFormat& plane : p.formats) {
        const std::size_t pitch = planePitch(plane);
        const std::size_t row = plane.rowBytes();
        for (std::size_t y = 0; y < static_cast<std::size_t>(plane.height); ++y)
            if (plane.bytes == 2 && p.halves)
                toHalfFloats(pixels.subspan(y * row, row), {mapped + offset + y * pitch, row});
            else
                std::memcpy(mapped + offset + y * pitch, pixels.data() + y * row, row);
        pixels = pixels.subspan(plane.size());
        copies.push_back(
            {.transfer_buffer = p.staging,
             .offset = static_cast<Uint32>(offset),
             .pixels_per_row = static_cast<Uint32>(pitch) / static_cast<Uint32>(plane.channels * plane.bytes),
             .rows_per_layer = static_cast<Uint32>(plane.height)});
        offset = planeAlign(offset + pitch * static_cast<std::size_t>(plane.height), planeOffsetAlignment);
    }
    SDL_UnmapGPUTransferBuffer(device, p.staging);
    SDL_GPUCommandBuffer* const commands = SDL_AcquireGPUCommandBuffer(device);
    if (!commands) return shaderPictureFailed("SDL_AcquireGPUCommandBuffer");
    SDL_GPUCopyPass* const pass = SDL_BeginGPUCopyPass(commands);
    for (std::size_t i = 0; i < copies.size(); ++i) {
        SDL_GPUTextureRegion to{};
        to.texture = p.textures[i];
        to.w = static_cast<Uint32>(p.formats[i].width);
        to.h = static_cast<Uint32>(p.formats[i].height);
        to.d = 1;
        SDL_UploadToGPUTexture(pass, &copies[i], &to, false); // after the frames that drew it, on the GPU
    }
    SDL_EndGPUCopyPass(pass);
    p.fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
    return p.fence || shaderPictureFailed("SDL_SubmitGPUCommandBufferAndAcquireFence");
}

} // namespace

GpuShaderPictures::GpuShaderPictures(SDL_GPUDevice* device, SDL_GPUTextureFormat target)
    : m_state{std::make_shared<State>()}, m_registration{"image.shader_pictures", diag::Bound::ownedByElement(),
                                                         [state = m_state.get()](const diag::CacheContext&) {
                                                             return diag::CacheSize{.entries = state->planes.size()};
                                                         }} {
    m_state->device = device;
    m_state->target = target;
}

GpuShaderPictures::~GpuShaderPictures() {
    for (const auto& planes : m_state->planes)
        m_state->release(*planes);
    for (const auto& [shader, pipeline] : m_state->pipelines)
        SDL_ReleaseGPUGraphicsPipeline(m_state->device, pipeline);
    if (m_state->sampler) SDL_ReleaseGPUSampler(m_state->device, m_state->sampler);
}

void GpuShaderPictures::recordsInto(SDL_GPUCommandBuffer* commands, SDL_GPURenderPass* pass) {
    m_state->commands = commands;
    m_state->pass = pass;
}

void GpuShaderPictures::newFrame() {
    std::erase_if(m_state->planes, [&](const std::unique_ptr<GpuPlanes>& planes) {
        if (planes->gone) m_state->release(*planes);
        return planes->gone;
    });
}

std::unique_ptr<ShaderPicture> GpuShaderPictures::make(const PictureShader& shader,
                                                       std::span<const PlaneFormat> planes) {
    State& state = *m_state;
    SDL_GPUGraphicsPipeline* const pipeline = pipelineOf(shader);
    if (!pipeline) return nullptr;
    auto made = std::make_unique<GpuPlanes>();
    // Every device has the half floats, a phone's Vulkan not always the others.
    made->halves = !gpuSamples(state.device, SDL_GPU_TEXTUREFORMAT_R16_UNORM) ||
                   !gpuSamples(state.device, SDL_GPU_TEXTUREFORMAT_R16G16_UNORM);
    std::size_t staged = 0;
    for (const PlaneFormat& plane : planes) {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = gpuFormat(plane, made->halves);
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = static_cast<Uint32>(plane.width);
        info.height = static_cast<Uint32>(plane.height);
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        SDL_GPUTexture* const texture =
            gpuSamples(state.device, info.format) ? SDL_CreateGPUTexture(state.device, &info) : nullptr;
        if (!texture) {
            shaderPictureFailed(std::format("no texture of {} x {} with {} x {} bits", plane.width, plane.height,
                                            plane.channels, plane.bytes * 8));
            state.release(*made);
            return nullptr;
        }
        made->formats.push_back(plane);
        made->textures.push_back(texture);
        staged = planeAlign(staged, planeOffsetAlignment) + planePitch(plane) * static_cast<std::size_t>(plane.height);
    }
    SDL_GPUTransferBufferCreateInfo buffer{};
    buffer.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    buffer.size = static_cast<Uint32>(staged);
    made->staging = SDL_CreateGPUTransferBuffer(state.device, &buffer);
    if (!made->staging) {
        shaderPictureFailed("SDL_CreateGPUTransferBuffer");
        state.release(*made);
        return nullptr;
    }
    GpuShaderDraw draw{.state = &state, .pipeline = pipeline, .count = static_cast<std::uint32_t>(shader.textures - 1)};
    for (std::size_t i = 0; i < draw.count; ++i) // every place of the shader's has one
        draw.textures[i] = made->textures[std::min(i + 1, made->textures.size() - 1)];
    state.planes.push_back(std::move(made));
    return std::make_unique<GpuShaderPicture>(m_state, *state.planes.back(), draw);
}

SDL_GPUGraphicsPipeline* GpuShaderPictures::pipelineOf(const PictureShader& shader) {
    State& state = *m_state;
    const auto known = std::ranges::find(state.pipelines, &shader, [](const auto& p) { return p.first; });
    if (known != state.pipelines.end()) return known->second;

    const std::string_view driver = SDL_GetGPUDeviceDriver(state.device);
    const bool vulkan = driver == "vulkan";
    // Direct3D 12's device takes DXIL whatever its creation named, but for a driver without shader model 6.
    const bool direct3D12 =
        driver == "direct3d12" && (SDL_GetGPUShaderFormats(state.device) & SDL_GPU_SHADERFORMAT_DXIL) != 0;
    const std::vector<std::uint8_t> code = shaderCode(vulkan       ? shader.spirv
                                                      : direct3D12 ? shader.dxil
                                                                   : std::span<const std::uint8_t>{});
    if (code.empty()) return nullptr; // Metal
    std::vector<std::uint8_t> vertices12;
    if (direct3D12) vertices12 = shaderCode(shader.dxilVertices);
    SDL_GPUShaderCreateInfo info{};
    info.entrypoint = "main";
    info.format = vulkan ? SDL_GPU_SHADERFORMAT_SPIRV : SDL_GPU_SHADERFORMAT_DXIL;
    info.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    info.code = vulkan ? spirv_vertex : vertices12.data();
    info.code_size = vulkan ? sizeof spirv_vertex : vertices12.size();
    info.num_uniform_buffers = 1;
    SDL_GPUShader* const vertex = SDL_CreateGPUShader(state.device, &info);
    info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    info.code = code.data();
    info.code_size = code.size();
    info.num_samplers = static_cast<Uint32>(shader.textures);
    SDL_GPUShader* const fragment = SDL_CreateGPUShader(state.device, &info);

    // As imgui_impl_sdlgpu3 makes its own.
    const SDL_GPUVertexBufferDescription vertices{
        .slot = 0, .pitch = sizeof(ImDrawVert), .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX, .instance_step_rate = 0};
    const std::array<SDL_GPUVertexAttribute, 3> attributes{{{.location = 0,
                                                             .buffer_slot = 0,
                                                             .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,
                                                             .offset = offsetof(ImDrawVert, pos)},
                                                            {.location = 1,
                                                             .buffer_slot = 0,
                                                             .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,
                                                             .offset = offsetof(ImDrawVert, uv)},
                                                            {.location = 2,
                                                             .buffer_slot = 0,
                                                             .format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM,
                                                             .offset = offsetof(ImDrawVert, col)}}};
    SDL_GPUColorTargetDescription target{};
    target.format = state.target;
    target.blend_state.enable_blend = true;
    target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    target.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    SDL_GPUGraphicsPipelineCreateInfo pipeline{};
    pipeline.vertex_shader = vertex;
    pipeline.fragment_shader = fragment;
    pipeline.vertex_input_state.vertex_buffer_descriptions = &vertices;
    pipeline.vertex_input_state.num_vertex_buffers = 1;
    pipeline.vertex_input_state.vertex_attributes = attributes.data();
    pipeline.vertex_input_state.num_vertex_attributes = static_cast<Uint32>(attributes.size());
    pipeline.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pipeline.target_info.color_target_descriptions = &target;
    pipeline.target_info.num_color_targets = 1;
    SDL_GPUGraphicsPipeline* const made =
        vertex && fragment ? SDL_CreateGPUGraphicsPipeline(state.device, &pipeline) : nullptr;
    if (!made) shaderPictureFailed(std::format("the {} one doesn't compile", shader.name));
    if (vertex) SDL_ReleaseGPUShader(state.device, vertex);
    if (fragment) SDL_ReleaseGPUShader(state.device, fragment);
    if (!made) return nullptr;
    if (!state.sampler) {
        SDL_GPUSamplerCreateInfo sampler{};
        sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
        sampler.address_mode_u = sampler.address_mode_v = sampler.address_mode_w =
            SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        state.sampler = SDL_CreateGPUSampler(state.device, &sampler);
    }
    state.pipelines.emplace_back(&shader, made);
    return made;
}

} // namespace imlui::platform