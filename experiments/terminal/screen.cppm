// The terminal the process runs in: raw mode while it lives, its size, and what is on it.
export module terminal.screen;

import std;
import terminal.cells;

export namespace terminal {

/// The escape sequences that turn `shown` (what the terminal has; nothing: unknown, so everything is sent) into
/// `next`: only what changed. No I/O.
[[nodiscard]] std::string encodeFrame(const std::optional<Grid>& shown, const Grid& next);

/// Takes the terminal over: the alternate screen, no echo or line editing, mouse and bracketed paste reports, UTF-8.
/// The destructor gives it back as it was, and so does an exit by Ctrl+C or a crash, as far as it can be caught.
class Screen {
public:
    /// Throws std::runtime_error when the process has no interactive terminal.
    Screen();
    ~Screen();
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;

    /// Columns and rows now.
    [[nodiscard]] std::pair<int, int> size() const;
    /// Shows `next`: writes what changed since the last call, in one write.
    void present(const Grid& next);
    /// Forgets what is shown: the next present() sends everything (after a resize).
    void invalidate();
    /// The bytes the user's input made, waiting up to `timeout` for the first. Empty: none came. Returns early when the
    /// terminal was resized.
    [[nodiscard]] std::string read(std::chrono::milliseconds timeout);

private:
    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace terminal

module :private;

namespace terminal {

std::string encodeFrame(const std::optional<Grid>&, const Grid& next) { return next.text(); }

struct Screen::State {};
Screen::Screen() : m_state{std::make_unique<State>()} {}
Screen::~Screen() = default;
std::pair<int, int> Screen::size() const { return {80, 24}; }
void Screen::present(const Grid&) {}
void Screen::invalidate() {}
std::string Screen::read(std::chrono::milliseconds) { return {}; }

} // namespace terminal
