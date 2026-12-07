// Sleeping until the display's next vertical blank after a frame was swapped with vsync on, so the graphics driver has
// nothing left to wait for. NVIDIA's OpenGL driver on Windows swaps on a thread of its own: SDL_GL_SwapWindow returns
// at once, and the next GL call that needs an answer (ImGui's renderer begins each frame with some) waits for that
// thread in a loop of SwitchToThread, so an animating app used a whole core to wait. The swap interval stays 1: the
// driver still decides when the frame is shown (no tearing, and the pace it always had whenever nothing is waited for
// here).
//
// Windows only (D3DKMTWaitForVerticalBlankEvent, the call IDXGIOutput::WaitForVBlank makes, for the monitor the window
// is on); elsewhere wait() does nothing. DwmFlush won't do: it follows the fastest monitor, not the window's.
module;

#include <SDL3/SDL.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winternl.h> // NTSTATUS, for d3dkmthk.h
#include <d3dkmthk.h>
#endif

export module imlui.platform.vertical_blank;

import std;

import imlui.log;

export namespace imlui::platform {

/// Main thread only. The first wait starts a thread that does the waiting: the call has no time limit of its own, and a
/// display that sleeps or varies its refresh rate may take long to blank, which must not hold the app.
class VerticalBlank {
public:
    VerticalBlank();
    ~VerticalBlank();
    VerticalBlank(const VerticalBlank&) = delete;
    VerticalBlank& operator=(const VerticalBlank&) = delete;

    /// Right after `window`'s swap, with a swap interval of 1: sleeps until the monitor the window is on blanks, at
    /// most for longestWait(). Returns at once when it can't (no such monitor or driver call: tried again after a
    /// second). `blockedSeconds`: how long the frame's first GL call waited for the driver to finish the swap before
    /// it.
    void wait(SDL_Window* window, double blockedSeconds);

    /// How a wait ended.
    enum class Ended {
        Blank,    ///< the display blanked
        TimedOut, ///< it didn't in time
        Skipped,  ///< there was none: the frame took its time anyway, or the display can't be waited for
    };
    /// How long to wait at most, in seconds (0: don't), for a display of `refreshHz` after a frame that took
    /// `frameSeconds` from the end of the last wait() to the end of its swap, without the time its first GL call was
    /// blocked (the driver's wait for the display, which this one replaces); `last` is how that wait ended.
    /// - A frame that took about a refresh isn't waited for: the blank it was made for is here or over, and the next
    /// one
    ///   is a whole refresh away (an app that needs 1.1 refreshes a frame would show every second one only). The same
    ///   holds for a driver that waits inside the swap, and for a single frame after a pause. After such a frame, only
    ///   one clearly shorter is waited for: frames around the limit go on as the driver paces them.
    /// - The display blanks within a refresh; a tenth more is for late wake-ups. Once it didn't, the frames go on a
    ///   refresh apart.
    /// - A refresh rate that isn't known or isn't plausible (outside 24..1000 Hz): 0.
    [[nodiscard]] static constexpr double longestWait(double frameSeconds, int refreshHz, Ended last) {
        if (refreshHz < 24 || refreshHz > 1000) return 0.0;
        const double refresh = 1.0 / refreshHz;
        const double limit = (last == Ended::Skipped ? 0.85 : 0.95) * refresh;
        if (!(frameSeconds >= 0.0 && frameSeconds < limit)) return 0.0;
        return last == Ended::TimedOut ? refresh - frameSeconds : 1.1 * refresh;
    }

private:
    struct State; ///< Windows' (else empty)
    std::unique_ptr<State> m_state;
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

#if defined(_WIN32)

namespace {

using Ended = VerticalBlank::Ended;
using Clock = std::chrono::steady_clock;

/// The thread's side, shared with it.
struct Waiter {
    HANDLE request = CreateEventW(nullptr, FALSE, FALSE, nullptr); ///< wait for `monitor` once (or `stop`)
    HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);    ///< it blanked, or it failed (`failure`)
    /// The time limit of a wait. Without the high resolution (before Windows 10 1803) it may be late by a tick (16 ms).
    HANDLE timer = createTimer();
    // Written before the event that hands them over is set.
    HMONITOR monitor = nullptr;
    bool stop = false;
    NTSTATUS failure = 0; ///< the NTSTATUS of a failed call, or 0

    Waiter() = default;
    ~Waiter() {
        for (const HANDLE handle : {request, done, timer})
            if (handle) CloseHandle(handle);
    }
    Waiter(const Waiter&) = delete;
    Waiter& operator=(const Waiter&) = delete;

    [[nodiscard]] bool valid() const { return request && done && timer; }
    void run();

private:
    static HANDLE createTimer() {
        constexpr DWORD highResolution = 0x00000002; // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
        constexpr DWORD access = SYNCHRONIZE | TIMER_MODIFY_STATE;
        HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, highResolution, access);
        return timer ? timer : CreateWaitableTimerExW(nullptr, nullptr, 0, access);
    }
};

/// The display adapter output a monitor hangs on.
class MonitorOutput {
public:
    MonitorOutput() = default;
    ~MonitorOutput() { close(); }
    MonitorOutput(const MonitorOutput&) = delete;
    MonitorOutput& operator=(const MonitorOutput&) = delete;

    /// Waits for the next blank of `monitor`. Returns the NTSTATUS (0: it blanked).
    NTSTATUS waitForBlank(HMONITOR monitor) {
        if (monitor != m_monitor) close();
        if (!m_adapter) {
            MONITORINFOEXW info{};
            info.cbSize = sizeof info;
            constexpr auto noMonitor = static_cast<NTSTATUS>(0xC000000DL); // STATUS_INVALID_PARAMETER
            if (!GetMonitorInfoW(monitor, &info)) return noMonitor;
            D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open{};
            std::ranges::copy(info.szDevice, open.DeviceName);
            if (const NTSTATUS status = D3DKMTOpenAdapterFromGdiDisplayName(&open); status != 0) return status;
            m_monitor = monitor;
            m_adapter = open.hAdapter;
            m_source = open.VidPnSourceId;
        }
        const D3DKMT_WAITFORVERTICALBLANKEVENT event{.hAdapter = m_adapter, .hDevice = 0, .VidPnSourceId = m_source};
        const NTSTATUS status = D3DKMTWaitForVerticalBlankEvent(&event);
        if (status != 0) close(); // the driver restarted, or the monitor is another output's now: opened again
        return status;
    }

private:
    void close() {
        const D3DKMT_CLOSEADAPTER adapter{m_adapter};
        if (m_adapter) static_cast<void>(D3DKMTCloseAdapter(&adapter));
        m_adapter = 0;
        m_monitor = nullptr;
    }

    HMONITOR m_monitor = nullptr;
    D3DKMT_HANDLE m_adapter = 0;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID m_source = 0;
};

void Waiter::run() {
    // It runs for microseconds a refresh, and whatever delays it delays the frame.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    MonitorOutput output;
    while (WaitForSingleObject(request, INFINITE) == WAIT_OBJECT_0 && !stop) {
        failure = output.waitForBlank(monitor);
        SetEvent(done);
    }
}

/// The refresh rate of `monitor` in Hz; 0 when it isn't known. A few microseconds: asked for every frame, so a new
/// display mode needs no event.
int refreshRate(HMONITOR monitor) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    if (!GetMonitorInfoW(monitor, &info) || !EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode))
        return 0;
    return static_cast<int>(mode.dmDisplayFrequency);
}

} // namespace

struct VerticalBlank::State {
    std::shared_ptr<Waiter> waiter; ///< null until the first wait; also the thread's
    std::thread thread;
    bool pending = false;        ///< the thread is waiting for a blank, or one came after the last wait timed out
    Ended last = Ended::Skipped; ///< how the last wait() ended
    Clock::time_point lastEnd;   ///< and when it returned
    Clock::time_point retryTime; ///< after a failure: no wait before
    bool failureLogged = false;

    State() = default;
    ~State();
    State(const State&) = delete;
    State& operator=(const State&) = delete;

    /// Waits up to `seconds` for `monitor` to blank.
    Ended waitFor(HMONITOR monitor, double seconds);
};

VerticalBlank::State::~State() {
    if (!thread.joinable()) return;
    // A thread that waits for a blank looks at the next request once it's there.
    if (pending && WaitForSingleObject(waiter->done, 1000) != WAIT_OBJECT_0) {
        thread.detach(); // a display that never blanks: the thread ends with the process (it shares the Waiter)
        return;
    }
    waiter->stop = true;
    SetEvent(waiter->request);
    thread.join();
}

Ended VerticalBlank::State::waitFor(HMONITOR monitor, double seconds) {
    if (!waiter) {
        auto shared = std::make_shared<Waiter>();
        if (!shared->valid()) return Ended::Skipped;
        thread = std::thread{[shared] { shared->run(); }};
        waiter = std::move(shared);
    }
    // After a timeout: a blank that came since then is over; if none did, the thread still waits for the next one.
    if (pending && WaitForSingleObject(waiter->done, 0) == WAIT_OBJECT_0) pending = false;
    if (!pending) {
        waiter->monitor = monitor;
        SetEvent(waiter->request);
        pending = true;
    }
    LARGE_INTEGER due{};
    due.QuadPart = -static_cast<LONGLONG>(seconds * 1e7); // relative, in 100 ns
    if (!SetWaitableTimer(waiter->timer, &due, 0, nullptr, nullptr, FALSE)) return Ended::Skipped;
    const std::array handles{waiter->done, waiter->timer};
    if (WaitForMultipleObjects(2, handles.data(), FALSE, INFINITE) != WAIT_OBJECT_0) return Ended::TimedOut;
    pending = false;
    if (waiter->failure == 0) return Ended::Blank;
    if (!std::exchange(failureLogged, true))
        log::info("the display's vertical blank can't be waited for (0x{:08X}): the driver paces the frames",
                  static_cast<std::uint32_t>(waiter->failure));
    return Ended::Skipped;
}

void VerticalBlank::wait(SDL_Window* window, double blockedSeconds) {
    State& state = *m_state;
    const auto secondsSince = [](Clock::time_point time) {
        return std::chrono::duration<double>(Clock::now() - time).count();
    };
    const double frame = std::max(0.0, secondsSince(state.lastEnd) - blockedSeconds);
    Ended ended = Ended::Skipped;
    auto* hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    HMONITOR monitor = hwnd ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) : nullptr;
    const int hz = monitor && Clock::now() >= state.retryTime ? refreshRate(monitor) : 0;
    if (const double longest = longestWait(frame, hz, state.last); longest > 0.0) {
        ended = state.waitFor(monitor, longest);
        if (ended == Ended::Skipped) state.retryTime = Clock::now() + std::chrono::seconds{1};
        // Less than half a refresh from one blank to the next: the call returned without one (some drivers do while the
        // display sleeps). The rest of the refresh is slept, or the app would draw as fast as it can.
        const double rest = 1.0 / hz - secondsSince(state.lastEnd);
        if (ended == Ended::Blank && state.last == Ended::Blank && rest > 0.5 / hz)
            std::this_thread::sleep_for(std::chrono::duration<double>(rest));
    }
    state.last = ended;
    state.lastEnd = Clock::now();
}

#else

struct VerticalBlank::State {};

void VerticalBlank::wait(SDL_Window*, double) {}

#endif

VerticalBlank::VerticalBlank() : m_state{std::make_unique<State>()} {}
VerticalBlank::~VerticalBlank() = default;

} // namespace imlui::platform
