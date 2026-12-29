// FrameStream: a camera whose frames come in memory, on any thread, shown as a video's are: through its queue, of which
// a live picture takes only the newest, and its presenter, whose shader or CPU converts the colors.
//
// The FrameSink is the thread's end of it. The two are apart since a camera may take its time to be off: the stream is
// gone at once, and what the thread still tells its sink goes nowhere.
export module imlui.features.camera.frame_stream;

import std;

import imlui.features.audio.capture_clock;
import imlui.features.camera.backend;
import imlui.features.camera.recorder;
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
    void opened(double frameRate);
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
};

class FrameStream final : public Stream {
public:
    /// `stop` is called once, on the main thread, when the camera is to be turned off, after the sink is closed.
    FrameStream(std::shared_ptr<FrameSink> sink, std::function<void()> stop);
    ~FrameStream() override;

    [[nodiscard]] State state() const override;
    video::MovingPicture present(int maxTextureSize) override;
    [[nodiscard]] std::expected<video::ShownPicture, std::string> capture() const override;
    [[nodiscard]] std::string cannotRecord() const override { return recorderUnsupported(); }
    [[nodiscard]] std::expected<std::shared_ptr<Recording>, std::string> record(RecordingPlan plan) override;

private:
    std::shared_ptr<FrameSink> m_sink;
    std::function<void()> m_stop;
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

void FrameSink::opened(double frameRate) {
    const std::scoped_lock lock{m_mutex};
    m_state.frameRate = frameRate;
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

FrameStream::FrameStream(std::shared_ptr<FrameSink> sink, std::function<void()> stop)
    : m_sink{std::move(sink)}, m_stop{std::move(stop)}, m_presenter{m_sink->m_queue} {}

FrameStream::~FrameStream() {
    m_sink->m_queue->close();
    if (m_stop) m_stop();
}

Stream::State FrameStream::state() const {
    State state;
    {
        const std::scoped_lock lock{m_sink->m_mutex};
        state = m_sink->m_state;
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

std::expected<video::ShownPicture, std::string> FrameStream::capture() const {
    if (std::optional<video::ShownPicture> shown = m_presenter.capture()) return std::move(*shown);
    // The first one came, and is shown in the next frame.
    if (std::optional<video::StoredFrame> first = m_sink->m_queue->newest())
        return video::shownFrame(std::move(*first));
    return std::unexpected{std::string{video::noPictureYet}};
}

std::expected<std::shared_ptr<Recording>, std::string> FrameStream::record(RecordingPlan plan) {
    auto started = startRecording(std::move(plan), state().frameRate);
    if (!started) return std::unexpected{std::move(started.error())};
    m_sink->add(std::move(started->tap));
    return std::move(started->recording);
}

} // namespace imlui::camera
