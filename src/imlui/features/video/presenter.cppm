// FramePresenter: shows a FrameQueue's frames in a texture, each at its time, and has the app render just when one is
// due: 30 times a second for a video of 30 frames a second, and not at all while none waits (the queue wakes the loop
// when the next comes). An element that isn't rendered (culled, hidden) doesn't call it, so nothing is uploaded and no
// frame asked for; the first one after shows the frame of its time and passes over the late ones.
//
// Where the renderer can (imlui.image.shader_picture), it takes frames with their planes as they are and a shader
// converts them while they are drawn. Where it can't, or stops to be able, it has the queue's producer convert them,
// and what still comes with planes is converted here, so a video never goes without its picture for that.
export module imlui.features.video.presenter;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.features.video.color;
import imlui.features.video.convert;
import imlui.features.video.frame;
import imlui.features.video.picture;
import imlui.features.video.planes;
import imlui.features.video.queue;
import imlui.image.shader_picture;
import imlui.image.stream_texture;
import imlui.runtime.frame_request;

export namespace imlui::video {

/// Main thread only, with a current ImGui context.
class FramePresenter {
public:
    /// The queue is shared with its producer.
    explicit FramePresenter(std::shared_ptr<FrameQueue> queue);

    /// In each rendered frame, before the texture is drawn: shows the newest frame due at `now`, seconds on the
    /// source's clock, and asks for the app's frame at the next one's time (while the clock is `running`: paused, only
    /// what is due now is shown). The first frame of a generation shows as soon as it is there, whatever its time: a
    /// paused video that was sought, one whose picture starts late. True when the picture changed.
    bool present(double now, bool running = true);
    /// The next frame shows as a generation's first does: the picture is of long ago (the element was hidden).
    void showNextAtOnce() { m_shownGeneration = 0; }
    /// The generation of the frame shown; 0 before the first and after showNextAtOnce().
    [[nodiscard]] std::uint64_t shownGeneration() const { return m_shownGeneration; }

    // ---- the picture: it stays after the last frame, and through a seek until the first frame of the new place

    /// There is one: false before the first frame.
    [[nodiscard]] bool shown() const { return m_planar || m_texture.width() > 0; }
    /// What to draw, between shader()'s begin() with constants() and its end() when there is a shader. Good for this
    /// frame.
    [[nodiscard]] ImTextureRef image() const { return m_planar ? m_planar->texture() : m_texture.texture(); }
    [[nodiscard]] const ShaderPicture* shader() const { return m_planar.get(); }
    [[nodiscard]] const ShaderPicture::Constants& constants() const { return m_constants; }
    /// Its planes, while shader() converts them.
    [[nodiscard]] const StoredFrame* planes() const { return m_planar ? &m_planes : nullptr; }
    /// Where a converted one is; empty while shader() converts.
    [[nodiscard]] StreamTexture& texture() { return m_texture; }
    [[nodiscard]] const StreamTexture& texture() const { return m_texture; }
    [[nodiscard]] Rotation rotation() const { return m_rotation; }
    /// A copy of it, to take a picture of; nullopt before the first frame.
    [[nodiscard]] std::optional<ShownPicture> capture() const;
    /// The time of the frame shown; nullopt before the first.
    [[nodiscard]] std::optional<double> shownTime() const { return m_shownTime; }
    /// Why the last frame couldn't be shown (larger than the graphics device's textures); "" when it was.
    [[nodiscard]] const std::string& error() const { return m_error; }
    /// The longest side of the renderer's textures in pixels; 0: not known.
    void setMaxTextureSize(int most);

private:
    bool show(QueuedFrame queued);
    /// By the shader; false, and `frame` is still there, when it can't.
    bool showPlanes(StoredFrame& frame);
    bool showRgba(StoredFrame frame);
    /// The renderer of the shader's picture went (a lost device, another window): it is shown again.
    void renewPlanes();
    [[nodiscard]] bool takesPlanes() const;

    std::shared_ptr<FrameQueue> m_queue;
    StreamTexture m_texture;
    // Instead of m_texture's: the shader's picture, what it shows, and who made it.
    std::unique_ptr<ShaderPicture> m_planar;
    StoredFrame m_planes;
    ShaderPicture::Constants m_constants{};
    const ShaderPictures* m_maker = nullptr;
    std::uint64_t m_refusedBy = 0; ///< the shaderPicturesNumber() of a renderer that couldn't
    int m_mostSide = 0;            ///< setMaxTextureSize()
    Rotation m_rotation = Rotation::None;
    std::optional<double> m_shownTime;
    std::uint64_t m_shownGeneration = 0; ///< shownGeneration(); the queue's start at 1
    std::string m_error;
    /// The queue's frames in the cache registry: here, not in the queue, whose last holder may be the producer's
    /// thread.
    diag::CacheRegistration m_registration;
};

} // namespace imlui::video

module :private;

namespace imlui::video {

FramePresenter::FramePresenter(std::shared_ptr<FrameQueue> queue)
    : m_queue{std::move(queue)},
      m_registration{"video.frames", diag::Bound::cap(m_queue->capacity()),
                     [frames = m_queue](const diag::CacheContext&) {
                         return diag::CacheSize{.entries = frames->size(), .bytes = frames->bytes()};
                     }} {
    m_queue->setTakesPlanes(takesPlanes());
}

bool FramePresenter::takesPlanes() const { return shaderPictures() && shaderPicturesNumber() != m_refusedBy; }

void FramePresenter::setMaxTextureSize(int most) {
    m_mostSide = most;
    m_texture.setMaxTextureSize([most] { return most; });
}

std::optional<ShownPicture> FramePresenter::capture() const {
    if (!shown()) return std::nullopt;
    if (m_planar) return shownFrame(m_planes);
    return shownFrame({.width = m_texture.width(),
                       .height = m_texture.height(),
                       .rotation = m_rotation,
                       .pixels = {std::from_range, m_texture.pixels()}});
}

bool FramePresenter::present(double now, bool running) {
    if (m_planar && (!m_planar->alive() || m_maker != shaderPictures())) renewPlanes();
    std::optional<QueuedFrame> due = m_queue->take(now);
    const std::uint64_t generation = m_queue->generation();
    if (!due && m_shownGeneration != generation) due = m_queue->takeNext();
    if (due) m_shownGeneration = generation;
    const bool changed = due && show(std::move(*due));
    m_queue->setTakesPlanes(takesPlanes());
    if (running) requestFrameAfter(m_queue->secondsUntilNext(now)); // infinite without a frame: no request
    return changed;
}

void FramePresenter::renewPlanes() {
    m_planar.reset();
    (void)show(std::exchange(m_planes, {}));
}

bool FramePresenter::show(QueuedFrame queued) {
    auto* stored = std::get_if<StoredFrame>(&queued);
    if (stored && stored->layout == PixelLayout::Rgba) return showRgba(std::move(*stored));
    if (stored && showPlanes(*stored)) return true;
    const Frame raw = stored ? planesOf(*stored) : std::move(std::get<Frame>(queued));
    StoredFrame converted{.time = raw.time,
                          .width = raw.width,
                          .height = raw.height,
                          .rotation = raw.rotation,
                          .pixels = m_queue->buffer(rgbaBytes(raw.width, raw.height))};
    if (!convertToRgba(raw, converted.pixels)) {
        m_error = "a frame without its pixels";
        return false;
    }
    return showRgba(std::move(converted));
}

bool FramePresenter::showRgba(StoredFrame frame) {
    auto before = m_texture.setFrame(std::move(frame.pixels), frame.width, frame.height);
    if (!before) {
        m_error = std::move(before.error());
        return false;
    }
    m_error.clear();
    m_queue->recycle(std::move(*before));
    if (m_planar) {
        m_planar.reset();
        m_planes = {};
    }
    m_rotation = frame.rotation;
    m_shownTime = frame.time;
    return true;
}

bool FramePresenter::showPlanes(StoredFrame& frame) {
    ShaderPictures* const pictures = shaderPictures();
    // One that is too large is refused with a message by m_texture.
    if (!takesPlanes() || (m_mostSide > 0 && std::max(frame.width, frame.height) > m_mostSide)) return false;
    const auto sameKind = [&] {
        return m_planar && m_maker == pictures && m_planes.layout == frame.layout && m_planes.bits == frame.bits &&
               m_planes.width == frame.width && m_planes.height == frame.height;
    };
    std::unique_ptr<ShaderPicture> made;
    if (!sameKind())
        made = pictures->make(pictureShader, planeFormats(frame.layout, frame.width, frame.height, frame.bits));
    ShaderPicture* const picture = made ? made.get() : sameKind() ? m_planar.get() : nullptr;
    if (!picture || !picture->update(frame.pixels)) {
        m_refusedBy = shaderPicturesNumber();
        return false;
    }
    if (made) m_planar = std::move(made);
    m_maker = pictures;
    m_queue->recycle(std::move(m_planes.pixels));
    m_planes = std::move(frame);
    m_constants = shaderConstants(m_planes);
    m_texture.clear();
    m_error.clear();
    m_rotation = m_planes.rotation;
    m_shownTime = m_planes.time;
    return true;
}

} // namespace imlui::video