// The frames between who makes them (a decoder's thread, a camera's) and the main thread, which shows them when their
// time has come. Bounded: a decoder waits for room, a camera's oldest frame makes room.
//
// Times are the source's clock, whatever it is (a video's position): the queue only compares them with the `now` it is
// given. A seek starts a new generation: what is queued goes, and a frame the producer still pushes for the one before
// is refused, so none of the old place shows up after it.
//
// A frame that finds the queue empty wakes the main loop once (post(), then requestFrame(), as the image cache's
// decodes do): whoever shows the frames asks for its own frames from then on (secondsUntilNext()), and one that isn't
// rendered takes nothing, so the queue stays filled and wakes nobody.
export module imlui.features.video.queue;

import std;

import imlui.features.video.convert;
import imlui.features.video.frame;
import imlui.features.video.planes;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;

export namespace imlui::video {

/// A frame in the queue: with pixels of its own, or still its producer's.
using QueuedFrame = std::variant<StoredFrame, Frame>;

class FrameQueue {
public:
    struct Options {
        std::size_t capacity = 4; ///< the most frames that wait (at least 1): 8 MB each for 1920 x 1080 in RGBA
        /// A push into a full queue drops the oldest frame (a live source, whose newest is the one to see) instead of
        /// being refused (a file, which waits: waitForRoom()).
        bool dropOldest = false;
    };
    enum class Push {
        Queued,
        Full,    ///< no room, and not dropOldest
        Stale,   ///< of a generation that is over
        Closed,  ///< close() was called
        Invalid, ///< pushConverted(): a frame convertToRgba() doesn't take
    };
    /// A frame this close to its time (seconds) is due: the frame rendered for it may come a rounding error early.
    static constexpr double dueTolerance = 0.001;

    FrameQueue();
    explicit FrameQueue(Options options);

    // ---- the producer, on any thread (one at a time)

    /// Queues a frame of `generation`, later in time than the one pushed before it.
    Push push(QueuedFrame frame, std::uint64_t generation);
    /// Converts `frame` on the calling thread, into a buffer the queue got back, and queues it. Converts nothing the
    /// queue wouldn't take. With `planes` they are copied as they are instead, where the consumer draws those
    /// (setTakesPlanes()) and the layout has them.
    Push pushConverted(const Frame& frame, std::uint64_t generation, bool planes = false);
    /// Waits until there is room for a frame of `generation`. False when there won't be: another generation started, or
    /// the queue was closed.
    [[nodiscard]] bool waitForRoom(std::uint64_t generation);
    /// Waits while the queue is full for `generation`, at most `seconds` (infinity: for good) and until a nudge():
    /// false when it still is. A producer whose clock runs without the consumer looks at it in between (dropLate()).
    [[nodiscard]] bool waitWhileFull(std::uint64_t generation, double seconds);
    /// Drops the frames that wait and are late at `now`, all but the newest of them: the consumer isn't taking them.
    void dropLate(double now);
    /// The generation frames are taken for now (1 at first): after a seek, decode from its place and push with this.
    [[nodiscard]] std::uint64_t generation() const;
    [[nodiscard]] bool closed() const;

    // ---- the consumer, on the main thread

    /// The newest frame whose time has come at `now`; those before it are dropped. Nullopt when none has.
    [[nodiscard]] std::optional<QueuedFrame> take(double now);
    /// The first frame that waits, whatever its time.
    [[nodiscard]] std::optional<QueuedFrame> takeNext();
    /// A copy of the newest frame that waits, which goes on waiting; nullopt without one with pixels of its own.
    [[nodiscard]] std::optional<StoredFrame> newest() const;
    /// Seconds from `now` until the next frame's time: 0 when it has come, infinite without a frame.
    [[nodiscard]] double secondsUntilNext(double now) const;
    /// A seek: drops the frames that wait and starts a new generation, which it returns.
    std::uint64_t newGeneration();
    /// Drops the frames that wait, in the same generation.
    void clear();
    /// Whether it draws frames that aren't converted; false at first. Those that wait stay what they are.
    void setTakesPlanes(bool takes) { m_takesPlanes = takes; }
    /// A waitWhileFull() returns now: something its producer goes by changed.
    void nudge();
    /// No frame comes in any more, and a producer that waits returns: before joining its thread. For good.
    void close();
    /// Gives a buffer that was shown back for pushConverted().
    void recycle(std::vector<std::uint8_t> buffer);
    /// A buffer of `bytes`: one given back, or a new one. Any thread.
    [[nodiscard]] std::vector<std::uint8_t> buffer(std::size_t bytes);

    // ---- both

    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] std::size_t capacity() const { return m_options.capacity; }
    /// The bytes of the stored frames that wait and of the buffers given back.
    [[nodiscard]] std::size_t bytes() const;
    /// The frames never shown: late ones take() passed over, and the oldest that made room.
    [[nodiscard]] std::uint64_t dropped() const;

private:
    /// Why a frame of `generation` can't come in now, or Queued. Under the lock.
    [[nodiscard]] Push admits(std::uint64_t generation) const;
    /// Keeps a stored frame's buffer. Under the lock.
    void keepBuffer(std::vector<std::uint8_t> buffer);

    Options m_options;
    mutable std::mutex m_mutex;     ///< guards what follows
    std::condition_variable m_room; ///< a frame left, another generation started, or closed
    std::deque<QueuedFrame> m_frames;
    std::vector<std::vector<std::uint8_t>> m_buffers; ///< given back, at most capacity + 1
    std::uint64_t m_generation = 1;
    std::uint64_t m_dropped = 0;
    bool m_closed = false;
    bool m_nudged = false;
    std::atomic<bool> m_takesPlanes = false;
};

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

double timeOf(const QueuedFrame& frame) {
    return std::visit([](const auto& f) { return f.time; }, frame);
}

/// Posted from the producer's thread: a wake alone renders no frame.
void askFrameForVideo() { requestFrame(); }

} // namespace

FrameQueue::FrameQueue() : FrameQueue(Options{}) {}

FrameQueue::FrameQueue(Options options) : m_options{options} {
    m_options.capacity = std::max<std::size_t>(1, m_options.capacity);
}

FrameQueue::Push FrameQueue::admits(std::uint64_t generation) const {
    if (m_closed) return Push::Closed;
    if (generation != m_generation) return Push::Stale;
    if (m_frames.size() >= m_options.capacity && !m_options.dropOldest) return Push::Full;
    return Push::Queued;
}

FrameQueue::Push FrameQueue::push(QueuedFrame frame, std::uint64_t generation) {
    bool wasEmpty = false;
    std::optional<QueuedFrame> oldest; // destroyed after the lock: it may be the last to hold its producer's memory
    {
        const std::scoped_lock lock{m_mutex};
        if (const Push admitted = admits(generation); admitted != Push::Queued) return admitted;
        if (m_frames.size() >= m_options.capacity) {
            oldest = std::move(m_frames.front());
            m_frames.pop_front();
            ++m_dropped;
            if (auto* stored = std::get_if<StoredFrame>(&*oldest)) keepBuffer(std::move(stored->pixels));
        }
        wasEmpty = m_frames.empty() && !oldest;
        m_frames.push_back(std::move(frame));
    }
    if (wasEmpty) post(&askFrameForVideo);
    return Push::Queued;
}

FrameQueue::Push FrameQueue::pushConverted(const Frame& frame, std::uint64_t generation, bool planes) {
    {
        const std::scoped_lock lock{m_mutex};
        if (const Push admitted = admits(generation); admitted != Push::Queued) return admitted;
    }
    StoredFrame stored{.time = frame.time, .width = frame.width, .height = frame.height, .rotation = frame.rotation};
    if (const std::size_t bytes = planes && m_takesPlanes ? planeBytes(frame) : 0; bytes > 0) {
        stored.layout = frame.layout;
        stored.bits = frame.bits;
        stored.color = frame.color;
        stored.pixels = buffer(bytes);
        if (!copyPlanes(frame, stored.pixels)) return Push::Invalid;
    } else {
        stored.pixels = buffer(rgbaBytes(frame.width, frame.height));
        if (!convertToRgba(frame, stored.pixels)) return Push::Invalid;
    }
    return push(std::move(stored), generation);
}

bool FrameQueue::waitForRoom(std::uint64_t generation) {
    std::unique_lock lock{m_mutex};
    m_room.wait(lock, [&] { return admits(generation) != Push::Full; });
    return admits(generation) == Push::Queued;
}

bool FrameQueue::waitWhileFull(std::uint64_t generation, double seconds) {
    std::unique_lock lock{m_mutex};
    const auto done = [&] { return m_nudged || admits(generation) != Push::Full; };
    if (std::isfinite(seconds))
        (void)m_room.wait_for(lock, std::chrono::duration<double>{seconds}, done);
    else
        m_room.wait(lock, done);
    m_nudged = false;
    return admits(generation) != Push::Full;
}

void FrameQueue::dropLate(double now) {
    std::vector<QueuedFrame> late; // destroyed after the lock, as in push()
    const std::scoped_lock lock{m_mutex};
    while (m_frames.size() > 1 && timeOf(m_frames[1]) <= now + dueTolerance) {
        ++m_dropped;
        if (auto* stored = std::get_if<StoredFrame>(&m_frames.front()))
            keepBuffer(std::move(stored->pixels));
        else
            late.push_back(std::move(m_frames.front()));
        m_frames.pop_front();
    }
}

std::uint64_t FrameQueue::generation() const {
    const std::scoped_lock lock{m_mutex};
    return m_generation;
}

bool FrameQueue::closed() const {
    const std::scoped_lock lock{m_mutex};
    return m_closed;
}

std::optional<QueuedFrame> FrameQueue::take(double now) {
    std::optional<QueuedFrame> due;
    std::vector<QueuedFrame> late; // destroyed after the lock, as in push()
    {
        const std::scoped_lock lock{m_mutex};
        while (!m_frames.empty() && timeOf(m_frames.front()) <= now + dueTolerance) {
            if (due) {
                ++m_dropped;
                if (auto* stored = std::get_if<StoredFrame>(&*due))
                    keepBuffer(std::move(stored->pixels));
                else
                    late.push_back(std::move(*due));
            }
            due = std::move(m_frames.front());
            m_frames.pop_front();
        }
    }
    if (due) m_room.notify_all();
    return due;
}

std::optional<QueuedFrame> FrameQueue::takeNext() {
    std::optional<QueuedFrame> next;
    {
        const std::scoped_lock lock{m_mutex};
        if (m_frames.empty()) return std::nullopt;
        next = std::move(m_frames.front());
        m_frames.pop_front();
    }
    m_room.notify_all();
    return next;
}

std::optional<StoredFrame> FrameQueue::newest() const {
    const std::scoped_lock lock{m_mutex};
    const auto* const stored = m_frames.empty() ? nullptr : std::get_if<StoredFrame>(&m_frames.back());
    return stored ? std::optional{*stored} : std::nullopt;
}

double FrameQueue::secondsUntilNext(double now) const {
    const std::scoped_lock lock{m_mutex};
    if (m_frames.empty()) return std::numeric_limits<double>::infinity();
    return std::max(0.0, timeOf(m_frames.front()) - now);
}

std::uint64_t FrameQueue::newGeneration() {
    std::uint64_t started = 0;
    {
        const std::scoped_lock lock{m_mutex};
        started = ++m_generation;
    }
    clear(); // what is pushed meanwhile for the generation before is refused
    return started;
}

void FrameQueue::clear() {
    std::deque<QueuedFrame> gone; // destroyed after the lock, as in push()
    {
        const std::scoped_lock lock{m_mutex};
        gone.swap(m_frames);
        for (QueuedFrame& frame : gone)
            if (auto* stored = std::get_if<StoredFrame>(&frame)) keepBuffer(std::move(stored->pixels));
    }
    m_room.notify_all();
}

void FrameQueue::nudge() {
    {
        const std::scoped_lock lock{m_mutex};
        m_nudged = true;
    }
    m_room.notify_all();
}

void FrameQueue::close() {
    {
        const std::scoped_lock lock{m_mutex};
        m_closed = true;
    }
    m_room.notify_all();
}

void FrameQueue::keepBuffer(std::vector<std::uint8_t> buffer) {
    // One more than the frames that wait: the one shown.
    if (!buffer.empty() && m_buffers.size() <= m_options.capacity) m_buffers.push_back(std::move(buffer));
}

void FrameQueue::recycle(std::vector<std::uint8_t> buffer) {
    const std::scoped_lock lock{m_mutex};
    keepBuffer(std::move(buffer));
}

std::vector<std::uint8_t> FrameQueue::buffer(std::size_t bytes) {
    {
        const std::scoped_lock lock{m_mutex};
        while (!m_buffers.empty()) {
            std::vector<std::uint8_t> kept = std::move(m_buffers.back());
            m_buffers.pop_back();
            if (kept.size() == bytes) return kept;
            // Of another size: the video's changed, and none like it comes again.
        }
    }
    return std::vector<std::uint8_t>(bytes);
}

std::size_t FrameQueue::size() const {
    const std::scoped_lock lock{m_mutex};
    return m_frames.size();
}

std::size_t FrameQueue::bytes() const {
    const std::scoped_lock lock{m_mutex};
    std::size_t sum = 0;
    for (const QueuedFrame& frame : m_frames)
        if (const auto* stored = std::get_if<StoredFrame>(&frame)) sum += stored->pixels.capacity();
    for (const auto& buffer : m_buffers)
        sum += buffer.capacity();
    return sum;
}

std::uint64_t FrameQueue::dropped() const {
    const std::scoped_lock lock{m_mutex};
    return m_dropped;
}

} // namespace imlui::video
