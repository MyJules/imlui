// The demo: imlui_terminal_demo [folder]           in this terminal
//           imlui_terminal_demo --dump [folder]    one settled picture as text, 80 x 24, without a terminal
import std;
import terminal.host;
import terminal.cells;

int main(int argc, char** argv) {
    std::filesystem::path folder = IMLUI_TERMINAL_APP_DIR;
    bool dump = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view{argv[i]} == "--dump") dump = true;
        else folder = argv[i];
    }
    try {
        if (!dump) return terminal::runInTerminal(folder);
        terminal::App app{folder, 80, 24};
        for (int i = 0; i < 30; ++i) app.frame(0.016f);
        std::print("{}", app.grid().text());
        return 0;
    } catch (const std::exception& e) {
        std::println(std::cerr, "{}", e.what());
        return 1;
    }
}
