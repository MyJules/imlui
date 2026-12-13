// The program io_test runs in a pseudo console, to use a Screen for real:
//   echo              shows the size and what each read() returned, in hexadecimal, until a `q` comes
//   supervise <way>   runs itself as `<way>` in the same console, and tells whether the console is as before
//   end | exit | terminate | abort | crash | break    takes the terminal over and ends that way
//   wake              exits with 0 when wake() ends read() as it says
//   none              exits with 42 when there is no terminal
import std;
import imlui.features.terminal.cells;
import imlui.features.terminal.screen;
import imlui.tests.terminal.pseudo_console;

namespace terminal = imlui::terminal;

namespace {

void writeLine(terminal::Grid& grid, int row, std::string_view text) {
    for (int x = 0; x < grid.columns() && x < static_cast<int>(text.size()); ++x)
        grid.at(x, row).ch = static_cast<char32_t>(text[static_cast<std::size_t>(x)]);
}

int echo() {
    terminal::Screen screen;
    std::vector<std::string> inputs;
    for (;;) {
        const auto [columns, rows] = screen.size();
        terminal::Grid grid{columns, rows};
        writeLine(grid, 0, std::format("size={}x{};", columns, rows));
        grid.at(0, 1).ch = U'漢'; // a wide character, then a narrow one
        grid.at(1, 1).ch = 0;
        grid.at(2, 1).ch = U'é';
        // A row each: the console sends what changed only, so a row written over would come in pieces.
        for (int row = 2; row < rows && row - 2 < static_cast<int>(inputs.size()); ++row)
            writeLine(grid, row, inputs[static_cast<std::size_t>(row - 2)]);
        screen.present(grid);
        const auto before = std::chrono::steady_clock::now();
        // Long: the test's input and its resize must end it early.
        const std::string bytes = screen.read(std::chrono::seconds{30});
        if (std::chrono::steady_clock::now() - before > std::chrono::seconds{25}) return 3;
        if (bytes.empty()) continue;
        if (bytes == "q") return 0;
        std::string& input = inputs.emplace_back("<");
        for (const char c : bytes)
            input += std::format("{:02x}", static_cast<unsigned>(static_cast<unsigned char>(c)));
        input += ">";
    }
}

int wakes() {
    using namespace std::chrono_literals;
    terminal::Screen screen;
    const auto seconds = [&](std::chrono::milliseconds timeout) {
        const auto before = std::chrono::steady_clock::now();
        if (!screen.read(timeout).empty()) return 1000.0;
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count();
    };
    static_cast<void>(screen.read(100ms)); // what the console's start may send
    {
        const std::jthread other{[&] {
            std::this_thread::sleep_for(300ms);
            screen.wake();
        }};
        if (const double s = seconds(std::chrono::milliseconds::max()); s < 0.2 || s > 10) return 1; // under way
    }
    screen.wake();
    screen.wake();
    if (seconds(std::chrono::milliseconds::max()) > 5) return 2; // the next one
    if (seconds(300ms) < 0.2) return 3;                          // and only that one
    return 0;
}

int endAs(std::string_view way) {
    terminal::test::dieQuietly();
    const auto before = terminal::test::consoleSettings();
    terminal::Screen screen;
    if (terminal::test::consoleSettings() == before) return 7; // it changed nothing: the test would prove nothing
    screen.present(terminal::Grid{20, 5});
    if (way == "exit") std::exit(5);
    if (way == "terminate") std::terminate();
    if (way == "abort") std::abort();
    if (way == "crash") terminal::test::accessViolation();
    if (way == "break") {
        terminal::test::sendCtrlBreak();
        std::this_thread::sleep_for(std::chrono::seconds{20});
    }
    return way == "end" ? 4 : 6;
}

int withoutTerminal() {
    try {
        terminal::Screen screen;
    } catch (const std::runtime_error&) {
        return 42;
    }
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view way = argc > 1 ? argv[1] : "";
    if (way == "echo") return echo();
    if (way == "wake") return wakes();
    if (way == "none") return withoutTerminal();
    if (way != "supervise" || argc < 3) return endAs(way);
    const auto before = terminal::test::consoleSettings();
    const unsigned code = terminal::test::runInThisConsole(std::format("\"{}\" {}", argv[0], argv[2]));
    const bool same = terminal::test::consoleSettings() == before;
    terminal::test::writeToConsole(std::format("code={:x}; settings={};", code, same ? "same" : "changed"));
    return same ? 0 : 1;
}
