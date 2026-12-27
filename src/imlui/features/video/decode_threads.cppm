// The decode threads of the players: started with one, and gone when they are done, which may be long after it. Closing
// never waits for a decoder that stalls on a connection: it is cancelled, and its thread goes to a list
// (closingThreads) that joins it when it says it is done.
export module imlui.features.video.decode_threads;

import std;

import imlui.diag.cache_registry;
import imlui.features.video.decoder;
import imlui.features.video.feeder;
import imlui.features.video.player_state;
import imlui.log;
import imlui.platform.leak_report;
import imlui.runtime.main_thread;

export namespace imlui::video {

/// Main thread only, as everything here. Starts the thread that feeds `shared` (runFeeder()), whose decoder was made
/// for `choice`.
void startDecodeThread(const std::shared_ptr<PlayerState>& shared, DecoderChoice choice);
/// The player is closed: tells its thread to end, and leaves it to the list.
void closeDecodeThread(const std::shared_ptr<PlayerState>& shared);
/// The threads of closed players that aren't done yet.
[[nodiscard]] std::size_t closingThreadCount();
/// The program ends: closes every player's decoder and waits for the threads, a second at most; one that hangs in a
/// call of the OS is left to the process's end.
void shutdownPlayers();

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

constexpr double closeWait = 1.0;

struct DecodeThread {
    std::thread thread;
    std::shared_ptr<PlayerState> shared;
};

/// Never deleted: a thread still in it at the program's end must not be destroyed joinable.
std::vector<DecodeThread>& closingThreads() {
    static auto* const list = platform::newUntilExit<std::vector<DecodeThread>>();
    return *list;
}

std::vector<DecodeThread>& runningThreads() {
    static auto* const list = platform::newUntilExit<std::vector<DecodeThread>>();
    return *list;
}

const bool closingRegistered =
    diag::registerCache("video.closing", diag::Bound::drained(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = closingThreads().size()}; });
const bool runningRegistered =
    diag::registerCache("video.threads", diag::Bound::ownedByElement(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = runningThreads().size()}; });

void joinFinished() {
    std::erase_if(closingThreads(), [](DecodeThread& closing) {
        if (!closing.shared->finished.load()) return false;
        closing.thread.join(); // it is returning
        return true;
    });
}

void decodeThread(const std::shared_ptr<PlayerState>& shared, DecoderChoice choice) {
    runFeeder(*shared, choice);
    std::unique_ptr<Decoder> decoder;
    std::unique_ptr<Decoder> opening;
    bool tell = false;
    {
        const std::scoped_lock lock{shared->mutex};
        decoder = std::move(shared->decoder);
        opening = std::move(shared->opening);
    }
    decoder.reset(); // on this thread, as it was opened
    opening.reset();
    {
        const std::scoped_lock lock{shared->mutex};
        tell = !shared->abandoned;
    }
    shared->finished = true;
    if (tell) post(&joinFinished);
}

} // namespace

void startDecodeThread(const std::shared_ptr<PlayerState>& shared, DecoderChoice choice) {
    runningThreads().push_back({.thread = std::thread{&decodeThread, shared, choice}, .shared = shared});
}

void closeDecodeThread(const std::shared_ptr<PlayerState>& shared) {
    tellThreadToEnd(*shared);
    const auto it = std::ranges::find(runningThreads(), shared, &DecodeThread::shared);
    if (it == runningThreads().end()) return;
    closingThreads().push_back({.thread = std::move(it->thread), .shared = shared});
    runningThreads().erase(it);
    joinFinished();
}

std::size_t closingThreadCount() { return closingThreads().size(); }

void shutdownPlayers() {
    while (!runningThreads().empty()) {
        const std::shared_ptr<PlayerState> shared = runningThreads().back().shared;
        closeDecodeThread(shared);
    }
    const double until = steadySeconds() + closeWait;
    joinFinished();
    while (!closingThreads().empty() && steadySeconds() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds{2});
        joinFinished();
    }
    for (DecodeThread& closing : closingThreads()) {
        {
            const std::scoped_lock lock{closing.shared->mutex};
            closing.shared->abandoned = true;
        }
        log::warn("video: '{}' doesn't let go of its decoder", closing.shared->source.name);
        closing.thread.detach();
    }
    closingThreads().clear();
}

} // namespace imlui::video
