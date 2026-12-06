// The app clock: one monotonic time in seconds behind ui.time() (native.time), the Lua timers, the Timer element,
// the snackbar and the frame requests. Unlike ImGui::GetTime(), which advances only when a frame starts, it is
// current outside a frame too (a function posted after an idle period, a script loading), so a time taken there
// isn't already in the past when the next frame comes.
//
// advanceClock() moves it forward at once, for the UI tests' watch mode (a long t:wait skips ahead instead of
// sleeping): from then on the clock reads that much later, the timers and frame requests due in the span come due, and
// the steady time goes on from there. Unused, it costs one addition of 0.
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

} // namespace imlui

module :private;

namespace imlui {

namespace {

std::function<double()> clockSource;
double advanced = 0.0; ///< advanceClock()'s sum

double steadyTime() {
    using namespace std::chrono;
    static const steady_clock::time_point start = steady_clock::now();
    return duration<double>(steady_clock::now() - start).count();
}

} // namespace

double clockTime() { return (clockSource ? clockSource() : steadyTime()) + advanced; }

void setClockSource(std::function<double()> source) { clockSource = std::move(source); }

void advanceClock(double seconds) {
    if (std::isfinite(seconds) && seconds > 0.0) advanced += seconds;
}

} // namespace imlui
