// The terminal the process runs in: raw mode while it lives, its size, and what is on it.
//
// The terminal is opened by its own name (CONIN$ / CONOUT$, the tty), not through the standard streams, so it works
// with those redirected. Two implementations, the Windows console's and POSIX's (termios), behind the same few
// functions (takeOver, giveBack, writeOut, queryScreenSize, waitForInput).
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif
#include <signal.h> // SIGABRT and sigaction: `import std` has neither the macros nor POSIX's functions

export module imlui.features.tui.screen;

import std;
import imlui.features.tui.cells;
import imlui.features.tui.colors;

export namespace imlui::terminal {

/// The escape sequences that turn `shown` (what the terminal has; nothing: unknown, so everything is sent) into
/// `next`: only what changed, in the colors `depth` has. No I/O.
[[nodiscard]] std::string encodeFrame(const std::optional<Grid>& shown, const Grid& next,
                                      ColorDepth depth = ColorDepth::TrueColor);

/// What is printed when the process dies while a Screen has the terminal (a crash, an exit, its window closed), once
/// it is given back: copied, 1 KB at most. The Screen's destructor forgets it; empty: nothing. Main thread.
void setLastWords(std::string_view text);

/// Takes the terminal over: the alternate screen, no echo or line editing, mouse and bracketed paste reports, UTF-8.
/// The destructor gives it back as it was, and so does an exit by Ctrl+C or a crash, as far as it can be caught.
/// One at a time.
class Screen {
public:
    /// Throws std::runtime_error when the process has no interactive terminal.
    Screen();
    ~Screen();
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;

    /// Columns and rows now.
    [[nodiscard]] std::pair<int, int> size() const;
    /// Shows `next`: writes what changed since the last call, in one write. When the write fails, the next call sends
    /// everything.
    void present(const Grid& next);
    /// Sends a sequence that shows nothing on the screen (a title, the clipboard). Main thread, as present().
    void send(std::string_view sequence);
    /// Forgets what is shown: the next present() sends everything (after a resize).
    void invalidate();
    /// The bytes the user's input made, waiting up to `timeout` for the first. Empty: none came. Returns early when the
    /// terminal was resized or wake() was called. Any `timeout` will do, milliseconds::max() too. Throws
    /// std::runtime_error when the terminal is gone (its window closed), as nothing will ever come again.
    [[nodiscard]] std::string read(std::chrono::milliseconds timeout);
    /// Makes the read() under way, or else the next one, return at once. From any thread, while the Screen lives;
    /// several before a read() are one.
    void wake();

private:
    struct State;
    std::unique_ptr<State> m_state;
};

/// `title` as a terminal takes it for its window's title: without the control characters, which would end the
/// sequence that sets it or start another one. Those from U+0080 to U+009F too (0xC2 0x80 to 0xC2 0x9F in UTF-8),
/// which some terminals read as the same commands.
[[nodiscard]] std::string titleText(std::string_view title);

/// The window title the terminal was last sent. A frame sets the title, the same one on nearly every frame: the
/// terminal is sent it when it changed.
class SentTitle {
public:
    /// The sequence that makes `title` the terminal's window title (titleText()), which the caller sends; "" when
    /// `title` is the one the last call gave a sequence for.
    [[nodiscard]] std::string sequenceFor(std::string_view title);
    /// The terminal has another title than the last one sent (it was opened again): the next one is sent.
    void forget();

private:
    std::optional<std::string> m_sent;
};

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

std::string SentTitle::sequenceFor(std::string_view title) {
    if (m_sent && *m_sent == title) return {};
    m_sent = title;
    return "\x1b]2;" + titleText(title) + "\x07";
}

void SentTitle::forget() { m_sent.reset(); }

std::string titleText(std::string_view title) {
    std::string plain;
    for (std::size_t i = 0; i < title.size(); ++i) {
        const auto byte = static_cast<unsigned char>(title[i]);
        const bool high = byte == 0xC2 && i + 1 < title.size() && static_cast<unsigned char>(title[i + 1]) >= 0x80 &&
                          static_cast<unsigned char>(title[i + 1]) <= 0x9F;
        if (high)
            ++i;
        else if (byte >= 0x20 && byte != 0x7F)
            plain += title[i];
    }
    return plain;
}

namespace {

// ------------------------------------------------------------------ cells -> escape sequences

/// `c` if a terminal shows it as a character of its own, else a space: a control character would move the cursor or
/// start a sequence, and one without a width (a joiner, a combining mark) would shift the rest of the row.
char32_t printable(char32_t c) {
    const auto in = [c](char32_t from, char32_t to) { return c >= from && c <= to; };
    const bool control = c < 0x20 || in(0x7F, 0x9F) || in(0xD800, 0xDFFF) || c > 0x10FFFF;
    const bool noWidth = in(0x300, 0x36F) || in(0x200B, 0x200F) || in(0x2028, 0x202E) || in(0x2060, 0x206F) ||
                         in(0xFE00, 0xFE0F) || c == 0xFEFF;
    return control || noWidth ? U' ' : c;
}

/// Whether the cell at `x` holds a wide character: its right half follows. (A half after something that can't be wide
/// is a hole, shown as a space.)
bool startsWide(const Grid& grid, int x, int y) {
    return x + 1 < grid.columns() && printable(grid.at(x, y).ch) >= 0x80 && grid.at(x + 1, y).ch == 0;
}

/// A cell as the terminal shows it.
struct ShownCell {
    Cell cell; ///< `ch` printable, or 0 for the right half of a wide character
    bool wide = false;

    ShownCell(const Grid& grid, int x, int y) : cell{grid.at(x, y)}, wide{startsWide(grid, x, y)} {
        if (cell.ch != 0 || x == 0 || !startsWide(grid, x - 1, y)) cell.ch = printable(cell.ch);
    }
    /// A space shows its background only.
    bool operator==(const ShownCell& o) const {
        return cell.ch == o.cell.ch && wide == o.wide && cell.bg == o.cell.bg &&
               (cell.ch == U' ' || (cell.fg == o.cell.fg && cell.bold == o.cell.bold));
    }
};

/// Appends the sequences, keeping track of where the terminal's cursor is and what it draws with.
class FrameWriter {
public:
    FrameWriter(std::string& out, ColorDepth depth) : m_out{out}, m_depth{depth} {}

    void moveTo(int x, int y) {
        if (m_at == std::pair{x, y}) return;
        m_out += "\x1b[";
        if (x != 0 || y != 0) m_out += std::to_string(y + 1);
        if (x != 0) m_out += ";" + std::to_string(x + 1);
        m_out += 'H';
        m_at = {x, y};
    }

    void put(const ShownCell& shown, int columns) {
        setStyle(shown.cell);
        appendUtf8(m_out, shown.cell.ch);
        ++m_at.first;
        // At the right edge the cursor stays on the last cell. After a wide character it is placed again: terminals
        // don't agree on which characters are wide, and one that differs would shift the rest of the row.
        if (shown.wide || m_at.first >= columns) m_at = {-1, -1};
    }

private:
    void setStyle(const Cell& cell) {
        std::string codes;
        const auto add = [&](const std::string& code) { codes += codes.empty() ? code : ";" + code; };
        if (!m_bg) add("0"); // the frame's first character: whatever the last frame left is unknown here
        if (cell.ch != U' ') {
            if (cell.bold != m_bold) add(cell.bold ? "1" : "22");
            const Rgb fg = readableOn(cell.fg, cell.bg, m_depth);
            if (fg != m_fg) add(foregroundCode(fg, m_depth));
            m_bold = cell.bold;
            m_fg = fg;
        }
        if (cell.bg != m_bg) add(backgroundCode(cell.bg, m_depth));
        m_bg = cell.bg;
        if (!codes.empty()) m_out += "\x1b[" + codes + "m";
    }

    std::string& m_out;
    ColorDepth m_depth;
    std::pair<int, int> m_at{-1, -1}; ///< (-1, -1): unknown
    std::optional<Rgb> m_fg, m_bg;
    bool m_bold = false;
};

std::optional<std::pair<int, int>> visibleCursor(const Grid& grid) {
    return grid.cursor && grid.contains(grid.cursor->first, grid.cursor->second) ? grid.cursor : std::nullopt;
}

} // namespace

std::string encodeFrame(const std::optional<Grid>& shown, const Grid& next, ColorDepth depth) {
    const bool all = !shown || shown->columns() != next.columns() || shown->rows() != next.rows();

    std::string body;
    FrameWriter writer{body, depth};
    for (int y = 0; y < next.rows(); ++y) {
        for (int x = 0; x < next.columns(); ++x) {
            const ShownCell cell{next, x, y};
            if (cell.cell.ch == 0) continue; // drawn with its left half
            const auto changed = [&](int column) {
                return all || !(ShownCell{*shown, column, y} == ShownCell{next, column, y});
            };
            if (!changed(x) && !(cell.wide && changed(x + 1))) continue;
            writer.moveTo(x, y);
            writer.put(cell, next.columns());
        }
    }

    const auto cursor = visibleCursor(next);
    const auto oldCursor = all ? std::nullopt : visibleCursor(*shown);
    if (!all && body.empty() && cursor == oldCursor) return {};

    // Autowrap off: a character in the last cell would else scroll the screen in some terminals.
    std::string out = "\x1b[?2026h";
    if (all)
        out += "\x1b[?25l\x1b[?7l\x1b[0m\x1b[2J";
    else if (oldCursor && (!body.empty() || !cursor))
        out += "\x1b[?25l";
    out += body;
    if (cursor) {
        FrameWriter{out, depth}.moveTo(cursor->first, cursor->second);
        if (!oldCursor || !body.empty()) out += "\x1b[?25h";
    }
    return out + "\x1b[?2026l";
}

// ------------------------------------------------------------------ the terminal
namespace {

// Alternate screen, no autowrap, cursor hidden, mouse (any motion, SGR coordinates), bracketed paste.
constexpr std::string_view enterSequence = "\x1b[?1049h\x1b[?7l\x1b[?25l\x1b[?1003h\x1b[?1006h\x1b[?2004h";
// CAN first: the process may have died in the middle of a sequence. It shows nothing otherwise.
constexpr std::string_view leaveSequence =
    "\x18\x1b[?2026l\x1b[0m\x1b[?2004l\x1b[?1006l\x1b[?1003l\x1b[?7h\x1b[?1049l\x1b[?25h";

/// read() returns what it has after this much, so a flood of input can't keep it from returning.
constexpr std::size_t readLimit = 64 * 1024;

using SteadyClock = std::chrono::steady_clock;

/// When a wait of `timeout` from now is over: far away for one that would overflow the clock.
SteadyClock::time_point deadlineAfter(std::chrono::milliseconds timeout) {
    constexpr std::chrono::milliseconds longest = std::chrono::hours{24 * 365};
    return SteadyClock::now() + std::clamp(timeout, std::chrono::milliseconds{0}, longest);
}

/// Milliseconds until `deadline`, rounded up (else the last fraction would be a busy wait).
int remainingMs(SteadyClock::time_point deadline) {
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - SteadyClock::now()).count();
    return static_cast<int>(std::clamp<std::int64_t>(left, 0, std::numeric_limits<int>::max()));
}

// The terminal is the process's, and whoever gives it back may be a signal or a console handler: the state is global,
// and `taken` says whether there is something to give back. Whoever sets it to false does it.
std::atomic<bool> taken = false;
std::terminate_handler previousTerminate = nullptr;

/// setLastWords()'s. Plain memory, as a signal handler reads it, and two of them: it never reads the one being written.
struct LastWords {
    std::array<char, 1024> text{};
    std::size_t size = 0;
};
std::array<LastWords, 2> lastWords;
std::atomic<const LastWords*> currentWords = nullptr;

void giveBack();

[[noreturn]] void onTerminate() {
    giveBack();
    if (previousTerminate) previousTerminate();
    std::abort();
}

/// std::exit() without the Screen's destructor. Registered once: atexit has no removal.
void coverExit() {
    static const bool registered = std::atexit([] { giveBack(); }) == 0;
    static_cast<void>(registered);
}

#if defined(_WIN32)

struct ConsoleState {
    HANDLE input = INVALID_HANDLE_VALUE, output = INVALID_HANDLE_VALUE;
    HANDLE wake = nullptr; ///< an event that resets itself when a wait sees it
    DWORD inputMode = 0, outputMode = 0;
    UINT inputCodePage = 0, outputCodePage = 0;
    LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;
    void(__cdecl* previousAbort)(int) = nullptr;
};
ConsoleState console;
// The console's handler runs on a thread of its own: it must not give the terminal back in the middle of a frame, nor
// a frame follow. Timed, as a write blocks while the user selects text in the window; recursive, as a thread may
// crash in present().
std::recursive_timed_mutex consoleMutex;
constexpr std::chrono::milliseconds consoleMutexPatience{500};

bool writeOut(std::string_view bytes) {
    while (!bytes.empty()) {
        DWORD written = 0;
        const auto length = static_cast<DWORD>(std::min<std::size_t>(bytes.size(), 1U << 30));
        if (!WriteFile(console.output, bytes.data(), length, &written, nullptr) || written == 0) return false;
        bytes.remove_prefix(std::min<std::size_t>(written, bytes.size()));
    }
    return true;
}

void writeLastWords() {
    if (const LastWords* words = currentWords.load()) writeOut({words->text.data(), words->size});
}

void giveBack() {
    const std::unique_lock lock{consoleMutex,
                                consoleMutexPatience}; // without it too: better a torn frame than raw mode
    if (!taken.exchange(false)) return;
    writeOut(leaveSequence);                // before the mode, which makes the console read sequences
    writeLastWords();
    FlushConsoleInputBuffer(console.input); // mouse reports under way would be typed into the shell
    SetConsoleMode(console.output, console.outputMode);
    SetConsoleMode(console.input, console.inputMode);
    SetConsoleOutputCP(console.outputCodePage);
    SetConsoleCP(console.inputCodePage);
}

/// Ctrl+Break, a Ctrl+C another process sends (the user's comes as input), the window closing, logging off.
BOOL WINAPI onConsoleEvent(DWORD) {
    giveBack();
    return FALSE; // and the default handler ends the process
}

LONG WINAPI onUnhandledException(EXCEPTION_POINTERS* info) {
    giveBack();
    return console.previousFilter ? console.previousFilter(info) : EXCEPTION_CONTINUE_SEARCH;
}

void __cdecl onAbort(int) { giveBack(); } // and abort() goes on

void closeHandles() {
    if (console.input != INVALID_HANDLE_VALUE) CloseHandle(console.input);
    if (console.output != INVALID_HANDLE_VALUE) CloseHandle(console.output);
    if (console.wake) CloseHandle(console.wake);
    console = {};
}

void takeOver() {
    const auto open = [](const wchar_t* name) {
        return CreateFileW(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    };
    console.input = open(L"CONIN$");
    console.output = open(L"CONOUT$");
    if (!GetConsoleMode(console.input, &console.inputMode) || !GetConsoleMode(console.output, &console.outputMode)) {
        closeHandles();
        throw std::runtime_error{"no terminal: the process has no console"};
    }
    console.wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!console.wake) {
        closeHandles();
        throw std::runtime_error{"can't set the terminal up"};
    }
    console.inputCodePage = GetConsoleCP();
    console.outputCodePage = GetConsoleOutputCP();
    // Extended flags without quick edit, which would keep the mouse for selecting text. No processed input: Ctrl+C is
    // a key.
    constexpr DWORD inputMode = ENABLE_VIRTUAL_TERMINAL_INPUT | ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS;
    const DWORD outputMode = console.outputMode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    if (!SetConsoleMode(console.output, outputMode) || !SetConsoleMode(console.input, inputMode)) {
        SetConsoleMode(console.output, console.outputMode);
        closeHandles();
        throw std::runtime_error{"the console doesn't support escape sequences (Windows 10 1809 or later does)"};
    }
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);

    taken = true;
    SetConsoleCtrlHandler(onConsoleEvent, TRUE);
    console.previousFilter = SetUnhandledExceptionFilter(onUnhandledException);
    console.previousAbort = signal(SIGABRT, onAbort);
}

void releaseTerminal() {
    giveBack();
    signal(SIGABRT, console.previousAbort);
    SetUnhandledExceptionFilter(console.previousFilter);
    SetConsoleCtrlHandler(onConsoleEvent, FALSE);
    const std::unique_lock lock{consoleMutex, consoleMutexPatience}; // a handler still in giveBack() uses the handles
    closeHandles();
}

std::optional<std::pair<int, int>> queryScreenSize() {
    CONSOLE_SCREEN_BUFFER_INFO info{};
    if (!GetConsoleScreenBufferInfo(console.output, &info)) return std::nullopt;
    const SMALL_RECT& w = info.srWindow;
    return std::pair{w.Right - w.Left + 1, w.Bottom - w.Top + 1};
}

/// The character a console key event carries, if any. With virtual terminal input the console sends sequences as one
/// event a character, with no key code.
std::optional<wchar_t> typedCharacter(const KEY_EVENT_RECORD& key) {
    const wchar_t c = key.uChar.UnicodeChar;
    // Alt + digits on the keypad: the character comes with Alt's release.
    if (!key.bKeyDown) return key.wVirtualKeyCode == VK_MENU && c != 0 ? std::optional{c} : std::nullopt;
    if (c != 0) return c;
    // Ctrl+Space and Ctrl+2 type NUL; any other key without a character (Shift alone) types nothing.
    const bool ctrl = (key.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
    const bool nul =
        key.wVirtualKeyCode == 0 || (ctrl && (key.wVirtualKeyCode == VK_SPACE || key.wVirtualKeyCode == '2'));
    return nul ? std::optional{c} : std::nullopt;
}

/// Appends what the console's queued events typed. `highSurrogate`: the first half of a pair whose second half hasn't
/// come. Returns whether the terminal was resized.
bool takeEvents(std::string& out, char32_t& highSurrogate) {
    std::array<INPUT_RECORD, 256> records;
    DWORD count = 0;
    if (!ReadConsoleInputW(console.input, records.data(), static_cast<DWORD>(records.size()), &count))
        throw std::runtime_error{"the terminal is gone"};
    bool resized = false;
    for (const INPUT_RECORD& record : std::span{records}.first(count)) {
        if (record.EventType == WINDOW_BUFFER_SIZE_EVENT) resized = true;
        if (record.EventType != KEY_EVENT) continue;
        const std::optional<wchar_t> typed = typedCharacter(record.Event.KeyEvent);
        if (!typed) continue;
        const auto unit = static_cast<char32_t>(*typed);
        for (WORD i = 0; i < std::max<WORD>(1, record.Event.KeyEvent.wRepeatCount); ++i) {
            const bool low = unit >= 0xDC00 && unit <= 0xDFFF;
            const char32_t high = std::exchange(highSurrogate, 0);
            if (high != 0 && low) {
                appendUtf8(out, 0x10000 + ((high - 0xD800) << 10) + (unit - 0xDC00));
                continue;
            }
            if (high != 0) appendUtf8(out, 0xFFFD);
            if (unit >= 0xD800 && unit <= 0xDBFF)
                highSurrogate = unit;
            else
                appendUtf8(out, low ? 0xFFFD : unit);
        }
    }
    return resized;
}

void wakeInput() { SetEvent(console.wake); }

std::string waitForInput(std::chrono::milliseconds timeout, char32_t& highSurrogate) {
    const auto deadline = deadlineAfter(timeout);
    const std::array handles{console.wake, console.input};
    std::string out;
    bool early = false; // woken or resized
    while (out.size() < readLimit) {
        // Once something came, only what is there already.
        const int wait = out.empty() && !early ? remainingMs(deadline) : 0;
        const DWORD result =
            WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, static_cast<DWORD>(wait));
        if (result == WAIT_TIMEOUT) {
            if (wait == 0) break;
            continue; // the deadline is further away than one wait can be, or just here
        }
        if (result == WAIT_OBJECT_0)
            early = true;
        else if (result == WAIT_OBJECT_0 + 1)
            early |= takeEvents(out, highSurrogate);
        else
            throw std::runtime_error{"the terminal is gone"};
    }
    return out;
}

#else

constexpr std::array fatalSignals = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGFPE};

struct TtyState {
    int tty = -1;
    std::array<int, 2> wake = {-1, -1}; ///< a pipe: wake() and SIGWINCH's handler write to it, so poll() can't miss one
    termios mode{};
    std::array<struct sigaction, fatalSignals.size()> previous{};
    struct sigaction previousResize{};
};
TtyState tty;

bool writeOut(std::string_view bytes) {
    while (!bytes.empty()) {
        const ssize_t written = ::write(tty.tty, bytes.data(), bytes.size());
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return false;
        bytes.remove_prefix(static_cast<std::size_t>(written));
    }
    return true;
}

// Also called by the signal handler: only async-signal-safe functions.
void giveBack() {
    if (!taken.exchange(false)) return;
    writeOut(leaveSequence);
    tcsetattr(tty.tty, TCSAFLUSH, &tty.mode); // drops unread input: mouse reports would be typed into the shell
    if (const LastWords* words = currentWords.load()) writeOut({words->text.data(), words->size});
}

void onFatalSignal(int number) {
    const int savedError = errno;
    giveBack();
    // What would have happened without us happens when this returns and the signal is let through again.
    for (std::size_t i = 0; i < fatalSignals.size(); ++i)
        if (fatalSignals[i] == number) sigaction(number, &tty.previous[i], nullptr);
    raise(number);
    errno = savedError;
}

// Also called by the signal handler.
void wakeInput() {
    const int savedError = errno;
    const char byte = 0;
    [[maybe_unused]] const ssize_t written = ::write(tty.wake[1], &byte, 1); // full: a wake-up is waiting already
    errno = savedError;
}

void onResizeSignal(int) { wakeInput(); }

void closeDescriptors() {
    for (const int fd : {tty.tty, tty.wake[0], tty.wake[1]})
        if (fd >= 0) ::close(fd);
    tty = {};
}

void takeOver() {
    // By its real name where a standard stream has it: macOS can't poll() /dev/tty.
    std::string path = "/dev/tty";
    for (const int fd : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) {
        if (const char* name = ttyname(fd)) {
            path = name;
            break;
        }
    }
    tty.tty = ::open(path.c_str(), O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (tty.tty < 0 || tcgetattr(tty.tty, &tty.mode) != 0) {
        closeDescriptors();
        throw std::runtime_error{"no terminal: the process has no tty"};
    }
    bool ready = ::pipe(tty.wake.data()) == 0;
    for (const int fd : tty.wake)
        ready = ready && fcntl(fd, F_SETFL, O_NONBLOCK) == 0 && fcntl(fd, F_SETFD, FD_CLOEXEC) == 0;

    termios raw = tty.mode;
    cfmakeraw(&raw);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (!ready || tcsetattr(tty.tty, TCSAFLUSH, &raw) != 0) {
        closeDescriptors();
        throw std::runtime_error{"can't set the terminal up"};
    }

    taken = true;
    struct sigaction resize{};
    resize.sa_handler = onResizeSignal;
    resize.sa_flags = SA_RESTART;
    sigemptyset(&resize.sa_mask);
    sigaction(SIGWINCH, &resize, &tty.previousResize);
    struct sigaction fatal{};
    fatal.sa_handler = onFatalSignal;
    sigemptyset(&fatal.sa_mask);
    for (std::size_t i = 0; i < fatalSignals.size(); ++i) {
        sigaction(fatalSignals[i], nullptr, &tty.previous[i]);
        // One the process was started to ignore (nohup) stays ignored.
        if (tty.previous[i].sa_handler != SIG_IGN) sigaction(fatalSignals[i], &fatal, nullptr);
    }
}

void releaseTerminal() {
    giveBack();
    for (std::size_t i = 0; i < fatalSignals.size(); ++i)
        sigaction(fatalSignals[i], &tty.previous[i], nullptr);
    sigaction(SIGWINCH, &tty.previousResize, nullptr);
    closeDescriptors();
}

std::optional<std::pair<int, int>> queryScreenSize() {
    winsize size{};
    if (ioctl(tty.tty, TIOCGWINSZ, &size) != 0 || size.ws_col == 0 || size.ws_row == 0) return std::nullopt;
    return std::pair<int, int>{size.ws_col, size.ws_row};
}

std::string waitForInput(std::chrono::milliseconds timeout, char32_t&) {
    const auto deadline = deadlineAfter(timeout);
    std::string out;
    bool early = false; // woken or resized
    while (out.size() < readLimit) {
        std::array<pollfd, 2> fds{{{tty.tty, POLLIN, 0}, {tty.wake[0], POLLIN, 0}}};
        // Once something came, only what is there already.
        const int wait = out.empty() && !early ? remainingMs(deadline) : 0;
        const int result = ::poll(fds.data(), fds.size(), wait);
        if (result < 0 && errno == EINTR) continue;
        if (result < 0) throw std::runtime_error{"the terminal is gone"};
        if (result == 0) {
            if (wait == 0) break;
            continue; // the deadline is further away than one wait can be, or just here
        }
        std::array<char, 4096> bytes;
        if (fds[1].revents != 0) {
            early = true;
            while (::read(tty.wake[0], bytes.data(), bytes.size()) > 0) {}
        }
        if (fds[0].revents == 0) continue;
        const ssize_t count = ::read(tty.tty, bytes.data(), bytes.size());
        if (count > 0)
            out.append(bytes.data(), static_cast<std::size_t>(count));
        else if (count == 0 || (errno != EINTR && errno != EAGAIN)) {
            if (!out.empty()) break; // what came first; the next call finds the terminal gone again
            throw std::runtime_error{"the terminal is gone"};
        }
    }
    return out;
}

#endif

} // namespace

struct Screen::State {
    std::optional<Grid> shown;
    ColorDepth colors = colorDepth();
    std::pair<int, int> size{80, 24}; ///< at the last present(), and when the terminal doesn't tell
    char32_t highSurrogate = 0;
};

Screen::Screen() : m_state{std::make_unique<State>()} {
    if (taken) throw std::runtime_error{"the terminal is taken already"};
    takeOver();
    previousTerminate = std::set_terminate(onTerminate);
    coverExit();
    writeOut(enterSequence);
    m_state->size = size();
}

void setLastWords(std::string_view text) {
    if (text.empty()) {
        currentWords = nullptr;
        return;
    }
    LastWords& next = currentWords.load() == lastWords.data() ? lastWords[1] : lastWords[0];
    next.size = std::min(text.size(), next.text.size());
    std::ranges::copy(text.substr(0, next.size), next.text.begin());
    currentWords = &next;
}

Screen::~Screen() {
    setLastWords({}); // it ends as it should
    std::set_terminate(previousTerminate);
    releaseTerminal();
}

std::pair<int, int> Screen::size() const {
    const auto [columns, rows] = queryScreenSize().value_or(m_state->size);
    return {std::max(1, columns), std::max(1, rows)};
}

void Screen::present(const Grid& next) {
#if defined(_WIN32)
    const std::unique_lock lock{consoleMutex};
#endif
    if (!taken) return; // given back by a handler: the process is ending
    // A terminal moves and cuts its lines when it is resized, so what it shows is unknown then.
    if (const auto now = size(); now != m_state->size) {
        m_state->size = now;
        m_state->shown.reset();
    }
    const std::string bytes = encodeFrame(m_state->shown, next, m_state->colors);
    if (bytes.empty()) return;
    if (writeOut(bytes))
        m_state->shown = next;
    else
        m_state->shown.reset();
}

void Screen::send(std::string_view sequence) {
#if defined(_WIN32)
    const std::unique_lock lock{consoleMutex};
#endif
    if (taken) writeOut(sequence);
}

void Screen::wake() { wakeInput(); }

void Screen::invalidate() { m_state->shown.reset(); }

std::string Screen::read(std::chrono::milliseconds timeout) { return waitForInput(timeout, m_state->highSurrogate); }

} // namespace imlui::terminal
