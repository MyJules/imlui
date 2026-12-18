// Runs a Lua app into a grid of cells, without a terminal: the pictures and the skin's tests.
export module imlui.tests.terminal.host;

import std;
import imgui;
import imlui.features.linked;
import imlui.resources;
import imlui.runtime.main_thread;
import imlui.testing.headless_frame;
import imlui.testing.watch_overlay;
import imlui.theme.theme;
import imlui.theme.theme_for;
import imlui.features.tui.cell_font;
import imlui.features.tui.cell_renderer;
import imlui.features.tui.cells;
import imlui.features.tui.linked;

export namespace imlui::terminal {

/// The app: frames of a script's root drawn into a grid. Its scripts also have the UI tests' overlay, UiTestOverlay.
class App {
public:
    /// Loads `main.lua` of `folder`. Throws std::runtime_error with the script's error.
    App(const std::filesystem::path& folder, int columns, int rows);
    App(const App&) = delete; // the frame keeps a reference to the grid
    App& operator=(const App&) = delete;

    /// One frame `seconds` after the last; returns its cells.
    const Grid& frame(float seconds);
    void resize(int columns, int rows);
    /// Runs Lua code where the script's names are. Throws std::runtime_error with its error.
    void run(std::string_view code);
    [[nodiscard]] const Grid& grid() const { return m_grid; }
    /// Whether the elements are told they draw in cells (Frame::characters(), on from the start): off, they draw as
    /// in a window, what the terminal skin does there (and the cells show what they can of it).
    void setCharacters(bool on);

private:
    Grid m_grid; ///< first: the frame draws into it
    imlui::testing::HeadlessFrame m_frame;
};

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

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
    // On where the program has the docking: there is no window for ApplicationWindow { docking = true } to tell.
    if (linkedFeature("docking")) ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    m_frame.renderer().setCharacters(true);
    m_frame.registerType<imlui::testing::WatchOverlay>("UiTestOverlay"); // what the UI tests' --watch draws
    imlui::setDefaultDesign(std::string{linkedBackend.design}); // as the Engine does with the backend it starts
    imlui::setTheme(imlui::defaultTheme());
    imlui::applyPendingTheme();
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

void App::setCharacters(bool on) { m_frame.renderer().setCharacters(on); }

void App::run(std::string_view code) {
    if (const std::string error = m_frame.run(code); !error.empty()) throw std::runtime_error{error};
}

const Grid& App::frame(float seconds) {
    imlui::runPosted(); // what worker threads are done with, as the Engine's loop runs it between frames
    // The harness steps its clock 1/60 s a frame; what passed beyond that is idle time.
    if (const double idle = static_cast<double>(seconds) - static_cast<double>(m_frame.deltaTime()); idle > 0)
        m_frame.advanceTime(idle);
    m_frame.renderFrame("root");
    return m_grid;
}

} // namespace imlui::terminal
