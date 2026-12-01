// Module wrapper around the debug CRT's heap tracking (crtdbg.h): which heap blocks are still live, and the leak report
// at process exit. CRT debug headers only in this file.
//
// Works in debug builds on Windows (the debug CRT, `/MDd`: the `clang-debug` preset), where every heap block carries a
// header the CRT links into a list. Elsewhere every function here is a no-op: leaksSince() finds nothing and
// enableExitLeakReport() returns false. On Linux, LeakSanitizer (part of AddressSanitizer, the `clang-asan` preset)
// reports leaks at exit instead.
//
// The exit report. When the executable starts, before any of its static objects is constructed, this module takes a
// checkpoint of the heap and registers a function with std::atexit. Functions registered with atexit and the
// destructors of static objects run in the reverse order of registration, so that function runs after every static
// object is destroyed, those constructed on first use included. What it then finds live, allocated after the
// checkpoint, nothing owns any more: a leak. A static object built at startup that grows later (a global vector) has
// given its memory back by then too. What a process means to keep until the end without freeing it (a singleton code
// may still use during static destruction) is made by newUntilExit(): allocated under a LeakIgnoreScope, and emptied
// just before the report looks.
module;

#if defined(_WIN32) && defined(_DEBUG)
#define IMLUI_LEAK_REPORT_SUPPORTED 1
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h> // GetEnvironmentVariableA, OutputDebugStringA
#include <crtdbg.h>
#include <stdio.h>  // fflush, fputs, stderr (import std exports no stderr)
#include <stdlib.h> // _exit
#endif

export module imlui.platform.leak_report;

import std;

export namespace imlui::platform {

/// A point in the heap's history: what was allocated after it is what leaksSince() looks at.
struct HeapCheckpoint {
    const void* newest = nullptr; ///< a block of its own, newest when it was taken (the CRT's handle of it)
    bool valid = false;           ///< false where leak reports aren't supported
};

/// A heap block leaksSince() found live.
struct LeakedBlock {
    long request = 0;      ///< the CRT's allocation number: `IMLUI_LEAK_BREAK=<n>` stops the debugger at it
    std::size_t bytes = 0; ///< its size
    std::string data;      ///< its first 16 bytes as the CRT prints them (`<text> 41 42 ...`): a string shows
};

/// What leaksSince() found: every block counted, the first `maxBlocks` kept.
struct LeakReport {
    std::size_t blocks = 0;
    std::size_t bytes = 0;
    std::vector<LeakedBlock> sample; ///< the newest first
};

/// Whether this build tracks heap blocks: a debug build on Windows (the debug CRT).
[[nodiscard]] bool leakReportsSupported();

/// The heap as it is now. Allocates a 1-byte block the CRT counts as its own (never reported), kept until the process
/// ends: the mark the CRT's walk stops at, which no other code can free.
[[nodiscard]] HeapCheckpoint heapCheckpoint();

/// The heap blocks allocated after `since` that are still live, but those allocated under a LeakIgnoreScope; nothing
/// where leak reports aren't supported. Blocks other threads allocate meanwhile count too. Keeps at most 64 in the
/// sample. Not for concurrent use (one dump at a time).
[[nodiscard]] LeakReport leaksSince(const HeapCheckpoint& since, std::size_t maxBlocks = 20);

/// `report` as text: a summary line `[leak report] <who>: <n> blocks (<bytes> bytes) ...`, then a line per sampled
/// block. "" when the report is empty.
[[nodiscard]] std::string formatLeakReport(const LeakReport& report, std::string_view who);

/// What the exit report does.
struct ExitLeakReportOptions {
    std::string who = "imlui"; ///< names the process in the report (at most 63 bytes kept)
    /// When the report isn't empty, the process exits with this code instead of its own (after printing it); 0 keeps
    /// the process's exit code. The test executable sets it, so ctest fails a test that leaks.
    int failExitCode = 0;
};

/// Turns on the report at process exit: what was allocated since the executable started and is still live after every
/// static object was destroyed is printed to stderr (and the debugger's output). Off with the environment variable
/// `IMLUI_LEAK_REPORT=0`. Returns whether the report will run: false where leak reports aren't supported or when
/// turned off. Calling it again replaces the options.
bool enableExitLeakReport(const ExitLeakReportOptions& options = {});

/// While one is alive, the heap blocks allocated (on any thread) are left out of leak reports: for what a process keeps
/// on purpose until it ends and never frees (a driver's or a library's process-wide state). Nests.
class LeakIgnoreScope {
public:
    LeakIgnoreScope();
    ~LeakIgnoreScope();
    LeakIgnoreScope(const LeakIgnoreScope&) = delete;
    LeakIgnoreScope& operator=(const LeakIgnoreScope&) = delete;
};

/// Registers `release(object)` to run right before the exit report looks (after every static object was destroyed),
/// under a LeakIgnoreScope: it gives back what an object the process keeps until it ends holds, leaving the object
/// usable. At most 64; does nothing where leak reports aren't supported. See newUntilExit().
void releaseBeforeExitReport(void (*release)(void*), void* object);

/// An object newUntilExit() made, with its release function.
template <class T>
struct KeptUntilExit {
    T object{};
    void (*release)(T&) = nullptr;

    /// Gives back what `kept` (a KeptUntilExit<T>) holds: its release function, or a new T assigned to it.
    static void releaseKept(void* kept) {
        auto& k = *static_cast<KeptUntilExit*>(kept);
        if (k.release) {
            k.release(k.object);
        } else if constexpr (std::is_move_assignable_v<T>) {
            k.object = T{};
        }
    }
};

/// `new T`, for an object a process keeps until it ends and never deletes: code may still use it during static
/// destruction (a host keeping its Engine in static storage closes its Lua state then), or a worker thread as the
/// process exits. It's allocated under a LeakIgnoreScope, and right before the exit report `release` (by default:
/// assigning it a new T) runs under one too, freeing what it held and leaving it usable: neither it nor its contents
/// are reported, while what is added to it after that is. For a singleton's accessor (`static T* const x = ...`).
template <class T>
T* newUntilExit(void (*release)(T&) = nullptr) {
    KeptUntilExit<T>* kept = nullptr;
    {
        const LeakIgnoreScope ignore;
        kept = new KeptUntilExit<T>{};
    }
    kept->release = release;
    releaseBeforeExitReport(&KeptUntilExit<T>::releaseKept, kept);
    return &kept->object;
}

} // namespace imlui::platform

module :private;

namespace imlui::platform {

#if defined(IMLUI_LEAK_REPORT_SUPPORTED)

namespace {

// Everything the exit report reads is trivially destructible and constant-initialized: the report runs after every
// static object was destroyed, this module's included.
HeapCheckpoint startState{};
bool exitReportEnabled = false;
int exitFailCode = 0;
std::array<char, 64> exitWho{};
std::atomic<int> ignoreDepth{0};
struct Release {
    void (*release)(void*) = nullptr;
    void* object = nullptr;
};
std::array<Release, 64> releases{};
std::atomic<std::size_t> releaseCount{0};

/// A number parsed from `text` at `pos`, moving `pos` past it.
std::size_t parseNumber(std::string_view text, std::size_t& pos) {
    std::size_t value = 0;
    while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9')
        value = value * 10 + static_cast<std::size_t>(text[pos++] - '0');
    return value;
}

/// What a dump found, in fixed storage: the CRT calls the report hook while it walks its list of blocks, and an
/// allocation there corrupts the walk (it crashes), so nothing is allocated until the walk is over.
struct DumpCapture {
    struct Block {
        long request = 0;
        std::size_t bytes = 0;
        std::array<char, 96> data{};
    };
    std::size_t blocks = 0;
    std::size_t bytes = 0;
    std::array<Block, 64> sample{};
    std::size_t sampled = 0;
    std::size_t maxBlocks = 0;
    std::array<char, 512> line{}; ///< the line being received (a message may be part of one)
    std::size_t lineLength = 0;
};
DumpCapture* capture = nullptr;

/// One line of a _CrtMemDumpAllObjectsSince dump. A block is `[file(line) : ]{request} normal block at 0x..., <n>
/// bytes long.` and a ` Data: <...> ..` line; CRT blocks and ignored blocks aren't dumped.
void captureLine(DumpCapture& c, std::string_view line) {
    const std::size_t brace = line.find('{');
    const std::size_t size = line.find(" bytes long.");
    if (brace != std::string_view::npos && size != std::string_view::npos &&
        line.find(" block at ") != std::string_view::npos) {
        std::size_t p = brace + 1;
        const std::size_t request = parseNumber(line, p);
        const std::size_t comma = line.rfind(", ", size);
        p = comma == std::string_view::npos ? size : comma + 2;
        const std::size_t bytes = parseNumber(line, p);
        ++c.blocks;
        c.bytes += bytes;
        if (c.sampled < std::min(c.maxBlocks, c.sample.size()))
            c.sample[c.sampled++] = {static_cast<long>(request), bytes, {}};
        return;
    }
    const std::size_t data = line.find("Data: ");
    if (data == std::string_view::npos || c.sampled == 0 || c.sampled != c.blocks) return;
    std::string_view bytes = line.substr(data + 6);
    while (!bytes.empty() && (bytes.back() == '\r' || bytes.back() == ' '))
        bytes.remove_suffix(1);
    auto& out = c.sample[c.sampled - 1].data;
    std::copy_n(bytes.data(), std::min(bytes.size(), out.size() - 1), out.data());
}

int captureReport(int reportType, char* message, int* returnValue) {
    if (reportType != _CRT_WARN || !capture || !message) return FALSE;
    DumpCapture& c = *capture;
    for (const char* m = message; *m; ++m) {
        if (*m == '\n') {
            captureLine(c, {c.line.data(), c.lineLength});
            c.lineLength = 0;
        } else if (c.lineLength < c.line.size()) {
            c.line[c.lineLength++] = *m;
        }
    }
    if (returnValue) *returnValue = 0;
    return TRUE; // handled: not printed
}

/// The environment variable `name` (ASCII), "" when unset. No allocation: the exit report reads it too.
std::array<char, 32> environment(const char* name) {
    std::array<char, 32> value{};
    const DWORD length = GetEnvironmentVariableA(name, value.data(), static_cast<DWORD>(value.size()));
    if (length == 0 || length >= value.size()) value[0] = '\0';
    return value;
}

void writeOut(const std::string& text) {
    std::fputs(text.c_str(), stderr);
    std::fflush(stderr);
    OutputDebugStringA(text.c_str());
}

void exitReport() {
    if (!exitReportEnabled) return;
    {
        const LeakIgnoreScope ignore; // what a release allocates (an emptied container's new state) stays
        const std::size_t count = std::min(releaseCount.load(), releases.size());
        for (std::size_t i = 0; i < count; ++i)
            if (releases[i].release) releases[i].release(releases[i].object);
    }
    const LeakReport report = leaksSince(startState);
    if (report.blocks == 0) return;
    writeOut(formatLeakReport(report, exitWho.data()));
    if (exitFailCode != 0) {
        std::fflush(stdout);
        _exit(exitFailCode); // skips what's left of the exit: the report has decided the outcome
    }
}

/// Runs before the executable's static objects are constructed (the CRT runs the `.CRT$XC*` initializers in the order
/// of their section names, a C++ program's own in `.CRT$XCU`).
void atStartup() {
    startState = heapCheckpoint();
    std::atexit(&exitReport); // registered before any static object's destructor: runs after all of them
    const auto breakAt = environment("IMLUI_LEAK_BREAK");
    if (breakAt[0] != '\0') {
        std::size_t p = 0;
        const std::size_t request = parseNumber(breakAt.data(), p);
        if (request > 0) _CrtSetBreakAlloc(static_cast<long>(request));
    }
}

[[gnu::section(".CRT$XCT"), gnu::used]] void (*const startupHook)() = &atStartup;

} // namespace

bool leakReportsSupported() { return true; }

HeapCheckpoint heapCheckpoint() {
    // The CRT's dump walks its list from the newest block until the checkpoint's: a block that's freed meanwhile
    // would never be met, and every older block would be dumped too. So the mark is a block of our own, never freed.
    // A _CRT_BLOCK: no dump lists it, and an ignore scope doesn't apply to it.
    char* mark = static_cast<char*>(_malloc_dbg(1, _CRT_BLOCK, __FILE__, __LINE__));
    if (!mark) return {};
    // Where its header sits before it, learned from the first mark (at startup, on one thread, nothing allocates
    // between the two calls): a later mark doesn't depend on what other threads allocate meanwhile.
    static std::ptrdiff_t headerOffset = 0;
    if (headerOffset == 0) {
        _CrtMemState state{};
        _CrtMemCheckpoint(&state);
        headerOffset = mark - reinterpret_cast<char*>(state.pBlockHeader);
    }
    return {mark - headerOffset, true};
}

LeakReport leaksSince(const HeapCheckpoint& since, std::size_t maxBlocks) {
    if (!since.valid) return {};
    _CrtMemState state{};
    state.pBlockHeader = static_cast<_CrtMemBlockHeader*>(const_cast<void*>(since.newest));
    // Static, so one dump at a time (the exit report, a test): not for concurrent use.
    static DumpCapture dump;
    dump = {};
    dump.maxBlocks = maxBlocks;
    capture = &dump;
    _CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, &captureReport);
    _CrtMemDumpAllObjectsSince(&state);
    _CrtSetReportHook2(_CRT_RPTHOOK_REMOVE, &captureReport);
    capture = nullptr;
    LeakReport report{dump.blocks, dump.bytes, {}};
    for (std::size_t i = 0; i < dump.sampled; ++i)
        report.sample.push_back({dump.sample[i].request, dump.sample[i].bytes, dump.sample[i].data.data()});
    return report;
}

bool enableExitLeakReport(const ExitLeakReportOptions& options) {
    if (std::string_view{environment("IMLUI_LEAK_REPORT").data()} == "0") {
        exitReportEnabled = false;
        return false;
    }
    exitWho = {};
    const std::size_t length = std::min(options.who.size(), exitWho.size() - 1);
    std::copy_n(options.who.data(), length, exitWho.data());
    exitFailCode = options.failExitCode;
    exitReportEnabled = true;
    return true;
}

// _CRTDBG_ALLOC_MEM_DF off: the CRT marks new blocks _IGNORE_BLOCK and leaves them out of its list (and every dump).
// The flag is process-wide, so a block another thread allocates meanwhile is left out too (a leak missed, never a false
// one); the scopes are for short stretches at startup and shutdown.
LeakIgnoreScope::LeakIgnoreScope() {
    if (ignoreDepth.fetch_add(1) == 0) _CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG) & ~_CRTDBG_ALLOC_MEM_DF);
}

LeakIgnoreScope::~LeakIgnoreScope() {
    if (ignoreDepth.fetch_sub(1) == 1) _CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG) | _CRTDBG_ALLOC_MEM_DF);
}

void releaseBeforeExitReport(void (*release)(void*), void* object) {
    const std::size_t i = releaseCount.fetch_add(1);
    if (i < releases.size()) releases[i] = {release, object};
}

#else

bool leakReportsSupported() { return false; }
void releaseBeforeExitReport(void (*)(void*), void*) {}
HeapCheckpoint heapCheckpoint() { return {}; }
LeakReport leaksSince(const HeapCheckpoint&, std::size_t) { return {}; }
bool enableExitLeakReport(const ExitLeakReportOptions&) { return false; }
LeakIgnoreScope::LeakIgnoreScope() = default;
LeakIgnoreScope::~LeakIgnoreScope() = default;

#endif

std::string formatLeakReport(const LeakReport& report, std::string_view who) {
    if (report.blocks == 0) return {};
    std::string out = std::format("[leak report] {}: {} blocks ({} bytes) allocated after startup still live at exit\n",
                                  who, report.blocks, report.bytes);
    for (const LeakedBlock& block : report.sample)
        out += std::format("[leak report]   #{} {} bytes {}\n", block.request, block.bytes, block.data);
    if (report.sample.size() < report.blocks)
        out += std::format("[leak report]   ... {} more\n", report.blocks - report.sample.size());
    return out;
}

} // namespace imlui::platform
