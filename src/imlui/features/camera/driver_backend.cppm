// A Backend made of a system's calls that block (a Driver): one thread looks for cameras and waits until others are
// plugged in, and each camera that is on has one that reads its pictures. The main thread waits for none of them: a
// camera that is turned off is told so, and its thread goes to a list (closing) that joins it when it is done, which
// may be a picture later. One device is open once: its next thread starts when the one before let go of it.
export module imlui.features.camera.driver_backend;

import std;

import imlui.diag.cache_registry;
import imlui.features.camera.backend;
import imlui.features.camera.frame_stream;
import imlui.features.video.frame;
import imlui.log;
import imlui.platform.leak_report;
import imlui.runtime.main_thread;

export namespace imlui::camera {

/// One camera, on a thread of its own, which destroys it too: that turns it off.
class Reader {
public:
    Reader() = default;
    virtual ~Reader() = default;
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;

    /// Turns it on. The rate it says it gives, 0: it doesn't say.
    [[nodiscard]] virtual std::expected<double, Failure> open(const Wish& wish) = 0;
    /// Waits for a picture and hands it to `take`, or returns without one: a damaged picture, a cancel().
    [[nodiscard]] virtual std::expected<void, Failure> read(const std::function<void(const video::Frame&)>& take) = 0;
    /// From another thread, at any time: a read() returns as soon as it can.
    virtual void cancel() = 0;

    // ---- for a camera with Abilities

    /// Once open() did it.
    [[nodiscard]] virtual Abilities abilities() const { return {}; }
    /// Of the picture that read() hands over.
    [[nodiscard]] virtual Exposure exposure() const { return {}; }
    /// From another thread, at any time: how it is to be from now on, the pictures going on. The point is of the
    /// picture as read() gives it, not turned.
    virtual void control(const Controls& /*controls*/) {}
    /// From another thread, at any time: Stream::takeStill(). Several are taken one after the other.
    virtual void takeStill(bool /*flash*/, StillTaken /*taken*/) {}
};

class Driver {
public:
    Driver() = default;
    virtual ~Driver() = default;
    Driver(const Driver&) = delete;
    Driver& operator=(const Driver&) = delete;

    // ---- on the thread that looks for cameras

    /// The cameras there are, without turning one on.
    [[nodiscard]] virtual std::vector<Device> list() = 0;
    /// Waits until there may be others. False: it was stopped; nothing is called on this thread any more.
    [[nodiscard]] virtual bool waitForChange() = 0;

    // ---- on any

    /// A waitForChange() returns, from now on at once.
    virtual void stop() = 0;
    /// The camera with that id, not on yet; it may be gone (its open() tells).
    [[nodiscard]] virtual std::unique_ptr<Reader> reader(const std::string& id) = 0;
};

[[nodiscard]] std::unique_ptr<Backend> driverBackend(std::shared_ptr<Driver> driver);

/// The threads there are, of cameras and of lists (tests).
[[nodiscard]] std::size_t cameraThreads();

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

/// shutdown() waits this long at most: a camera's picture comes sooner, and one that hangs in a call of the
/// OS is left to the process's end.
constexpr std::chrono::seconds cameraCloseWait{1};

/// What a thread and the main thread share.
struct ThreadState {
    std::string what; ///< for the log
    std::function<void()> cancel;
    std::atomic<bool> stopped = false;   ///< it is to end
    std::atomic<bool> finished = false;  ///< it is returning
    std::atomic<bool> abandoned = false; ///< the program ended meanwhile: nobody to tell
};

struct CameraThread {
    std::thread thread;
    std::shared_ptr<ThreadState> state;
};

/// Never deleted: a thread still in it at the program's end must not be destroyed joinable.
std::vector<CameraThread>& threads() {
    static auto* const list = platform::newUntilExit<std::vector<CameraThread>>();
    return *list;
}

const bool threadsRegistered =
    diag::registerCache("camera.threads", diag::Bound::ownedByElement(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = threads().size()}; });

void joinFinishedCameras() {
    std::erase_if(threads(), [](CameraThread& t) {
        if (!t.state->finished) return false;
        t.thread.join(); // it is returning
        return true;
    });
}

/// Runs `body` on a thread of its own.
void startCameraThread(const std::shared_ptr<ThreadState>& state, std::function<void()> body) {
    joinFinishedCameras();
    threads().push_back({.thread = std::thread{[state, body = std::move(body)] mutable {
                             body();
                             body = nullptr; // what it holds goes on this thread
                             state->finished = true;
                             if (!state->abandoned) post(&joinFinishedCameras);
                         }},
                         .state = state});
}

void stopCameraThread(ThreadState& state) {
    if (state.stopped.exchange(true)) return;
    if (state.cancel) state.cancel();
}

/// The devices that are open, by id: a thread has its device's from before it opens it until it is closed.
class OpenDevices {
public:
    /// Waits until nobody has it. False: `state` was stopped meanwhile.
    bool take(const std::string& id, const ThreadState& state) {
        std::unique_lock lock{m_mutex};
        m_changed.wait(lock, [&] { return state.stopped || !m_ids.contains(id); });
        if (state.stopped) return false;
        m_ids.insert(id);
        return true;
    }
    void giveBack(const std::string& id) {
        {
            const std::scoped_lock lock{m_mutex};
            m_ids.erase(id);
        }
        m_changed.notify_all();
    }
    /// A take() looks at its state again.
    void wake() {
        { const std::scoped_lock lock{m_mutex}; } // one that is about to wait does so first
        m_changed.notify_all();
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_changed;
    std::set<std::string> m_ids;
};

class DriverBackend final : public Backend {
public:
    explicit DriverBackend(std::shared_ptr<Driver> driver) : m_driver{std::move(driver)} {}
    ~DriverBackend() override { stopWatching(); }

    void watch(std::function<void(std::vector<Device>)> found) override;
    std::unique_ptr<Stream> open(const Device& device, const Wish& wish) override;
    void shutdown() override;

private:
    using Found = std::function<void(std::vector<Device>)>;

    void stopWatching();

    std::shared_ptr<Driver> m_driver;
    std::shared_ptr<OpenDevices> m_open = std::make_shared<OpenDevices>();
    std::shared_ptr<Found> m_found; ///< the list's thread has it weakly: gone, nobody listens any more
    std::shared_ptr<ThreadState> m_watcher;
};

void DriverBackend::watch(Found found) {
    if (m_watcher) return;
    m_found = std::make_shared<Found>(std::move(found));
    m_watcher = std::make_shared<ThreadState>();
    m_watcher->what = "the list of cameras";
    m_watcher->cancel = [driver = m_driver] { driver->stop(); };
    startCameraThread(m_watcher, [driver = m_driver, state = m_watcher, to = std::weak_ptr{m_found}] {
        do {
            std::vector<Device> devices = driver->list();
            if (state->stopped) continue; // the driver ends in waitForChange()
            post([to, devices = std::move(devices)] mutable {
                if (const auto listener = to.lock()) (*listener)(std::move(devices));
            });
        } while (driver->waitForChange() && !state->stopped);
    });
}

/// A thread's reader, where the main thread finds it to cancel it. The thread makes it known and destroys it.
struct ReaderSlot {
    std::unique_ptr<Reader> reader;
    std::mutex mutex;
    bool gone = false; ///< under the mutex: it is being destroyed

    void cancel() {
        const std::scoped_lock lock{mutex};
        if (!gone) reader->cancel();
    }
    void control(const Controls& controls) {
        const std::scoped_lock lock{mutex};
        if (!gone) reader->control(controls);
    }
    void takeStill(bool flash, StillTaken taken) {
        const std::scoped_lock lock{mutex};
        if (!gone) reader->takeStill(flash, std::move(taken));
    }
    void destroy() {
        {
            const std::scoped_lock lock{mutex};
            gone = true;
        }
        reader.reset();
    }
};

/// A camera's thread: opens it and reads until it is stopped or fails.
void readCamera(Reader& reader, const Wish& wish, const ThreadState& state, FrameSink& sink) {
    const std::expected<double, Failure> rate = reader.open(wish);
    if (!rate) {
        sink.failed(rate.error());
        return;
    }
    sink.opened(*rate, reader.abilities());
    const std::function<void(const video::Frame&)> take = [&](const video::Frame& frame) {
        sink.exposure(reader.exposure(), frame.time);
        sink.frame(frame);
    };
    while (!state.stopped) {
        if (const auto read = reader.read(take); !read) {
            sink.failed(read.error());
            return;
        }
    }
}

std::unique_ptr<Stream> DriverBackend::open(const Device& device, const Wish& wish) {
    auto sink = std::make_shared<FrameSink>();
    auto slot = std::make_shared<ReaderSlot>();
    slot->reader = m_driver->reader(device.id);
    if (!slot->reader) {
        sink->failed({.problem = Problem::Unplugged, .message = "the camera is gone"});
        return std::make_unique<FrameStream>(std::move(sink), nullptr);
    }
    auto state = std::make_shared<ThreadState>();
    state->what = std::format("the camera '{}'", device.name);
    state->cancel = [open = m_open, slot] {
        slot->cancel();
        open->wake();
    };
    startCameraThread(state, [driver = m_driver, open = m_open, slot, id = device.id, wish, state, sink] {
        const bool taken = open->take(id, *state);
        if (taken) readCamera(*slot->reader, wish, *state, *sink);
        slot->destroy(); // turns it off
        if (taken) open->giveBack(id);
    });
    return std::make_unique<FrameStream>(
        std::move(sink), [state] { stopCameraThread(*state); },
        [slot](const Controls& controls) { slot->control(controls); },
        [slot](bool flash, StillTaken taken) { slot->takeStill(flash, std::move(taken)); });
}

void DriverBackend::stopWatching() {
    m_found.reset();
    if (m_watcher) stopCameraThread(*m_watcher);
    m_watcher.reset();
}

void DriverBackend::shutdown() {
    stopWatching();
    for (const CameraThread& t : threads())
        stopCameraThread(*t.state);
    const auto until = std::chrono::steady_clock::now() + cameraCloseWait;
    joinFinishedCameras();
    while (!threads().empty() && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds{2});
        joinFinishedCameras();
    }
    for (CameraThread& t : threads()) {
        t.state->abandoned = true;
        log::warn("camera: {} doesn't end", t.state->what);
        t.thread.detach();
    }
    threads().clear();
}

} // namespace

std::unique_ptr<Backend> driverBackend(std::shared_ptr<Driver> driver) {
    return std::make_unique<DriverBackend>(std::move(driver));
}

std::size_t cameraThreads() { return threads().size(); }

} // namespace imlui::camera
