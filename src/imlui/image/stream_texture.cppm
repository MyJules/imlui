// StreamTexture: a texture whose pixels change all the time (a playing video, a camera's preview), beside the image
// cache and its atlas, which are for pictures that stay as they are. In the core, linked only by a program that uses
// it.
//
// A frame is a buffer of RGBA pixels the caller hands over and gets back when the next one replaces it, so a stream
// needs no allocation once it runs and imlui copies nothing: the renderer reads the pixels from the buffer. They stay
// until then, unlike an image's, so a lost device gets its texture again and the headless rasterizer shows it.
//
// A texture let go (another size, the stream destroyed) is still in this frame's draw lists: it goes as the image
// cache's do, destroyed by the renderer in the next frame and deleted in the one after. The stream may be gone by then,
// so the module keeps what waits (`retiredStreams`) and looks at it before each new frame of its ImGui context.
export module imlui.image.stream_texture;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;

export namespace imlui {

/// A texture that takes a new frame at any time. Main thread only, with a current ImGui context (the one its texture
/// belongs to: with another one it starts again).
class StreamTexture {
public:
    /// Every renderer draws textures this long on a side: a larger frame asks setMaxTextureSize()'s function.
    static constexpr int guaranteedTextureSize = 2048;

    StreamTexture() = default;
    ~StreamTexture();
    StreamTexture(StreamTexture&& other) noexcept;
    StreamTexture& operator=(StreamTexture&& other) noexcept;
    StreamTexture(const StreamTexture&) = delete;
    StreamTexture& operator=(const StreamTexture&) = delete;

    /// Shows `pixels` from this frame on: `width` x `height` RGBA, row after row, without padding. Returns the buffer
    /// it replaces, for the next frame's pixels (empty for the first frame and after another size). An error, with the
    /// frame before still shown: a size that isn't the buffer's, or larger than the renderer's textures. Asks for no
    /// frame.
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> setFrame(std::vector<std::uint8_t> pixels,
                                                                                 int width, int height);
    /// Lets the texture and its pixels go: nothing to draw until the next setFrame().
    void clear();

    /// The texture to draw (ImDrawList::AddImage); an empty ref without a frame. Ask in each frame: it changes with the
    /// frame's size.
    [[nodiscard]] ImTextureRef texture() const;
    /// The frame's size in pixels; 0 x 0 without one.
    [[nodiscard]] int width() const { return m_texture ? m_texture->Width : 0; }
    [[nodiscard]] int height() const { return m_texture ? m_texture->Height : 0; }
    /// The frame's pixels, as setFrame() took them; empty without one.
    [[nodiscard]] std::span<const std::uint8_t> pixels() const { return m_pixels; }

    /// The longest side in pixels of a texture the renderer can draw (platform::Window::maxTextureSize()), as
    /// ImageCache::setMaxTextureSize(). Unset, or 0 from it: not known, no limit but ImGui's.
    void setMaxTextureSize(std::function<int()> maxTextureSize);

    /// The textures let go, of every stream, that the renderer hasn't destroyed yet.
    [[nodiscard]] static std::size_t retiredCount();

private:
    /// Deletes the texture without its pixels, which are m_pixels' and not from ImGui's allocator.
    struct DeleteTexture {
        void operator()(ImTextureData* texture) const;
    };
    friend struct RetiredStream;

    std::unique_ptr<ImTextureData, DeleteTexture> m_texture;
    std::vector<std::uint8_t> m_pixels;    ///< what m_texture's Pixels points to
    std::uint64_t m_context = 0;           ///< the key of the context m_texture is registered in (contextKey())
    std::function<int()> m_maxTextureSize; ///< setMaxTextureSize()
};

} // namespace imlui

module :private;

namespace imlui {

/// A texture let go, with the pixels it points to.
struct RetiredStream {
    std::unique_ptr<ImTextureData, StreamTexture::DeleteTexture> texture;
    std::vector<std::uint8_t> pixels;
    std::uint64_t context = 0; ///< contextKey()
};

namespace {

std::vector<RetiredStream> retiredStreams;
/// A context whose hooks look after retiredStreams.
struct StreamContext {
    ImGuiContext* context = nullptr;
    std::uint64_t key = 0;
};
std::vector<StreamContext> streamContexts;

/// The key it had when it was watched; 0 when it isn't.
std::uint64_t streamContextKey(const ImGuiContext* context) {
    const auto it = std::ranges::find(streamContexts, context, &StreamContext::context);
    return it == streamContexts.end() ? 0 : it->key;
}

/// Out of ImGui's lists: the context's own, and the renderer's, which is made anew only at the frame's end.
void unregisterStream(ImTextureData* texture) {
    ImGui::UnregisterUserTexture(texture);
    ImGui::GetPlatformIO().Textures.find_erase(texture);
}

/// Before a frame: deletes what the renderer destroyed in the one before.
void collectStreams(ImGuiContext* context, ImGuiContextHook*) {
    const std::uint64_t key = streamContextKey(context);
    bool waiting = false;
    std::erase_if(retiredStreams, [&](const RetiredStream& retired) {
        if (retired.context != key) return false;
        if (retired.texture->Status != ImTextureStatus_Destroyed) {
            waiting = true;
            return false;
        }
        unregisterStream(retired.texture.get());
        return true;
    });
    // Destroyed in the frame that starts now, deleted before the next: without that one they'd wait for the next input.
    if (waiting) requestFrame();
}

/// The context goes, its renderer gone before it: nothing holds the textures any more.
void forgetStreams(ImGuiContext* context, ImGuiContextHook*) {
    const std::uint64_t key = streamContextKey(context);
    std::erase_if(retiredStreams, [&](const RetiredStream& retired) {
        if (retired.context != key) return false;
        unregisterStream(retired.texture.get());
        return true;
    });
    std::erase_if(streamContexts, [&](const StreamContext& c) { return c.context == context; });
}

void watchStreams(std::uint64_t key) {
    if (std::ranges::contains(streamContexts, key, &StreamContext::key)) return;
    ImGuiContext* context = ImGui::GetCurrentContext();
    streamContexts.push_back({context, key});
    ImGuiContextHook hook;
    hook.Type = ImGuiContextHookType_NewFramePre;
    hook.Callback = &collectStreams;
    ImGui::AddContextHook(context, &hook);
    hook.Type = ImGuiContextHookType_Shutdown;
    hook.Callback = &forgetStreams;
    ImGui::AddContextHook(context, &hook);
}

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool retiredStreamsRegistered =
    diag::registerCache("image.streams.released", diag::Bound::drained(), [](const diag::CacheContext&) {
        diag::CacheSize size{.entries = retiredStreams.size(), .bytes = 0};
        for (const RetiredStream& retired : retiredStreams)
            *size.bytes += retired.pixels.capacity();
        return size;
    });

} // namespace

void StreamTexture::DeleteTexture::operator()(ImTextureData* texture) const {
    texture->Pixels = nullptr; // ImTextureData's destructor would free them with IM_FREE
    delete texture;
}

StreamTexture::~StreamTexture() { clear(); }

StreamTexture::StreamTexture(StreamTexture&& other) noexcept
    : m_texture{std::move(other.m_texture)}, m_pixels{std::move(other.m_pixels)},
      m_context{std::exchange(other.m_context, 0)}, m_maxTextureSize{std::move(other.m_maxTextureSize)} {}

StreamTexture& StreamTexture::operator=(StreamTexture&& other) noexcept {
    if (this == &other) return *this;
    clear();
    m_texture = std::move(other.m_texture);
    m_pixels = std::move(other.m_pixels);
    m_context = std::exchange(other.m_context, 0);
    m_maxTextureSize = std::move(other.m_maxTextureSize);
    return *this;
}

ImTextureRef StreamTexture::texture() const { return m_texture ? m_texture->GetTexRef() : ImTextureRef{}; }

void StreamTexture::setMaxTextureSize(std::function<int()> maxTextureSize) {
    m_maxTextureSize = std::move(maxTextureSize);
}

std::size_t StreamTexture::retiredCount() { return retiredStreams.size(); }

std::expected<std::vector<std::uint8_t>, std::string> StreamTexture::setFrame(std::vector<std::uint8_t> pixels,
                                                                              int width, int height) {
    if (width <= 0 || height <= 0 ||
        pixels.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)
        return std::unexpected{std::format("a frame of {} x {} pixels in {} bytes", width, height, pixels.size())};
    // ImGui's rects are 16-bit.
    int most = std::numeric_limits<unsigned short>::max();
    const int side = std::max(width, height);
    if (side > guaranteedTextureSize && m_maxTextureSize)
        if (const int device = m_maxTextureSize(); device > 0) most = std::min(most, device);
    if (side > most)
        return std::unexpected{
            std::format("too large for the graphics device ({} x {} pixels; at most {} a side)", width, height, most)};

    const std::uint64_t context = contextKey();
    if (m_texture && (m_texture->Width != width || m_texture->Height != height || m_context != context)) clear();
    if (m_texture) {
        ImTextureData& texture = *m_texture;
        m_pixels.swap(pixels);
        texture.Pixels = m_pixels.data();
        // The renderer reads the pixels when it draws: one upload of the whole, however many frames came since the last
        // (and not the rect of the upload before, which ImGui drops only at the next frame). One not created yet, or
        // made again after a lost device, is uploaded whole anyway.
        if (texture.Status == ImTextureStatus_OK || texture.Status == ImTextureStatus_WantUpdates) {
            texture.Updates.resize(0);
            ImTextureDataQueueUpload(&texture, 0, 0, width, height);
        }
        return pixels;
    }

    // As ImageCache::finish(): what ImTextureData::Create() sets up, over the caller's buffer.
    m_pixels = std::move(pixels);
    m_texture.reset(new ImTextureData);
    m_texture->Format = ImTextureFormat_RGBA32;
    m_texture->Status = ImTextureStatus_WantCreate;
    m_texture->Width = width;
    m_texture->Height = height;
    m_texture->BytesPerPixel = 4;
    m_texture->Pixels = m_pixels.data();
    m_texture->UpdateRect.x = m_texture->UpdateRect.y = static_cast<unsigned short>(~0U);
    m_texture->UseColors = true;
    m_context = context;
    watchStreams(context);
    ImGui::RegisterUserTexture(m_texture.get());
    return std::vector<std::uint8_t>{};
}

void StreamTexture::clear() {
    if (!m_texture) return;
    if (!std::ranges::contains(streamContexts, m_context, &StreamContext::key)) {
        m_texture.reset(); // its context is gone, and the renderer with it
    } else {
        // Whatever its status, a draw list of this frame may refer to it: the next NewFrame() turns this into
        // WantDestroy (or, for one the renderer never made, into Destroyed).
        m_texture->WantDestroyNextFrame = true;
        retiredStreams.push_back({std::move(m_texture), std::move(m_pixels), m_context});
        requestFrame();
    }
    m_pixels = {};
    m_context = 0;
}

} // namespace imlui
