// Frame requests for on-demand rendering.
//
// The engine only renders when something asks for a frame: input (a short
// settle period: requestInputFrames), animations that are still moving, timers
// that come due, or code that calls requestFrame(). All times are on the app
// clock (imlui.runtime.clock); callers pass relative delays in seconds.
// Main thread only.
export module imlui.runtime.frame_request;

import std;

import imlui.diag.cache_registry;
import imlui.runtime.clock;

export namespace imlui {

/// Asks for a frame as soon as possible.
void requestFrame();

/// Asks for a frame `seconds` from now (<= 0 means as soon as possible). NaN and +infinity are ignored.
void requestFrameAfter(double seconds);

/// Asks for frames continuously for the next `seconds` (the settle period after input). NaN and infinities are
/// ignored.
void requestFramesFor(double seconds);

/// Asks for the next `count` frames, one after another, however long they take (the settle frames after pointer
/// motion). A count below 1 asks for nothing.
void requestFrames(int count);

/// What came from the user or the OS, for the frames it asks for (requestInputFrames).
enum class InputKind {
    Hover, ///< only pointer motion, with no button held
    Other, ///< anything else: a press or release, a key, text, the wheel, a finger or pen, a drop, a window change
};

/// Frames continuously this long after input other than hover: what it starts may need a few frames that nothing asks
/// for (ImGui takes a key's release a frame later; a popup opens measured hidden, then shown; the web keyboard mirror
/// waits a few frames for ImGui to show a change; a handler's state write asks for no frame of its own).
inline constexpr double inputSettleSeconds = 0.3;
/// Frames in a row after pointer motion: the one at the new position, the next (ImGui's MouseDelta back to zero, on
/// which hover-to-open menus decide, and the hover of an item that allows overlap, which takes the frame before's),
/// and two for a menu that opens on hover to appear (measured hidden, then shown at its size). What the hover changes
/// further asks for frames itself: state layers and transitions while they move, `hovered` writes, tooltips.
inline constexpr int hoverSettleFrames = 4;
/// And one frame this long after pointer motion: ImGui shows some hover feedback only once an item has been hovered
/// 0.04 s (a window's resize border, a docking splitter, a dock gap's handle), which the four frames may all come
/// before at a high refresh rate. The first frame may start up to a frame interval after the motion, so the frame at
/// this time has the item hovered for this less one interval at least: over 0.04 s above 50 Hz (slower, the four
/// frames alone span over 0.04 s).
inline constexpr double hoverFeedbackSeconds = 0.06;

/// Asks for the frames input needs to be shown and settle: after InputKind::Other frames continuously for
/// inputSettleSeconds; after InputKind::Hover hoverSettleFrames frames in a row and one at hoverFeedbackSeconds.
void requestInputFrames(InputKind kind);

/// Seconds until a frame is due: 0 when one is due now, +infinity when nothing is pending. Never sooner than the
/// minimum frame interval after the last frame began (setMinFrameInterval).
[[nodiscard]] double secondsUntilFrame();

/// Whether a frame is asked for as soon as possible (requestFrame(), requestFrames(), or the settle period after
/// input), whatever the minimum frame interval: a requester that needs only "a next frame" needn't ask again.
[[nodiscard]] bool frameRequested();

/// The shortest time between the starts of two frames (0, the default: no limit). With vsync on, presenting a frame
/// waits for the display, which paces an animation that asks for a frame every frame; with vsync off nothing does, so
/// the engine sets this instead. NaN, infinite and negative values are 0.
void setMinFrameInterval(double seconds);

/// The frame rate the loop keeps to with vsync off, when nothing else paces it: the display's refresh rate
/// `refreshHz` (platform::Window::refreshRate()), or fallbackFrameRate when it isn't known or isn't plausible (outside
/// 24..1000 Hz).
inline constexpr double fallbackFrameRate = 240.0;
[[nodiscard]] double unsyncedFrameRate(int refreshHz);

/// Called by the engine at the start of a frame: drops the requests that this frame serves.
/// Requests made while the frame renders stay pending for the next one.
void beginFrameRequests();

/// Drops all pending requests and forgets the last frame's start (tests, shutdown). The minimum interval stays.
void clearFrameRequests();

/// Called when a frame is requested while the engine's loop is asleep (waiting for
/// events), so the host can wake it, e.g. with platform::Window::postEmptyEvent() (an SDL user event). Empty to
/// disable.
void setFrameWakeHandler(std::function<void()> handler);

/// Set by the engine: true while its loop runs, false while it waits for events.
/// Requests made while awake need no wake-up, the loop sees them before it waits.
void setLoopAwake(bool awake);

} // namespace imlui

module :private;

namespace imlui {

namespace {

constexpr double infinity = std::numeric_limits<double>::infinity();
/// Requests closer than this are merged, so a requester that re-asks every frame doesn't pile up entries.
constexpr double mergeWindow = 0.004;
constexpr std::size_t maxPending = 64;

bool frameNow = false;
double minFrameInterval = 0.0;
double lastFrameStart = -infinity; ///< when beginFrameRequests() last ran
double continuousUntil = -infinity;
int requestedFramesLeft = 0; ///< requestFrames(): the frames still asked for, one after another
/// requestInputFrames(Hover)'s later frame: one slot, moved on by each motion (a queue entry each would leave a frame
/// every few ms after a fast mouse stops).
double hoverFeedbackDue = infinity;
std::vector<double> pending; // absolute due times, sorted ascending
std::function<void()> wakeHandler;
bool loopAwake = true;

double clockNow() { return clockTime(); }

void wake() {
    if (!loopAwake && wakeHandler) wakeHandler();
}

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool frameRequestsRegistered =
    diag::registerCache("frame.requests", diag::Bound::cap(maxPending),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = pending.size()}; });

} // namespace

void requestFrame() {
    if (frameNow) return;
    frameNow = true;
    wake();
}

void requestFrameAfter(double seconds) {
    if (std::isnan(seconds) || seconds == infinity) return;
    if (seconds <= 0) {
        requestFrame();
        return;
    }
    const double due = clockNow() + seconds;
    // Covered only by a frame at `due` or up to mergeWindow after it. Not by an earlier one: that frame would come
    // before the requester is due (a Timer finds it isn't, asks again, and fires a frame late).
    const auto at = std::lower_bound(pending.begin(), pending.end(), due) - pending.begin();
    const auto index = static_cast<std::size_t>(at);
    if (index < pending.size() && pending[index] <= due + mergeWindow) return; // already covered
    if (pending.size() >= maxPending) {
        // Keep the earliest ones; a requester that wants a later frame re-asks once those are served.
        if (index == pending.size()) return;
        pending.pop_back(); // invalidates iterators: insert by index
    }
    const bool earliest = index == 0;
    pending.insert(pending.begin() + at, due);
    if (earliest && !frameNow) wake();
}

void requestFramesFor(double seconds) {
    if (!std::isfinite(seconds)) return;
    const double until = clockNow() + seconds;
    if (until <= continuousUntil) return;
    const bool wasIdle = clockNow() >= continuousUntil;
    continuousUntil = until;
    if (wasIdle && !frameNow && requestedFramesLeft == 0) wake();
}

void requestFrames(int count) {
    if (count <= requestedFramesLeft) return;
    const bool wasIdle = !frameNow && requestedFramesLeft == 0 && clockNow() >= continuousUntil;
    requestedFramesLeft = count;
    if (wasIdle) wake();
}

void requestInputFrames(InputKind kind) {
    if (kind == InputKind::Other) {
        requestFramesFor(inputSettleSeconds);
        return;
    }
    requestFrames(hoverSettleFrames);
    hoverFeedbackDue = clockNow() + hoverFeedbackSeconds; // after the frames above: they wake the loop if it sleeps
}

double secondsUntilFrame() {
    const double now = clockNow();
    double due = infinity;
    if (frameNow || requestedFramesLeft > 0 || now < continuousUntil)
        due = 0.0;
    else {
        if (!pending.empty()) due = std::max(0.0, pending.front() - now);
        due = std::min(due, std::max(0.0, hoverFeedbackDue - now));
    }
    if (due == infinity) return due;
    return std::max(due, lastFrameStart + minFrameInterval - now);
}

bool frameRequested() { return frameNow || requestedFramesLeft > 0 || clockNow() < continuousUntil; }

void setMinFrameInterval(double seconds) { minFrameInterval = std::isfinite(seconds) && seconds > 0.0 ? seconds : 0.0; }

double unsyncedFrameRate(int refreshHz) {
    return refreshHz >= 24 && refreshHz <= 1000 ? static_cast<double>(refreshHz) : fallbackFrameRate;
}

void beginFrameRequests() {
    frameNow = false;
    const double now = clockNow();
    lastFrameStart = now;
    if (requestedFramesLeft > 0) --requestedFramesLeft;
    if (hoverFeedbackDue <= now) hoverFeedbackDue = infinity;
    pending.erase(pending.begin(), std::upper_bound(pending.begin(), pending.end(), now));
}

void clearFrameRequests() {
    frameNow = false;
    lastFrameStart = -infinity;
    continuousUntil = -infinity;
    requestedFramesLeft = 0;
    hoverFeedbackDue = infinity;
    pending.clear();
}

void setFrameWakeHandler(std::function<void()> handler) { wakeHandler = std::move(handler); }

void setLoopAwake(bool awake) { loopAwake = awake; }

} // namespace imlui
