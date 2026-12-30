// FrameStream: a camera whose frames come in memory, on any thread, shown as a video's are: through its queue, of which
// a live picture takes only the newest, and its presenter, whose shader or CPU converts the colors.
//
// The FrameSink is the thread's end of it. The two are apart since a camera may take its time to be off: the stream is
// gone at once, and what the thread still tells its sink goes nowhere.
export module imlui.features.camera.frame_stream;

import std;

import imgui;
import imlui.features.audio.capture_clock;
import imlui.features.camera.backend;
import imlui.features.camera.frame_receiver;
import imlui.features.camera.recording;
import imlui.features.video.frame;
import imlui.features.video.picture;
import imlui.features.video.picture_draw;
import imlui.features.video.presenter;
import imlui.features.video.queue;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;

export namespace imlui::camera {

/// Any thread, one at a time.
class FrameSink {
public:
    FrameSink();

    /// The camera is on, its pictures are to come; `frameRate` as it says, 0: it doesn't.
    void opened(double frameRate, const Abilities& abilities = {});
    /// Of the next frame().
    void exposure(Exposure exposure, double time);
    /// A picture, copied or converted before this returns. Its `rotation` turns it upright; its `time` is the camera's
    /// clock, in seconds.
    void frame(const video::Frame& frame);
    /// There won't be any more.
    void failed(Failure failure);
    /// Also gives each picture from now on to `tap`, on the camera's thread, until it wants no more. Main thread.
    void add(std::shared_ptr<FrameTap> tap);

    /// The stream is gone: the camera is to be turned off.
    [[nodiscard]] bool closed() const { return m_queue->closed(); }

private:
    friend class FrameStream;

    std::shared_ptr<video::FrameQueue> m_queue;
    mutable std::mutex m_mutex;
    Stream::State m_state;                         ///< under the mutex
    std::vector<std::shared_ptr<FrameTap>> m_taps; ///< the same
    std::optional<double> m_litFrom;               ///< the same: the time of the first picture that is lit
};

class FrameStream final : public Stream {
public:
    /// `stop` is called once, on the main thread, when the camera is to be turned off, after the sink is closed.
    /// `control` gets the Controls, the point turned to the picture as the camera gives it; `still` what takeStill()
    /// does.
    FrameStream(std::shared_ptr<FrameSink> sink, std::function<void()> stop,
                std::function<void(const Controls&)> control = {}, std::function<void(bool, StillTaken)> still = {});
    ~FrameStream() override;

    [[nodiscard]] State state() const override;
    video::MovingPicture present(int maxTextureSize) override;
    [[nodiscard]] std::expected<video::ShownPicture, std::string> capture() const override;
    void control(const Controls& controls) override;
    void takeStill(bool flash, StillTaken taken) override {
        if (m_still) m_still(flash, std::move(taken));
    }
    [[nodiscard]] bool tappable() const override { return true; }
    void tap(std::shared_ptr<FrameTap> tap) override { m_sink->add(std::move(tap)); }
    void listen(std::shared_ptr<PictureTap> tap) override { m_sink->add(std::move(tap)); }

private:
    std::shared_ptr<FrameSink> m_sink;
    std::function<void()> m_stop;
    std::function<void(const Controls&)> m_control;
    std::function<void(bool, StillTaken)> m_still;
    video::FramePresenter m_presenter;
};

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

/// One is shown while the next comes; more would only be late.
constexpr std::size_t framesWaiting = 2;

/// Posted from the camera's thread: a wake alone renders no frame.
void askFrameForCamera() { requestFrame(); }

} // namespace

FrameSink::FrameSink()
    : m_queue{std::make_shared<video::FrameQueue>(
          video::FrameQueue::Options{.capacity = framesWaiting, .dropOldest = true})} {}

void FrameSink::opened(double frameRate, const Abilities& abilities) {
    const std::scoped_lock lock{m_mutex};
    m_state.frameRate = frameRate;
    m_state.abilities = abilities;
}

void FrameSink::exposure(Exposure exposure, double time) {
    const std::scoped_lock lock{m_mutex};
    m_state.exposure = exposure;
    if (!exposure.lit)
        m_litFrom.reset();
    else if (!m_litFrom)
        m_litFrom = time;
}

void FrameSink::frame(const video::Frame& frame) {
    const double now = audio::captureNow();
    if (m_queue->pushConverted(frame, m_queue->generation(), true) != video::FrameQueue::Push::Queued) return;
    std::vector<std::shared_ptr<FrameTap>> taps;
    {
        const std::scoped_lock lock{m_mutex};
        taps = m_taps;
    }
    for (const auto& tap : taps) {
        if (tap->frame(frame, now)) continue;
        const std::scoped_lock lock{m_mutex};
        std::erase(m_taps, tap);
    }
    const bool sideways =
        frame.rotation == video::Rotation::Clockwise90 || frame.rotation == video::Rotation::Clockwise270;
    const int width = sideways ? frame.height : frame.width;
    const int height = sideways ? frame.width : frame.height;
    {
        const std::scoped_lock lock{m_mutex};
        if (m_state.status == Stream::Status::Failed) return;
        if (m_state.status == Stream::Status::Running && m_state.width == width && m_state.height == height) return;
        m_state.status = Stream::Status::Running;
        m_state.width = width;
        m_state.height = height;
    }
    post(&askFrameForCamera);
}

void FrameSink::failed(Failure failure) {
    {
        const std::scoped_lock lock{m_mutex};
        if (m_state.status == Stream::Status::Failed) return;
        m_state.status = Stream::Status::Failed;
        m_state.failure = std::move(failure);
    }
    if (!closed()) post(&askFrameForCamera);
}

void FrameSink::add(std::shared_ptr<FrameTap> tap) {
    const std::scoped_lock lock{m_mutex};
    m_taps.push_back(std::move(tap));
}

FrameStream::FrameStream(std::shared_ptr<FrameSink> sink, std::function<void()> stop,
                         std::function<void(const Controls&)> control, std::function<void(bool, StillTaken)> still)
    : m_sink{std::move(sink)}, m_stop{std::move(stop)}, m_control{std::move(control)}, m_still{std::move(still)},
      m_presenter{m_sink->m_queue} {}

FrameStream::~FrameStream() {
    m_sink->m_queue->close();
    // Let go of now, not when the camera's thread is done: a listener is told by it that the camera is off.
    std::vector<std::shared_ptr<FrameTap>> taps;
    {
        const std::scoped_lock lock{m_sink->m_mutex};
        taps.swap(m_sink->m_taps);
    }
    taps.clear();
    if (m_stop) m_stop();
}

Stream::State FrameStream::state() const {
    State state;
    {
        const std::scoped_lock lock{m_sink->m_mutex};
        state = m_sink->m_state;
        // The picture shown is a little older than what the camera says.
        state.exposure.lit = m_sink->m_litFrom && m_presenter.shownTime() >= m_sink->m_litFrom;
    }
    if (state.status == Status::Running && !m_presenter.error().empty()) {
        state.status = Status::Failed;
        state.failure = {.message = "its picture can't be shown: " + m_presenter.error()};
    }
    return state;
}

video::MovingPicture FrameStream::present(int maxTextureSize) {
    m_presenter.setMaxTextureSize(maxTextureSize);
    // All that came is due: the newest is shown, and the queue asks for a frame when the next is there.
    m_presenter.present(std::numeric_limits<double>::infinity(), false);
    if (!m_presenter.error().empty()) requestFrame(); // state() tells
    return {.texture = m_presenter.image(),
            .rotation = m_presenter.rotation(),
            .shown = m_presenter.shown(),
            .shader = m_presenter.shader(),
            .constants = m_presenter.constants()};
}

void FrameStream::control(const Controls& controls) {
    if (!m_control) return;
    Controls stored = controls;
    if (stored.focus) {
        const ImVec2 at = video::inStored({stored.focus->x, stored.focus->y}, m_presenter.rotation());
        stored.focus = {.x = at.x, .y = at.y};
    }
    m_control(stored);
}

std::expected<video::ShownPicture, std::string> FrameStream::capture() const {
    if (std::optional<video::ShownPicture> shown = m_presenter.capture()) return std::move(*shown);
    // The first one came, and is shown in the next frame.
    if (std::optional<video::StoredFrame> first = m_sink->m_queue->newest())
        return video::shownFrame(std::move(*first));
    return std::unexpected{std::string{video::noPictureYet}};
}

} // namespace imlui::camera
