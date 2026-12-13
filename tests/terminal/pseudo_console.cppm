// Test-only, Windows: a program in a pseudo console (what Windows Terminal gives its shells), without a window, and the
// console calls the program in it needs to check itself. Windows APIs only in this file.
module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <crtdbg.h>
#include <stdlib.h> // _set_abort_behavior

export module imlui.tests.terminal.pseudo_console;

import std;

export namespace imlui::terminal::test {

/// A program running in a pseudo console of its own.
class PseudoConsole {
public:
    /// Throws std::runtime_error when it can't start.
    PseudoConsole(std::string commandLine, int columns, int rows);
    /// close(), and ends the program if it is still running.
    ~PseudoConsole();
    PseudoConsole(const PseudoConsole&) = delete;
    PseudoConsole& operator=(const PseudoConsole&) = delete;

    /// What a terminal sends when the user types.
    void type(std::string_view bytes);
    void resize(int columns, int rows);
    /// As when the user closes the terminal's window.
    void close();
    /// Everything the console sent to the terminal so far.
    [[nodiscard]] std::string output();
    /// Waits until the output after the last found text has `text`.
    [[nodiscard]] bool waitForOutput(std::string_view text,
                                     std::chrono::milliseconds timeout = std::chrono::seconds{20});
    [[nodiscard]] std::optional<unsigned> waitForExit(std::chrono::milliseconds timeout = std::chrono::seconds{20});

private:
    struct State;
    std::unique_ptr<State> m_state;
};

/// The settings of the console this process is in.
struct ConsoleSettings {
    unsigned inputMode = 0, outputMode = 0, inputCodePage = 0, outputCodePage = 0;
    bool operator==(const ConsoleSettings&) const = default;
};
[[nodiscard]] ConsoleSettings consoleSettings();
/// Writes to this process's console, whatever its standard output is.
void writeToConsole(std::string_view text);

/// Runs a program in this process's console, its standard streams on NUL, and returns its exit code. This process
/// survives a Ctrl+Break meant for it.
unsigned runInThisConsole(std::string commandLine);
/// Runs a program without any console, and returns its exit code.
unsigned runWithoutConsole(std::string commandLine);

/// Sends Ctrl+Break to every process of this console.
void sendCtrlBreak();
/// No dialogs when this process dies on purpose.
void dieQuietly();
/// An access violation.
void accessViolation();

} // namespace imlui::terminal::test

module :private;

namespace imlui::terminal::test {

namespace {

[[noreturn]] void fail(const char* what) {
    throw std::runtime_error{std::format("{} failed: {}", what, GetLastError())};
}

BOOL WINAPI ignoreConsoleEvent(DWORD event) { return event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT; }

HANDLE openConsole(const wchar_t* name) {
    return CreateFileW(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                       0, nullptr);
}

unsigned runToEnd(std::string commandLine, DWORD flags) {
    SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    const HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited,
                                   OPEN_EXISTING, 0, nullptr);
    STARTUPINFOA startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = startup.hStdOutput = startup.hStdError = nul;
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessA(nullptr, commandLine.data(), nullptr, nullptr, TRUE, flags, nullptr, nullptr,
                                        &startup, &process);
    CloseHandle(nul);
    if (!started) fail("CreateProcess");
    // A test's program is never this slow: one that hangs is ended.
    if (WaitForSingleObject(process.hProcess, 30'000) != WAIT_OBJECT_0) TerminateProcess(process.hProcess, 99);
    WaitForSingleObject(process.hProcess, 5'000);
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code;
}

} // namespace

struct PseudoConsole::State {
    HPCON console = nullptr;
    HANDLE input = nullptr, output = nullptr;
    PROCESS_INFORMATION process{};
    std::mutex mutex;
    std::condition_variable arrived;
    std::string received;
    std::size_t found = 0; ///< where waitForOutput() goes on
    std::thread reader;
};

PseudoConsole::PseudoConsole(std::string commandLine, int columns, int rows) : m_state{std::make_unique<State>()} {
    State& s = *m_state;
    HANDLE consoleInput = nullptr, consoleOutput = nullptr;
    if (!CreatePipe(&consoleInput, &s.input, nullptr, 0) || !CreatePipe(&s.output, &consoleOutput, nullptr, 0))
        fail("CreatePipe");
    const HRESULT created = CreatePseudoConsole({static_cast<SHORT>(columns), static_cast<SHORT>(rows)}, consoleInput,
                                                consoleOutput, 0, &s.console);
    CloseHandle(consoleInput);
    CloseHandle(consoleOutput);
    if (FAILED(created)) fail("CreatePseudoConsole");

    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<std::byte> attributes(size);
    STARTUPINFOEXA startup{};
    startup.StartupInfo.cb = sizeof startup;
    // No standard handles: the program would else take this process's, which the test runner redirected.
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.lpAttributeList = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(static_cast<void*>(attributes.data()));
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size) ||
        !UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, s.console,
                                   sizeof s.console, nullptr, nullptr))
        fail("UpdateProcThreadAttribute");
    if (!CreateProcessA(nullptr, commandLine.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT, nullptr,
                        nullptr, &startup.StartupInfo, &s.process))
        fail("CreateProcess");
    DeleteProcThreadAttributeList(startup.lpAttributeList);

    s.reader = std::thread{[&s] {
        std::array<char, 4096> bytes;
        DWORD count = 0;
        while (ReadFile(s.output, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) && count > 0) {
            const std::scoped_lock lock{s.mutex};
            s.received.append(bytes.data(), count);
            s.arrived.notify_all();
        }
    }};
}

PseudoConsole::~PseudoConsole() {
    State& s = *m_state;
    close();
    if (WaitForSingleObject(s.process.hProcess, 5'000) != WAIT_OBJECT_0) TerminateProcess(s.process.hProcess, 99);
    s.reader.join(); // its pipe ended with the console
    for (const HANDLE handle : {s.input, s.output, s.process.hThread, s.process.hProcess})
        CloseHandle(handle);
}

void PseudoConsole::close() {
    if (const HPCON console = std::exchange(m_state->console, nullptr)) ClosePseudoConsole(console);
}

void PseudoConsole::type(std::string_view bytes) {
    DWORD written = 0;
    if (!WriteFile(m_state->input, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr))
        fail("WriteFile");
}

void PseudoConsole::resize(int columns, int rows) {
    if (FAILED(ResizePseudoConsole(m_state->console, {static_cast<SHORT>(columns), static_cast<SHORT>(rows)})))
        fail("ResizePseudoConsole");
}

std::string PseudoConsole::output() {
    const std::scoped_lock lock{m_state->mutex};
    return m_state->received;
}

bool PseudoConsole::waitForOutput(std::string_view text, std::chrono::milliseconds timeout) {
    State& s = *m_state;
    std::unique_lock lock{s.mutex};
    return s.arrived.wait_for(lock, timeout, [&] {
        const std::size_t at = s.received.find(text, s.found);
        if (at == std::string::npos) return false;
        s.found = at + text.size();
        return true;
    });
}

std::optional<unsigned> PseudoConsole::waitForExit(std::chrono::milliseconds timeout) {
    if (WaitForSingleObject(m_state->process.hProcess, static_cast<DWORD>(timeout.count())) != WAIT_OBJECT_0)
        return std::nullopt;
    DWORD code = 0;
    GetExitCodeProcess(m_state->process.hProcess, &code);
    return code;
}

ConsoleSettings consoleSettings() {
    const auto mode = [](const wchar_t* name) {
        const HANDLE handle = openConsole(name);
        DWORD value = 0;
        if (!GetConsoleMode(handle, &value)) fail("GetConsoleMode");
        CloseHandle(handle);
        return static_cast<unsigned>(value);
    };
    return {mode(L"CONIN$"), mode(L"CONOUT$"), GetConsoleCP(), GetConsoleOutputCP()};
}

void writeToConsole(std::string_view text) {
    const HANDLE handle = openConsole(L"CONOUT$");
    DWORD written = 0;
    WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(handle);
}

unsigned runInThisConsole(std::string commandLine) {
    SetConsoleCtrlHandler(ignoreConsoleEvent, TRUE);
    const unsigned code = runToEnd(std::move(commandLine), 0);
    SetConsoleCtrlHandler(ignoreConsoleEvent, FALSE);
    return code;
}

unsigned runWithoutConsole(std::string commandLine) { return runToEnd(std::move(commandLine), DETACHED_PROCESS); }

void sendCtrlBreak() { GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, 0); }

void dieQuietly() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
}

void accessViolation() { RaiseException(static_cast<DWORD>(EXCEPTION_ACCESS_VIOLATION), 0, 0, nullptr); }

} // namespace imlui::terminal::test
