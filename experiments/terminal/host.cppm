// Runs a Lua app in the terminal, or through a script of input without one (a "dump": the tests and the docs).
export module terminal.host;

import std;
import imgui;
import imlui.resources;
import imlui.runtime.frame_request;
import imlui.testing.headless_frame;
import terminal.cell_font;
import terminal.cell_renderer;
import terminal.cells;
import terminal.input;
import terminal.screen;

export namespace terminal {

/// The app: frames of a script's root drawn into a grid.
class App {
public:
    /// Loads `main.lua` of `folder`. Throws std::runtime_error with the script's error.
    App(const std::filesystem::path& folder, int columns, int rows);
    App(const App&) = delete; // the frame keeps a reference to the grid
    App& operator=(const App&) = delete;

    /// One frame `seconds` after the last; returns its cells.
    const Grid& frame(float seconds);
    void resize(int columns, int rows);
    [[nodiscard]] const Grid& grid() const { return m_grid; }

private:
    Grid m_grid; ///< first: the frame draws into it
    imlui::testing::HeadlessFrame m_frame;
};

/// Runs the app in this process's terminal until Ctrl+Q or Ctrl+C.
int runInTerminal(const std::filesystem::path& folder);

} // namespace terminal

module :private;

namespace terminal {

namespace {

imlui::testing::HeadlessFrame::Options hostOptions(int columns, int rows, Grid& grid) {
    imlui::testing::HeadlessFrame::Options o;
    o.width = static_cast<float>(columns) * cellWidth;
    o.height = static_cast<float>(rows) * cellHeight;
    o.builtins = true;
    o.rootWindow = false;
    o.overlays = true;
    o.textureBackend = true;
    // Here the frame's textures are all still alive; after renderFrame the replaced ones are gone.
    o.afterRender = [&grid] { drawCells(*ImGui::GetDrawData(), grid); };
    return o;
}

} // namespace

App::App(const std::filesystem::path& folder, int columns, int rows)
    : m_grid{columns, rows}, m_frame{hostOptions(columns, rows, m_grid)} {
    useCellFonts();
    std::ifstream in{folder / "main.lua", std::ios::binary};
    if (!in) throw std::runtime_error{"can't read " + (folder / "main.lua").string()};
    const std::string script{std::istreambuf_iterator<char>{in}, {}};
    if (const std::string error = m_frame.run("root = (function()\n" + script + "\nend)()"); !error.empty())
        throw std::runtime_error{error};
}

void App::resize(int columns, int rows) {
    m_frame.setSize(static_cast<float>(columns) * cellWidth, static_cast<float>(rows) * cellHeight);
    m_grid = Grid{columns, rows};
}

const Grid& App::frame(float seconds) {
    // The harness steps its clock 1/60 s a frame; what passed beyond that is idle time.
    if (const double idle = static_cast<double>(seconds) - static_cast<double>(m_frame.deltaTime()); idle > 0)
        m_frame.advanceTime(idle);
    m_frame.renderFrame("root");
    return m_grid;
}

int runInTerminal(const std::filesystem::path& folder) {
    Screen screen;
    auto [columns, rows] = screen.size();
    App app{folder, columns, rows};
    InputParser parser;
    auto last = std::chrono::steady_clock::now();
    for (;;) {
        const auto now = std::chrono::steady_clock::now();
        screen.present(app.frame(std::chrono::duration<float>(now - last).count()));
        last = now;
        const double due = std::min(imlui::secondsUntilFrame(), 1.0);
        const auto wait = std::chrono::milliseconds{std::max(16, static_cast<int>(due * 1000.0))};
        std::vector<Event> events = parser.feed(screen.read(wait));
        if (events.empty() && parser.pending()) events = parser.flush();
        for (const Event& e : events) {
            if (const auto* key = std::get_if<KeyEvent>(&e);
                key && key->mods.ctrl && (key->key == ImGuiKey_Q || key->key == ImGuiKey_C))
                return 0;
            sendToImGui(e);
        }
        if (const auto [c, r] = screen.size(); c != columns || r != rows) {
            columns = c, rows = r;
            app.resize(c, r);
            screen.invalidate();
        }
    }
}

} // namespace terminal
