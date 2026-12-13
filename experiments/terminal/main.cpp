// The demo: imlui_terminal_demo [folder]           in this terminal
//           imlui_terminal_demo --dump [folder]    one settled picture as text, 80 x 24, without a terminal
// With --dump: --size 100x30, --play "Tab*2 Enter type:Ada" (terminal.dump), --html <file> (the picture in colors).
import std;
import terminal.host;
import terminal.cells;
import terminal.dump;

int main(int argc, char** argv) {
    std::filesystem::path folder = IMLUI_TERMINAL_APP_DIR, html;
    bool dump = false;
    int columns = 80, rows = 24;
    std::string steps;
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    try {
        for (std::size_t i = 0; i < args.size(); ++i) {
            const auto value = [&] {
                if (++i >= args.size()) throw std::runtime_error{std::format("{}: a value expected", args[i - 1])};
                return args[i];
            };
            if (args[i] == "--dump") {
                dump = true;
            } else if (args[i] == "--play") {
                steps = value();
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
        if (!dump) return terminal::runInTerminal(folder);
        terminal::App app{folder, columns, rows};
        for (int i = 0; i < 30; ++i)
            app.frame(0.016f);
        terminal::play(app, steps);
        std::print("{}", app.grid().text());
        if (!html.empty()) std::ofstream{html, std::ios::binary} << terminal::htmlOf(app.grid());
        return 0;
    } catch (const std::exception& e) {
        std::println(std::cerr, "{}", e.what());
        return 1;
    }
}
