// The threads the picker (imlui.features.filedialogs.backends.tui) asks the disk on: its own, so a call that never
// returns holds none of the background runner's.
//
// A disk call can block in the OS for good: a hard NFS mount whose server is gone, some states of an SMB share. Nothing
// reaches it there, a cancel neither. On the runner's Tasks lane (2 to 8 workers, which all of the app's runAsync work
// shares) every try on such a drive (up, the picker opened again, the path typed again) would hold one more worker
// until the app ends. Here:
//  - a call runs on one of `threads` workers (started as calls come, diskCallThreads), the first come first;
//  - a call that hasn't returned after `timeout` (diskCallTimeout) is stuck: a watchdog thread fails it with
//    driveNotAnswering, its worker is left in it (detached), and a new worker takes the calls after it;
//  - while a call is stuck its root is too: the drive ("C:"), the network share ("\\server\share") or, elsewhere than
//    on Windows, the mount the path is on (from /proc/self/mounts, on Linux and Android) and, on the root file system
//    or where the mounts aren't known, the path itself; all from the text alone (rootOf()). A call on a path under it
//    fails at once, rather than block one more thread; the work's MayAsk says so for each path it would look at, so a
//    call that looks at several (where the picker opens, a link in a folder listed) passes over those;
//  - once `stuckLimit` workers (stuckDiskCallLimit) are left in stuck calls, every call fails at once
//    (tooManyNotAnswering) and those waiting too, until one comes back. So there are at most stuckLimit + 2 * threads
//    workers, and the watchdog;
//  - a stuck call that returns ends its worker and frees its root. What it answers then counts for nothing: its
//    promise was settled with the failure.
// A worker left in a call keeps only what is its own: the work with its copies (the strings, the promise) and the
// shared state, never the DiskCalls. So it may return after shutdown(), after the app ended, as the process exits; it
// then settles a promise, which posts to the main thread's queue, never destroyed (imlui.runtime.main_thread), and may
// log (imlui.log's sinks are never destroyed either): as a task the background runner detached at its shutdown.
//
// shutdown() is the runner's for these threads (shutdownBackground() calls it for the picker's, through
// addBackgroundShutdown): it stops the token the work gets, drops the calls queued (their promises cancel their
// futures) and joins the workers if they all end by the deadline, else detaches them. The workers left in stuck calls
// aren't waited for. Calls after it start a new set of threads.
export module imlui.features.filedialogs.backends.tui.disk_calls;

import std;

import imlui.log;
import imlui.features.filedialogs.backends.tui.folders;
import imlui.runtime.background;

namespace imlui::filedialogs {

struct DiskCallsShared;

} // namespace imlui::filedialogs

export namespace imlui::filedialogs {

/// The workers that take the picker's disk calls.
constexpr std::size_t diskCallThreads = 2;
/// How long a disk call runs before it counts as stuck: a slow network share answers within it, a disk spinning up
/// mostly too. One that answers later frees its drive again.
constexpr std::chrono::milliseconds diskCallTimeout{5000};
/// The most workers left in stuck calls: beyond them every call fails at once.
constexpr std::size_t stuckDiskCallLimit = 4;

/// Threads of their own for calls that ask a drive, where a call may never return. Thread-safe.
class DiskCalls {
public:
    /// The work of a call, on a worker: `stop` is stopped by shutdown(); `mayAsk` before each path it looks at.
    using Work = std::function<void(const std::stop_token& stop, const MayAsk& mayAsk)>;
    /// Why a call failed: it is stuck, its drive is, or too many are. On the calling thread or the watchdog's.
    using Failed = std::function<void(std::string message)>;

    struct Options {
        std::size_t threads = diskCallThreads;
        std::chrono::milliseconds timeout = diskCallTimeout;
        std::size_t stuckLimit = stuckDiskCallLimit;
    };

    DiskCalls();
    explicit DiskCalls(Options options);
    /// shutdown(), waiting the runner's while (backgroundShutdownWait).
    ~DiskCalls();
    DiskCalls(const DiskCalls&) = delete;
    DiskCalls& operator=(const DiskCalls&) = delete;
    DiskCalls(DiskCalls&&) = delete;
    DiskCalls& operator=(DiskCalls&&) = delete;

    /// Runs `work` on a worker: the call is about `path` ("" for none known: the work's MayAsk tells). When `path` is
    /// under a stuck root, or too many calls are stuck, or no thread can be started, `failed(message)` runs instead,
    /// here, and `work` never does; when the call doesn't return in time, `failed(driveNotAnswering)` runs on the
    /// watchdog. After shutdown() began, `work` is dropped (destroyed, unrun).
    void run(std::string_view path, Work work, Failed failed);

    /// Ends the threads, as the module comment says: those that serve are joined when they all end by `deadline`,
    /// else detached. Must not be called from a call's work.
    void shutdown(std::chrono::steady_clock::time_point deadline);

    /// Tests: shutdown() (waiting the runner's while), and the calls after it run with `options`.
    void restart(Options options);

    /// The workers left in stuck calls now (stale as soon as it returns; for tests).
    [[nodiscard]] std::size_t stuckCount() const;

    /// What a stuck call on `path` holds up, from its text alone: on Windows its drive ("C:") or network share
    /// ("\\server\share", in lower case), elsewhere rootAmong() the system's mount points (Linux and Android: those
    /// /proc/self/mounts lists, read at most once a second; none elsewhere); "" for a path that isn't absolute (nothing
    /// is held up).
    [[nodiscard]] static std::string rootOf(std::string_view path);
    /// Elsewhere than on Windows (there: rootOf()): the longest of `mountPoints` that `path` is or is under, so that
    /// every path on a mount whose server is gone fails at once after the first; the path itself (normalized, without
    /// a separator at its end) when that is "/" or none: a call stuck on the root file system holds up its own path
    /// and what is under it, not the whole system.
    [[nodiscard]] static std::string rootAmong(std::string_view path, std::span<const std::string> mountPoints);

private:
    /// The current set of threads, made when there is none.
    [[nodiscard]] std::shared_ptr<DiskCallsShared> current();

    mutable std::mutex m_mutex;
    Options m_options;
    std::shared_ptr<DiskCallsShared> m_shared; ///< nullptr until a call, and after shutdown()
};

} // namespace imlui::filedialogs

module :private;

namespace imlui::filedialogs {

using DiskCallClock = std::chrono::steady_clock;

/// What the workers and the watchdog of one set share, from its first call to its shutdown: each holds it, so one left
/// in a stuck call keeps it alive.
struct DiskCallsShared {
    struct Job {
        std::string root;
        DiskCalls::Work work;
        DiskCalls::Failed failed;
    };
    /// A worker: serving, or left in a stuck call.
    struct Worker {
        std::thread thread;            ///< detached once it is stuck
        bool busy = false;             ///< in a call
        bool stuck = false;            ///< left in it
        DiskCallClock::time_point since; ///< when the call began
        std::string root;              ///< the call's, as far as it is known ("": not known)
        DiskCalls::Failed failed;      ///< the call's, until it returns or is stuck
    };

    explicit DiskCallsShared(const DiskCalls::Options& o) : options{o} {}

    const DiskCalls::Options options;
    std::mutex mutex;
    std::condition_variable wake;    ///< a call was queued, or the set is closing (the workers)
    std::condition_variable watch;   ///< a call began, or the set is closing (the watchdog)
    std::condition_variable exited;  ///< a serving worker or the watchdog ended
    std::deque<Job> queue;
    std::vector<std::shared_ptr<Worker>> workers; ///< serving and stuck ones
    std::thread watchdog;
    std::size_t idle = 0;  ///< serving workers waiting for a call
    std::size_t stuck = 0; ///< workers left in stuck calls
    std::size_t live = 0;  ///< serving workers and the watchdog whose loop hasn't ended: what shutdown() waits for
    std::map<std::string, std::size_t, std::less<>> stuckRoots; ///< the stuck calls on each root
    bool closing = false;
    std::stop_source stop; ///< the token every call's work gets
};

namespace {

using DiskCallWorker = DiskCallsShared::Worker;

bool isPathSeparator(char c) { return c == '/' || c == '\\'; }

/// Whether `root` is `stuckRoot` or under it.
bool isUnderRoot(std::string_view root, std::string_view stuckRoot) {
    if (stuckRoot.empty() || !root.starts_with(stuckRoot)) return false;
    return root.size() == stuckRoot.size() || isPathSeparator(stuckRoot.back()) ||
           isPathSeparator(root[stuckRoot.size()]);
}

#if !defined(_WIN32)
/// The mount points of the system, as /proc/self/mounts lists them (Linux, Android; none elsewhere, or when it can't
/// be read). Reading it asks no mount. Kept for a second: a listing asks about every link in a folder.
std::vector<std::string> systemMountPoints() {
    static std::mutex mutex;
    static std::vector<std::string> points;
    static std::optional<DiskCallClock::time_point> read;
    const std::scoped_lock lock{mutex};
    const DiskCallClock::time_point now = DiskCallClock::now();
    if (read && now - *read < std::chrono::seconds{1}) return points;
    read = now;
    points.clear();
#if defined(__linux__)
    std::ifstream mounts{"/proc/self/mounts"};
    for (std::string line; std::getline(mounts, line);) {
        // "device mountpoint type options 0 0": a space, tab, newline or backslash in a name is \040, \011, \012, \134.
        const std::size_t from = line.find(' ');
        if (from == std::string::npos) continue;
        const std::size_t to = line.find(' ', from + 1);
        const std::size_t length = to == std::string::npos ? to : to - from - 1;
        const std::string_view field = std::string_view{line}.substr(from + 1, length);
        std::string point;
        for (std::size_t i = 0; i < field.size(); ++i) {
            const auto octal = [&](std::size_t at) {
                return at < field.size() && field[at] >= '0' && field[at] <= '7';
            };
            if (field[i] == '\\' && octal(i + 1) && octal(i + 2) && octal(i + 3)) {
                point += static_cast<char>((field[i + 1] - '0') * 64 + (field[i + 2] - '0') * 8 + (field[i + 3] - '0'));
                i += 3;
            } else {
                point += field[i];
            }
        }
        if (point.starts_with('/')) points.push_back(std::move(point));
    }
#endif
    return points;
}
#endif

/// Whether a call on `root` must fail at once. With the shared lock held.
bool isStuckRoot(const DiskCallsShared& shared, std::string_view root) {
    return !root.empty() && std::ranges::any_of(shared.stuckRoots, [&](const auto& entry) {
        return isUnderRoot(root, entry.first);
    });
}

/// The workers left: shared.workers less the stuck ones.
std::size_t servingWorkers(const DiskCallsShared& shared) { return shared.workers.size() - shared.stuck; }

/// A call's MayAsk on `worker`: the path's root becomes the call's, unless it is stuck, or the call itself is.
bool mayAskDisk(DiskCallsShared& shared, DiskCallWorker& worker, std::string_view path) {
    std::string root = DiskCalls::rootOf(path);
    const std::scoped_lock lock{shared.mutex};
    if (worker.stuck || isStuckRoot(shared, root)) return false;
    worker.root = std::move(root);
    return true;
}

void diskWorkerLoop(const std::shared_ptr<DiskCallsShared>& shared, const std::shared_ptr<DiskCallWorker>& self) {
    std::unique_lock lock{shared->mutex};
    for (;;) {
        shared->wake.wait(lock, [&] { return shared->closing || !shared->queue.empty(); });
        if (shared->closing) break;
        DiskCallsShared::Job job = std::move(shared->queue.front());
        shared->queue.pop_front();
        --shared->idle;
        self->busy = true;
        self->since = DiskCallClock::now();
        self->root = std::move(job.root);
        self->failed = std::move(job.failed);
        const std::stop_token stop = shared->stop.get_token();
        shared->watch.notify_all();
        lock.unlock();

        const MayAsk mayAsk = [&shared, &self](std::string_view path) { return mayAskDisk(*shared, *self, path); };
        std::string thrown;
        try {
            job.work(stop, mayAsk);
        } catch (const std::exception& e) {
            thrown = e.what();
        } catch (...) {
            thrown = "an unknown error";
        }
        job = {}; // its captures go before the lock is taken again: a promise's last copy posts

        lock.lock();
        self->busy = false;
        DiskCalls::Failed failed = std::move(self->failed);
        self->failed = nullptr;
        const bool wasStuck = self->stuck;
        if (wasStuck) {
            // It came back: its drive is free, and its thread ends. The watchdog detached it and doesn't count it.
            --shared->stuck;
            if (const auto it = shared->stuckRoots.find(self->root); it != shared->stuckRoots.end() && --it->second == 0)
                shared->stuckRoots.erase(it);
            std::erase(shared->workers, self);
        } else {
            ++shared->idle;
        }
        lock.unlock();
        if (!thrown.empty()) {
            log::warn("file picker: a disk call failed: {}", thrown);
            if (failed) failed(std::move(thrown));
        }
        failed = nullptr;
        if (wasStuck) return;
        lock.lock();
    }
    --shared->live;
    shared->exited.notify_all();
}

/// Starts workers while calls wait for one, up to the options' threads, unless too many are stuck. With the shared
/// lock held (a new worker waits for it); throws std::system_error, with nothing changed, when no thread can be made.
void startDiskWorkers(const std::shared_ptr<DiskCallsShared>& shared) {
    while (shared->idle < shared->queue.size() && servingWorkers(*shared) < shared->options.threads &&
           shared->stuck < shared->options.stuckLimit) {
        auto worker = std::make_shared<DiskCallWorker>();
        shared->workers.reserve(shared->workers.size() + 1); // so the push_back below can't throw with a thread running
        worker->thread = std::thread{[shared, worker] { diskWorkerLoop(shared, worker); }};
        shared->workers.push_back(std::move(worker));
        ++shared->idle;
        ++shared->live;
    }
}

/// Fails the calls that run longer than the timeout and leaves their workers in them.
void diskWatchdogLoop(const std::shared_ptr<DiskCallsShared>& shared) {
    std::vector<std::pair<DiskCalls::Failed, std::string_view>> failing;
    std::deque<DiskCallsShared::Job> refused;
    std::unique_lock lock{shared->mutex};
    while (!shared->closing) {
        const DiskCallClock::time_point now = DiskCallClock::now();
        DiskCallClock::time_point next = DiskCallClock::time_point::max();
        for (const std::shared_ptr<DiskCallWorker>& worker : shared->workers) {
            if (!worker->busy || worker->stuck) continue;
            const DiskCallClock::time_point due = worker->since + shared->options.timeout;
            if (due > now) {
                next = std::min(next, due);
                continue;
            }
            worker->stuck = true;
            if (worker->thread.joinable()) worker->thread.detach();
            ++shared->stuck;
            --shared->live; // shutdown() doesn't wait for it
            if (!worker->root.empty()) ++shared->stuckRoots[worker->root];
            failing.emplace_back(std::move(worker->failed), driveNotAnswering);
            worker->failed = nullptr;
        }
        if (failing.empty()) {
            if (next == DiskCallClock::time_point::max())
                shared->watch.wait(lock);
            else
                shared->watch.wait_until(lock, next);
            continue;
        }
        if (shared->stuck >= shared->options.stuckLimit) {
            refused.swap(shared->queue); // nothing would take them: no more workers start
        } else {
            try {
                startDiskWorkers(shared); // for the calls that waited behind the stuck ones
            } catch (const std::system_error& e) {
                log::warn("file picker: no thread for its disk calls: {}", e.what());
                if (servingWorkers(*shared) == 0) refused.swap(shared->queue);
            }
        }
        lock.unlock();
        for (auto& [failed, message] : failing)
            if (failed) failed(std::string{message});
        failing.clear();
        for (DiskCallsShared::Job& job : refused)
            if (job.failed) job.failed(std::string{tooManyNotAnswering});
        refused.clear();
        lock.lock();
    }
    --shared->live;
    shared->exited.notify_all();
}

} // namespace

DiskCalls::DiskCalls() : DiskCalls{Options{}} {}

DiskCalls::DiskCalls(Options options) : m_options{options} {}

DiskCalls::~DiskCalls() { shutdown(DiskCallClock::now() + backgroundShutdownWait); }

std::shared_ptr<DiskCallsShared> DiskCalls::current() {
    const std::scoped_lock lock{m_mutex};
    if (!m_shared) m_shared = std::make_shared<DiskCallsShared>(m_options);
    return m_shared;
}

void DiskCalls::run(std::string_view path, Work work, Failed failed) {
    if (!work) return;
    const std::shared_ptr<DiskCallsShared> shared = current();
    std::string root = rootOf(path);
    std::unique_lock lock{shared->mutex};
    // A shutdown that took this set between the two locks: the call is dropped like those it dropped.
    if (shared->closing) return;
    std::string_view refusal;
    if (shared->stuck >= shared->options.stuckLimit)
        refusal = tooManyNotAnswering;
    else if (isStuckRoot(*shared, root))
        refusal = driveNotAnswering;
    if (!refusal.empty()) {
        lock.unlock();
        if (failed) failed(std::string{refusal});
        return;
    }
    shared->queue.push_back({.root = std::move(root), .work = std::move(work), .failed = std::move(failed)});
    try {
        startDiskWorkers(shared);
    } catch (const std::system_error& e) {
        if (servingWorkers(*shared) == 0) {
            // Nobody would run it. Failed and destroyed without the lock: its captures may post.
            DiskCallsShared::Job job = std::move(shared->queue.back());
            shared->queue.pop_back();
            lock.unlock();
            if (job.failed) job.failed(e.what());
            return;
        }
    }
    if (!shared->watchdog.joinable()) {
        try {
            shared->watchdog = std::thread{[shared] { diskWatchdogLoop(shared); }};
            ++shared->live;
        } catch (const std::system_error& e) {
            log::warn("file picker: no thread watches its disk calls (tried again at the next one): {}", e.what());
        }
    }
    shared->wake.notify_one();
}

void DiskCalls::shutdown(std::chrono::steady_clock::time_point deadline) {
    std::shared_ptr<DiskCallsShared> shared;
    {
        const std::scoped_lock lock{m_mutex};
        shared = std::exchange(m_shared, nullptr);
    }
    if (!shared) return;
    std::deque<DiskCallsShared::Job> dropped;
    std::vector<std::thread> threads;
    {
        const std::scoped_lock lock{shared->mutex};
        shared->closing = true;
        dropped.swap(shared->queue);
        for (const std::shared_ptr<DiskCallWorker>& worker : shared->workers)
            if (!worker->stuck && worker->thread.joinable()) threads.push_back(std::move(worker->thread));
        if (shared->watchdog.joinable()) threads.push_back(std::move(shared->watchdog));
    }
    shared->wake.notify_all();
    shared->watch.notify_all();
    shared->stop.request_stop(); // outside the lock: the works' stop callbacks run here
    dropped.clear();             // likewise: a capture's destructor may post
    bool ended = false;
    {
        std::unique_lock lock{shared->mutex};
        ended = shared->exited.wait_until(lock, deadline, [&] { return shared->live == 0; });
    }
    for (std::thread& thread : threads) {
        if (ended)
            thread.join();
        else
            thread.detach();
    }
}

void DiskCalls::restart(Options options) {
    shutdown(DiskCallClock::now() + backgroundShutdownWait);
    const std::scoped_lock lock{m_mutex};
    m_options = options;
}

std::size_t DiskCalls::stuckCount() const {
    std::shared_ptr<DiskCallsShared> shared;
    {
        const std::scoped_lock lock{m_mutex};
        shared = m_shared;
    }
    if (!shared) return 0;
    const std::scoped_lock lock{shared->mutex};
    return shared->stuck;
}

std::string DiskCalls::rootOf(std::string_view path) {
#if defined(_WIN32)
    std::string text{path};
    std::ranges::replace(text, '/', '\\');
    if (text.starts_with(R"(\\?\UNC\)"))
        text = R"(\\)" + text.substr(8);
    else if (text.starts_with(R"(\\?\)"))
        text.erase(0, 4);
    const auto lower = [](std::string s) {
        for (char& c : s)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return s;
    };
    if (text.starts_with(R"(\\)")) { // \\server\share
        const std::size_t server = text.find('\\', 2);
        if (server == std::string::npos) return lower(std::move(text));
        return lower(text.substr(0, text.find('\\', server + 1)));
    }
    const bool letter = !text.empty() && ((text[0] >= 'A' && text[0] <= 'Z') || (text[0] >= 'a' && text[0] <= 'z'));
    if (letter && text.size() >= 2 && text[1] == ':')
        return {static_cast<char>(text[0] >= 'a' ? text[0] - 'a' + 'A' : text[0]), ':'};
    return {};
#else
    return rootAmong(path, systemMountPoints());
#endif
}

std::string DiskCalls::rootAmong(std::string_view path, std::span<const std::string> mountPoints) {
#if defined(_WIN32)
    (void)mountPoints;
    return rootOf(path);
#else
    if (!path.starts_with('/')) return {};
    std::string text = std::filesystem::path{std::string{path}}.lexically_normal().native();
    while (text.size() > 1 && text.ends_with('/'))
        text.pop_back();
    std::string_view mount;
    for (const std::string& point : mountPoints)
        if (point.size() > 1 && point.size() > mount.size() && isUnderRoot(text, point)) mount = point;
    return mount.empty() ? text : std::string{mount};
#endif
}

} // namespace imlui::filedialogs
