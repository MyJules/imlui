// FramePresenter: shows a FrameQueue's frames in a texture, each at its time, and has the app render just when one is
// due: 30 times a second for a video of 30 frames a second, and not at all while none waits (the queue wakes the loop
// when the next comes). An element that isn't rendered (culled, hidden) doesn't call it, so nothing is uploaded and no
// frame asked for; the first one after shows the frame of its time and passes over the late ones.
export module imlui.features.video.presenter;

import std;

import imlui.diag.cache_registry;
import imlui.features.video.convert;
import imlui.features.video.frame;
import imlui.features.video.queue;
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

    /// The picture: what to draw, and its size before the rotation. It stays after the last frame, and through a seek
    /// until the first frame of the new place.
    [[nodiscard]] StreamTexture& texture() { return m_texture; }
    [[nodiscard]] const StreamTexture& texture() const { return m_texture; }
    [[nodiscard]] Rotation rotation() const { return m_rotation; }
    /// The time of the frame shown; nullopt before the first.
    [[nodiscard]] std::optional<double> shownTime() const { return m_shownTime; }
    /// Why the last frame couldn't be shown (larger than the graphics device's textures); "" when it was.
    [[nodiscard]] const std::string& error() const { return m_error; }

private:
    bool show(QueuedFrame queued);

    std::shared_ptr<FrameQueue> m_queue;
    StreamTexture m_texture;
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
                     }} {}

bool FramePresenter::present(double now, bool running) {
    std::optional<QueuedFrame> due = m_queue->take(now);
    const std::uint64_t generation = m_queue->generation();
    if (!due && m_shownGeneration != generation) due = m_queue->takeNext();
    if (due) m_shownGeneration = generation;
    const bool changed = due && show(std::move(*due));
    if (running) requestFrameAfter(m_queue->secondsUntilNext(now)); // infinite without a frame: no request
    return changed;
}

bool FramePresenter::show(QueuedFrame queued) {
    if (const Frame* raw = std::get_if<Frame>(&queued)) {
        RgbaFrame converted{.time = raw->time,
                            .width = raw->width,
                            .height = raw->height,
                            .rotation = raw->rotation,
                            .pixels = m_queue->buffer(rgbaBytes(raw->width, raw->height))};
        if (!convertToRgba(*raw, converted.pixels)) {
            m_error = "a frame without its pixels";
            return false;
        }
        queued = std::move(converted);
    }
    auto& frame = std::get<RgbaFrame>(queued);
    auto before = m_texture.setFrame(std::move(frame.pixels), frame.width, frame.height);
    if (!before) {
        m_error = std::move(before.error());
        return false;
    }
    m_error.clear();
    m_queue->recycle(std::move(*before));
    m_rotation = frame.rotation;
    m_shownTime = frame.time;
    return true;
}

} // namespace imlui::video
