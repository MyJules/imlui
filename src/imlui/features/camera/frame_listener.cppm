// FrameListener: a `Camera`'s pictures for an app's own C++, to read a QR code in them, to find a face, to pick a color.
// docs/extending.md ("Reading a camera's pictures in your own C++") has it in an app.
//
//   class Meter final : public imlui::ScriptObject {
//       static void declare(imlui::TypeBuilder<Meter>& t) {
//           t.property("listener", &Meter::listener).property("brightness", &Meter::brightness);
//       }
//       imlui::Live<double> m_brightness{*this, "brightness"};
//       imlui::camera::FrameListener m_listener{{.perSecond = 5, .longestSide = 640,
//           .frame = [this](const imlui::camera::CameraFrame& frame) { m_brightness.set(mean(frame.grey)); }}};
//   };
//   Camera { frameListener = meter.listener }   -- in Lua
//
// Three threads: the camera's makes the picture, when one is due, and leaves it in a place that holds one, the newest;
// the listener's own takes it from there and calls the app; the main one ties the two together as the element comes and
// goes. So an app that is slow misses pictures, and neither the preview nor a recording waits for it. In a browser, whose
// programs have no threads, all of it is the main one's: the app is called from post(), between two frames of the UI.
export module imlui.features.camera.frame_listener;

import std;

import lua;
import imlui.features.camera.frame_receiver;
import imlui.features.camera.recording;
import imlui.features.camera.upright_picture;
import imlui.features.video.frame;
import imlui.lua.errors;
import imlui.runtime.background;
import imlui.runtime.main_thread;
import imlui.types.lua_convert;

export namespace imlui::camera {

/// A camera's picture as an app's code gets it: upright however a phone is held, and as the camera saw it, never
/// mirrored, so that text in it reads right. Its memory is good during the call alone: copy what is to stay.
struct CameraFrame {
    int width = 0;
    int height = 0;
    std::span<const std::uint8_t> grey{}; ///< `width` x `height` bytes, row by row, no padding: 0 black to 255 white
    std::span<const std::uint8_t> rgba{}; ///< 4 bytes a pixel, the same way; empty unless Options::color
    std::chrono::steady_clock::time_point time{}; ///< when it came from the camera
    /// The `Camera` shows it with left and right swapped: what is at `x` here is at `width - x` on the screen.
    bool shownMirrored = false;
};

/// `perSecond`: all the camera gives.
inline constexpr double everyFrame = std::numeric_limits<double>::infinity();

/// Takes the pictures of the `Camera` whose `frameListener` it is in Lua, one Camera's at a time. It doesn't turn the
/// camera on, nor keep it on: that is the element's, which has it on while it is seen.
///
/// `frame`, `started` and `stopped` are called on a thread of the listener's own, one after the other (in a browser on the
/// main thread). They may take their time: pictures that come meanwhile are left out but for the newest. Lua, notify()
/// and emit() are the main thread's: hand results over by a Live, or the owner's handle().post(). What they throw is
/// reported as a script error.
class FrameListener {
public:
    struct Options {
        /// The most pictures a second, over 0 (else std::invalid_argument).
        double perSecond = 10;
        /// No side is to be longer, in pixels: a whole part of the camera's size (a half, a third). 0: as it is.
        int longestSide = 0;
        bool color = false; ///< CameraFrame::rgba too
        std::function<void(const CameraFrame&)> frame{};
        /// Pictures of this size are to come: the camera came on, or its pictures have another size (a phone was turned).
        std::function<void(int width, int height)> started{};
        /// The camera is off, or was given another listener.
        std::function<void()> stopped{};
    };

    explicit FrameListener(Options options);
    /// Nothing is called any more once it returns: it waits for a call that goes on, so don't wait in one for the thread
    /// that destroys this. Any thread; inside a call too, which then is the last and may end after this.
    /// So a member that its functions use must be declared before it.
    ~FrameListener();
    FrameListener(const FrameListener&) = delete;
    FrameListener& operator=(const FrameListener&) = delete;

    /// The value for `frameListener`. Main thread.
    [[nodiscard]] std::shared_ptr<FrameReceiver> receiver() const;

private:
    class Core;
    class Tap;
    std::shared_ptr<Core> m_core;
};

} // namespace imlui::camera

/// A property whose getter returns `const FrameListener&` is what Lua hands to a `Camera`.
template <>
struct imlui::LuaConvert<imlui::camera::FrameListener> {
    static constexpr std::string_view name = "FrameListener";
    static std::string luaType() { return "FrameListener"; }
    static void push(lua::State* s, const imlui::camera::FrameListener& listener) {
        LuaConvert<std::shared_ptr<imlui::camera::FrameReceiver>>::push(s, listener.receiver());
    }
};

module :private;

namespace imlui::camera {

/// What the three threads share.
class FrameListener::Core final : public FrameReceiver, public std::enable_shared_from_this<Core> {
public:
    /// A picture on its way to the app.
    struct Listened {
        std::uint64_t stream = 0; ///< the tap's it is of
        UprightPicture picture{};
        double time = 0;
    };

    explicit Core(Options options)
        : perSecond{options.perSecond}, longestSide{std::max(options.longestSide, 0)}, color{options.color},
          m_frame{std::move(options.frame)}, m_started{std::move(options.started)},
          m_stopped{std::move(options.stopped)} {}

    const double perSecond;
    const int longestSide;
    const bool color;

    // ---- the main thread
    std::shared_ptr<PictureTap> follow(const void* camera, bool mirrored) override;
    void leave(const void* camera) override;

    // ---- a tap's
    [[nodiscard]] bool listensTo(std::uint64_t stream) const;
    /// One whose memory can be used again, or a new one.
    [[nodiscard]] Listened blank();
    void put(Listened picture);
    void streamEnded(std::uint64_t stream);

    // ---- any
    void close();

private:
    /// What the app was told by `started`.
    struct Told {
        std::uint64_t stream = 0;
        int width = 0;
        int height = 0;
    };

    // Under the mutex.
    void detach();
    void startThread();
    /// There may be work: has it done.
    void wake();
    [[nodiscard]] bool hasWork() const { return m_waiting || (m_told && m_told->stream != m_stream); }

    void run();
    /// One thing the app is to be told. With the lock, which is let go meanwhile.
    void work(std::unique_lock<std::mutex>& lock);
    template <class F>
    void call(std::unique_lock<std::mutex>& lock, const F& function);
    /// What the app's functions hold goes, once none is called any more. Without the lock.
    void forget();

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_closed = false;
    const void* m_camera = nullptr; ///< whose it is
    std::uint64_t m_streams = 0;    ///< there were so far
    std::uint64_t m_stream = 0;     ///< the one its pictures are of; 0: none
    bool m_mirrored = false;
    std::optional<Listened> m_waiting;
    std::optional<Listened> m_spare;
    std::optional<Told> m_told;
    bool m_calling = false; ///< a function of the app's goes on
    std::thread m_thread;

    // The listener's thread's, but for forget().
    std::function<void(const CameraFrame&)> m_frame;
    std::function<void(int, int)> m_started;
    std::function<void()> m_stopped;
};

/// One stream's end of it.
class FrameListener::Tap final : public PictureTap {
public:
    Tap(std::shared_ptr<Core> core, std::uint64_t stream) : m_core{std::move(core)}, m_stream{stream} {}
    ~Tap() override { m_core->streamEnded(m_stream); }

    [[nodiscard]] bool over() const override { return !m_core->listensTo(m_stream); }
    [[nodiscard]] std::optional<int> due(double now) const override {
        return now >= m_next ? std::optional{m_core->longestSide} : std::nullopt;
    }
    bool frame(const video::Frame& frame, double now) override;

private:
    std::shared_ptr<Core> m_core;
    std::uint64_t m_stream;
    double m_next = 0; ///< no picture before that
    std::vector<std::uint8_t> m_scratch;
};

bool FrameListener::Tap::frame(const video::Frame& frame, double now) {
    if (over()) return false;
    if (!due(now)) return true;
    // From when it was due, not from when it came: else a camera's 30 a second would make 7 of 10.
    const double step = 1 / m_core->perSecond;
    m_next = now - m_next > step ? now + step : m_next + step;
    Core::Listened made = m_core->blank();
    made.stream = m_stream;
    made.time = now;
    if (makeUpright(frame, m_core->longestSide, m_core->color, made.picture, m_scratch)) m_core->put(std::move(made));
    return true;
}

std::shared_ptr<PictureTap> FrameListener::Core::follow(const void* camera, bool mirrored) {
    {
        const std::scoped_lock lock{m_mutex};
        if (m_closed || (m_camera && m_camera != camera)) return nullptr;
        m_camera = camera;
        m_mirrored = mirrored;
        if (m_stream != 0) return nullptr;
        startThread();
        m_stream = ++m_streams;
    }
    return std::make_shared<Tap>(shared_from_this(), m_streams); // which this thread alone changes
}

void FrameListener::Core::leave(const void* camera) {
    const std::scoped_lock lock{m_mutex};
    if (m_camera != camera) return;
    m_camera = nullptr;
    detach();
}

void FrameListener::Core::streamEnded(std::uint64_t stream) {
    const std::scoped_lock lock{m_mutex};
    if (m_stream == stream) detach();
}

void FrameListener::Core::detach() {
    m_stream = 0;
    if (m_waiting) m_spare = std::exchange(m_waiting, std::nullopt);
    wake();
}

bool FrameListener::Core::listensTo(std::uint64_t stream) const {
    const std::scoped_lock lock{m_mutex};
    return m_stream == stream;
}

FrameListener::Core::Listened FrameListener::Core::blank() {
    const std::scoped_lock lock{m_mutex};
    // One that waits is late now: there are never more than two, this one and the app's.
    if (m_waiting) return *std::exchange(m_waiting, std::nullopt);
    if (m_spare) return *std::exchange(m_spare, std::nullopt);
    return {};
}

void FrameListener::Core::put(Listened picture) {
    const std::scoped_lock lock{m_mutex};
    if (m_stream != picture.stream) return;
    m_waiting = std::move(picture);
    wake();
}

void FrameListener::Core::wake() {
    if constexpr (hasThreads) {
        m_wake.notify_all();
    } else {
        post([core = shared_from_this()] {
            std::unique_lock lock{core->m_mutex};
            while (!core->m_closed && core->hasWork())
                core->work(lock);
            if (!core->m_closed || core->m_calling) return;
            lock.unlock();
            core->forget();
        });
    }
}

void FrameListener::Core::startThread() {
    if constexpr (hasThreads) {
        if (!m_thread.joinable()) m_thread = std::thread{[core = shared_from_this()] { core->run(); }};
    }
}

void FrameListener::Core::run() {
    {
        std::unique_lock lock{m_mutex};
        while (true) {
            m_wake.wait(lock, [this] { return m_closed || hasWork(); });
            if (m_closed) break;
            work(lock);
        }
    }
    forget();
}

template <class F>
void FrameListener::Core::call(std::unique_lock<std::mutex>& lock, const F& function) {
    m_calling = true;
    lock.unlock();
    try {
        function();
    } catch (const std::exception& e) {
        post([what = std::string{e.what()}] { luaui::reportException("FrameListener", {}, what.c_str()); });
    } catch (...) {
        post([] { luaui::reportException("FrameListener", {}, nullptr); });
    }
    lock.lock();
    m_calling = false;
}

void FrameListener::Core::work(std::unique_lock<std::mutex>& lock) {
    if (m_told && m_told->stream != m_stream) {
        m_told.reset();
        if (m_stopped) call(lock, m_stopped);
        return;
    }
    Listened next = *std::exchange(m_waiting, std::nullopt);
    const UprightPicture& picture = next.picture;
    if (!m_told || m_told->width != picture.width || m_told->height != picture.height) {
        m_told = {.stream = next.stream, .width = picture.width, .height = picture.height};
        if (m_started) call(lock, [&] { m_started(picture.width, picture.height); });
        if (m_closed || m_stream != next.stream) return;
    }
    if (m_frame) {
        using Clock = std::chrono::steady_clock;
        const CameraFrame frame{
            .width = picture.width,
            .height = picture.height,
            .grey = picture.grey,
            .rgba = picture.rgba,
            .time = Clock::time_point{std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>{next.time})}, // audio::captureNow() is this clock's
            .shownMirrored = m_mirrored};
        call(lock, [&] { m_frame(frame); });
    }
    if (!m_spare && !m_closed) m_spare = std::move(next);
}

void FrameListener::Core::forget() {
    m_frame = nullptr;
    m_started = nullptr;
    m_stopped = nullptr;
}

void FrameListener::Core::close() {
    std::thread thread;
    bool called = false;
    {
        const std::scoped_lock lock{m_mutex};
        called = m_calling;
        m_closed = true;
        m_camera = nullptr;
        m_stream = 0;
        m_waiting.reset();
        m_spare.reset();
        thread.swap(m_thread);
        m_wake.notify_all();
    }
    if (!thread.joinable()) {
        if (!called) forget(); // else, without threads, it goes on further up the stack
    } else if (thread.get_id() == std::this_thread::get_id()) {
        thread.detach(); // it ends with the call that goes on
    } else {
        thread.join();
    }
}

FrameListener::FrameListener(Options options) {
    if (!(options.perSecond > 0)) throw std::invalid_argument{"FrameListener: perSecond must be over 0"};
    m_core = std::make_shared<Core>(std::move(options));
}
FrameListener::~FrameListener() { m_core->close(); }

std::shared_ptr<FrameReceiver> FrameListener::receiver() const { return m_core; }

} // namespace imlui::camera
