// The app clock: one monotonic time in seconds behind ui.time() (native.time), the Lua timers, the Timer element,
// the snackbar and the frame requests. Unlike ImGui::GetTime(), which advances only when a frame starts, it is
// current outside a frame too (a function posted after an idle period, a script loading), so a time taken there
// isn't already in the past when the next frame comes.
//
// advanceClock() moves it forward at once, for the UI tests' watch mode (a long t:wait skips ahead instead of
// sleeping): from then on the clock reads that much later, the timers and frame requests due in the span come due, and
// the steady time goes on from there. Unused, it costs one addition of 0.
//
// A DeviceWait is a wait for what a device or another thread brings, which the clock alone can't time: a test's
// simulated clock runs through ten seconds before that thread has run at all.
// Main thread only.
export module imlui.runtime.clock;

import std;

export namespace imlui {

/// Seconds on the app clock: monotonic, counted from its first use (a steady clock unless a source is set).
[[nodiscard]] double clockTime();

/// Replaces the clock's source (tests: a simulated time the harness advances); an empty function restores the steady
/// clock. The source must never go back.
void setClockSource(std::function<double()> source);

/// Moves the app clock `seconds` forward, at once and for good (the clock never goes back): clockTime() reads that
/// much later from now on, whatever the source. Nothing runs here: the timers now due run at the next
/// runDueMainTimers() and ui.__tick, as after an idle stretch. `seconds` <= 0 or not finite: nothing.
/// For the UI tests' watch mode (imlui.testing.watch_session), which skips a long t:wait so.
void advanceClock(double seconds);

/// How long a device or another thread has to bring something. The time is over once it has passed on the app clock and
/// in real time. In an app the two are one; a test's clock runs faster (imlui.testing.headless_frame), and a thread
/// needs its real time there as well. What is only shown for a while, or animates, goes by clockTime() alone.
class DeviceWait {
public:
    /// One that is over.
    DeviceWait() = default;
    /// `seconds` from now on.
    explicit DeviceWait(double seconds);

    [[nodiscard]] bool over() const { return left() <= 0; }
    /// Seconds until it is over, for requestFrameAfter(); 0 when it is.
    [[nodiscard]] double left() const;

private:
    double m_appUntil = 0;  ///< clockTime()
    double m_realUntil = 0; ///< real time
};

/// Has `seconds` of real time pass at once for every DeviceWait; the app clock stays where it is. For tests of what
/// happens when nothing comes. `seconds` <= 0 or not finite: nothing.
void advanceRealTime(double seconds);

} // namespace imlui

module :private;

namespace imlui {

namespace {

std::function<double()> clockSource;
double advanced = 0.0;     ///< advanceClock()'s sum
double realAdvanced = 0.0; ///< advanceRealTime()'s

double steadyTime() {
    using namespace std::chrono;
    static const steady_clock::time_point start = steady_clock::now();
    return duration<double>(steady_clock::now() - start).count();
}

double realTime() { return steadyTime() + realAdvanced; }

} // namespace

double clockTime() { return (clockSource ? clockSource() : steadyTime()) + advanced; }

void setClockSource(std::function<double()> source) { clockSource = std::move(source); }

void advanceClock(double seconds) {
    if (std::isfinite(seconds) && seconds > 0.0) advanced += seconds;
}

DeviceWait::DeviceWait(double seconds) : m_appUntil{clockTime() + seconds}, m_realUntil{realTime() + seconds} {}

double DeviceWait::left() const { return std::max({0.0, m_appUntil - clockTime(), m_realUntil - realTime()}); }

void advanceRealTime(double seconds) {
    if (std::isfinite(seconds) && seconds > 0.0) realAdvanced += seconds;
}

} // namespace imlui
