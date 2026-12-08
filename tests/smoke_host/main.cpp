// imlui_smoke_host: the test app host. Built only with the tests (tests/CMakeLists.txt), never shipped.
//
// It's the smallest real app: the smoke app (tests/data/smoke_app, embedded as module imlui.embedded.smoke_app from
// its resources.lua) and one registered C++ type, so the smoke CTests run an executable that carries everything it
// needs. Module-only translation unit (no #include).
//
// For smoke.modes (tests/smoke_modes.cmake), which runs it from the source folders, the embedded copy and a .pak and
// compares the runs:
//  * after the run it prints `summary:` lines: every file under app:/ with its size and hash, the folders list()
//    shows, and where the layout probe (`Probe`, the last element of the app's column) was rendered;
//  * IMLUI_SMOKE_NO_EMBEDDED_APP=1 (a test-only switch of this host, not of the library) leaves the embedded app out,
//    so app:/ comes only from the archives next to the executable.
//
// IMLUI_SMOKE_DEVICE_LOSS=removed (test-only; smoke.device_removed) removes the Direct3D 12 device under the app after
// a few frames, as a driver update does. The smoke app (main.lua) has the other losses, which imlui simulates.
//
// IMLUI_SMOKE_RUNS=<n> (another test-only switch; smoke.rerun) calls Engine::run() n times on the same Engine, as a
// host that reopens its window would: each run must render the app again, and the host fails when one doesn't.
//
// IMLUI_SMOKE_TIMER_QUIT=1 (smoke.timer_quit): the host quits from a C++ main timer while the app idles.
import std;
import imgui;
import imlui;
import imlui.embedded.smoke_app;
import smoke.device_removal;

namespace {

/// Where the probe was last rendered: the cursor in its window, in dp, and the draw commands of that window so far
/// (texts, the icon, the image). Both follow from the fonts, texts and image the app got from its resources.
struct ProbeReading {
    float x = 0.0f;
    float y = 0.0f;
    int drawCommands = 0;
    int renders = 0;
};
ProbeReading probeReading;
bool removeDevice = false; ///< IMLUI_SMOKE_DEVICE_LOSS=removed

class LayoutProbe final : public imlui::Element {
public:
    static void declare(imlui::TypeBuilder<LayoutProbe>&) {}

    void render(imlui::Frame& frame) override {
        const ImVec2 cursor = ImGui::GetCursorPos();
        const float dp = frame.dp(1.0f);
        probeReading = {cursor.x / dp, cursor.y / dp, ImGui::GetWindowDrawList()->CmdBuffer.Size,
                        probeReading.renders + 1};
        ImGui::Dummy({frame.dp(10), frame.dp(10)});
        if (probeReading.renders == 10 && removeDevice)
            imlui::post([] {
                std::cout << std::format("smoke: removed {} Direct3D 12 devices\n", smoke::removeDirect3D12Devices())
                          << std::flush;
            });
    }
};

/// The value of environment variable `name`, "" when unset.
std::string environment(const char* name) {
    // MSVC's CRT deprecates getenv in favor of _dupenv_s; read once at startup, so the plain call is fine.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* value = std::getenv(name);
#pragma clang diagnostic pop
    return value ? std::string{value} : std::string{};
}

/// 64-bit FNV-1a: enough to tell two copies of a file apart.
std::uint64_t hash(std::span<const std::byte> bytes) {
    std::uint64_t h = 14695981039346656037ull;
    for (const std::byte b : bytes) {
        h ^= static_cast<std::uint64_t>(b);
        h *= 1099511628211ull;
    }
    return h;
}

/// What the run saw of app:/, independent of where it came from (no origins, no times).
void printSummary(const imlui::Resources& res) {
    std::vector<std::string> folders{"app:/"};
    for (std::size_t i = 0; i < folders.size(); ++i) {
        std::string line = "summary: list " + folders[i] + " ->";
        for (const std::string& entry : res.list(folders[i])) {
            line += " " + entry;
            if (entry.ends_with('/')) folders.push_back(folders[i] + entry);
        }
        std::cout << line << '\n';
    }
    for (const std::string& name : res.listRecursive("app:/")) {
        const auto data = res.read(name);
        if (!data) {
            std::cout << std::format("summary: file {} listed but unreadable\n", name);
            continue;
        }
        std::cout << std::format("summary: file {} {} {:016x}\n", name, data->size(), hash(data->bytes()));
    }
    std::cout << std::format("summary: probe at {:.1f},{:.1f} dp after {} draw commands, rendered: {}\n",
                             probeReading.x, probeReading.y, probeReading.drawCommands, probeReading.renders > 0)
              << std::flush;
}

} // namespace

int main(int argc, char** argv) {
    std::vector<imlui::ResourcePackage> app;
    if (environment("IMLUI_SMOKE_NO_EMBEDDED_APP") != "1") app = imlui::embedded::smoke_app::packages();
    imlui::EngineConfig config = imlui::defaultConfig(argc, argv, std::move(app));
    const bool timerQuit = environment("IMLUI_SMOKE_TIMER_QUIT") == "1";
    if (timerQuit) config.hotReload = false; // its file checks would wake the loop
    imlui::Engine engine{std::move(config)};
    engine.registerType<LayoutProbe>("Probe");
    // IMLUI_SMOKE_SETUP_WORK=1 (test-only; lua_definitions.imlui_smoke_host): work started while the host sets up, as
    // a singleton's first scan is: a background task that holds memory until it is stopped (or 10 s passed) and then
    // posts, and a post. run() must end both, so the exit leak report sees neither, --lua-defs runs included. And a
    // post that holds a promise, as the result of a finished runAsync/runAsyncThen does: dropping it unrun drops the
    // promise, which posts its future's cancel from the destructor; that post must be dropped too (it holds the
    // future's state, and with it the state's handlers).
    if (environment("IMLUI_SMOKE_SETUP_WORK") == "1") {
        auto [promise, future] = imlui::makePromise<int>();
        future.onSettled([held = std::make_shared<std::string>(256, 'h')](const imlui::Future<int>&) {});
        imlui::post([promise] {});
        imlui::runInBackground([held = std::make_shared<std::string>(256, 'w')](std::stop_token stop) {
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            while (!stop.stop_requested() && std::chrono::steady_clock::now() < until)
                std::this_thread::sleep_for(std::chrono::milliseconds{5});
            imlui::post([held] {});
        });
        imlui::post([held = std::make_shared<std::string>(256, 'p')] {});
    }
    removeDevice = environment("IMLUI_SMOKE_DEVICE_LOSS") == "removed";
    const std::string runsVar = environment("IMLUI_SMOKE_RUNS");
    const int runs = std::max(1, std::atoi(runsVar.c_str()));
    int result = 0;
    std::chrono::steady_clock::time_point quitAt;
    const std::function<void()> quit = [&engine, &quitAt] {
        quitAt = std::chrono::steady_clock::now();
        engine.requestQuit();
    };
    for (int run = 1; run <= runs && result == 0; ++run) {
        const int before = probeReading.renders;
        // An iteration runs the due timers twice, before and after it waits. requestQuit() from the first time, with
        // nothing left to wake the loop, must end it. Which of the two a timer runs in depends on how exactly the wait
        // ended, so the odd runs quit from the timer and the even ones from another it adds, which runs in the other.
        if (timerQuit)
            imlui::addMainTimer(1.5, [&quit, run] {
                if (run % 2 == 1)
                    quit();
                else
                    imlui::addMainTimer(0.0, quit);
            });
        result = engine.run();
        // Not only at some later event of the OS.
        if (timerQuit && std::chrono::steady_clock::now() - quitAt > std::chrono::seconds{3}) {
            std::cout << std::format("smoke: run {} of {} went on after requestQuit()\n", run, runs);
            result = 1;
        }
        // Only when asked: a run that writes the Lua definitions (--lua-defs) renders nothing.
        if (!runsVar.empty() && result == 0 && probeReading.renders == before) {
            std::cout << std::format("smoke: run {} of {} rendered nothing\n", run, runs);
            result = 1;
        }
    }
    printSummary(engine.resources());
    return result;
}
