// imlui_terminal_dump [--size 100x30] [--play "Tab*2 Enter type:Ada"] [--run <file.lua>] [--html <file>] [folder]
// One settled picture of the app as text, 80 x 24 without --size, after the steps of --play (imlui.tests.terminal.dump)
// and the script of --run (docs/terminal.md), and in colors into --html's file.
import std;
import imlui.tests.terminal.host;
import imlui.features.tui.cells;
import imlui.tests.terminal.dump;

namespace terminal = imlui::terminal;

int main(int argc, char** argv) {
    std::filesystem::path folder = IMLUI_TERMINAL_APP_DIR, html, script;
    int columns = 80, rows = 24;
    std::string steps;
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    try {
        for (std::size_t i = 0; i < args.size(); ++i) {
            const auto value = [&] {
                if (++i >= args.size()) throw std::runtime_error{std::format("{}: a value expected", args[i - 1])};
                return args[i];
            };
            if (args[i] == "--play") {
                steps = value();
            } else if (args[i] == "--run") {
                script = value();
            } else if (args[i] == "--html") {
                html = value();
            } else if (args[i] == "--size") {
                std::istringstream in{std::string{value()}};
                char by = 0;
                if (!(in >> columns >> by >> rows) || columns < 1 || rows < 1)
                    throw std::runtime_error{"--size: <columns>x<rows> expected"};
            } else {
                folder = args[i];
            }
        }
        terminal::App app{folder, columns, rows};
        for (int i = 0; i < 30; ++i)
            app.frame(0.016f);
        terminal::play(app, steps);
        if (!script.empty()) {
            std::ifstream in{script, std::ios::binary};
            if (!in) throw std::runtime_error{"can't read " + script.string()};
            app.run(std::string{std::istreambuf_iterator<char>{in}, {}});
            for (int i = 0; i < 10; ++i)
                app.frame(0.016f);
        }
        std::print("{}", app.grid().text());
        if (!html.empty()) std::ofstream{html, std::ios::binary} << terminal::htmlOf(app.grid());
        return 0;
    } catch (const std::exception& e) {
        std::println(std::cerr, "{}", e.what());
        return 1;
    }
}
