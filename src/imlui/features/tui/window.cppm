// The terminal the program was started in, as the Engine's window (imlui.platform.window): a frame is drawn by the app's
// skin as always, read as cells (imlui.features.tui.cell_renderer) and sent to the terminal (imlui.features.tui.screen), which sends back the
// keys and the mouse (imlui.features.tui.input). One cell is cellWidth x cellHeight dp, so the app's size is the terminal's.
module;

#include "imgui.h"
#include "imgui_internal.h" // who claimed a shortcut

export module imlui.features.tui.window;

import std;

import imlui.log;
import imlui.platform.clipboard;
import imlui.platform.os_services;
import imlui.platform.window;
import imlui.features.tui.cell_font;
import imlui.features.tui.cell_renderer;
import imlui.features.tui.cells;
import imlui.features.tui.input;
import imlui.features.tui.screen;

export namespace imlui::terminal {

class TerminalWindow final : public imlui::platform::Window {
public:
    TerminalWindow() = default;
    ~TerminalWindow() override;

    bool create(const Config& cfg) override;
    /// Takes the terminal over; false (and logs why) when the process has none.
    bool open(imlui::platform::GraphicsApi requested) override;
    void destroy() override;
    [[nodiscard]] std::string rendererDescription() const override { return m_screen ? "a terminal" : ""; }

    [[nodiscard]] bool shouldClose() const override { return m_shouldClose; }
    void requestClose() override { m_shouldClose = true; }

    /// Ctrl+C is a key like any other, unless nothing in the app wants it: then it closes the app (draw()), as it ends
    /// every program in a terminal. An app whose script failed can be left that way too. (Not a watched one: the
    /// watch gets the person's, and a test's isn't meant for it.)
    Received waitEvents(double seconds) override;
    void wake() override;

    void setDocking(bool on) override { m_docking = on; }
    void beginFrame() override;
    void draw(float r, float g, float b) override;
    void present() override;

    [[nodiscard]] std::pair<int, int> size() const override;
    [[nodiscard]] std::pair<int, int> framebufferSize() const override { return size(); }
    void setTitle(const std::string& title) override;

private:
    /// An animation asks for a frame after every frame, and nothing else paces them (a window's waits for the display).
    static constexpr std::chrono::milliseconds frameInterval{33};

    std::mutex m_wakeMutex; ///< wake() against destroy(), which ends the screen
    std::unique_ptr<Screen> m_screen;
    TimedInput m_input;
    EventQueue m_events;
    Grid m_grid{80, 24};                 ///< the app's picture
    std::pair<int, int> m_cells{80, 24}; ///< the terminal's size
    std::chrono::steady_clock::time_point m_lastFrame = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point m_presented;
    std::string m_title;
    bool m_titleSent = false; ///< `m_title` is what the terminal was last sent: the same again isn't (a frame sets it)
    std::uint64_t m_nextTexture = 1;
    bool m_context = false;
    bool m_docking = false;
    bool m_drawn = false; ///< the frame is in m_grid: draw() leaves some out
    bool m_shouldClose = false;
};

/// CharacterScreen::watch.
void watchTerminal(imlui::platform::CharacterWatch* watch);

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

namespace {

/// The open screen, for the clipboard's functions, which have no `this`. Main thread only.
Screen* clipboardScreen = nullptr;
imlui::platform::CharacterWatch* watched = nullptr; ///< who watches the window (watchTerminal()), if anyone
/// What the app copied last. A terminal doesn't let a program read the clipboard: what the user pastes arrives as text.
std::string copied;

std::string base64(std::string_view bytes) {
    constexpr std::string_view digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::string_view part = bytes.substr(i, 3);
        std::uint32_t v = 0;
        for (std::size_t k = 0; k < 3; ++k)
            v = v << 8 | (k < part.size() ? static_cast<unsigned char>(part[k]) : 0u);
        for (std::size_t k = 0; k < 4; ++k)
            out += k <= part.size() ? digits[v >> (18 - 6 * k) & 63] : '=';
    }
    return out;
}

imlui::platform::OsServices terminalServices() {
    return {.clipboardText = [] { return copied; },
            .setClipboardText =
                [](const std::string& text) {
                    copied = text;
                    // OSC 52: the terminal puts it on the system's clipboard, where it allows that.
                    if (clipboardScreen) clipboardScreen->send("\x1b]52;c;" + base64(text) + "\x07");
                    return true;
                },
            .hasClipboardText = [] { return !copied.empty(); }};
}

/// Whether Ctrl+C was pressed on this frame and nothing took it: no text field, no selected text to copy, no
/// `Shortcut { "Ctrl+C", ... }`. After the frame, when all of them have spoken.
bool unclaimedInterrupt() {
    constexpr ImGuiKeyChord interrupt = ImGuiMod_Ctrl | ImGuiKey_C;
    return ImGui::IsKeyChordPressed(interrupt) && !ImGui::GetIO().WantTextInput &&
           ImGui::GetShortcutRoutingData(interrupt)->RoutingCurr == ImGuiKeyOwner_NoOwner;
}

/// Whether the app gets what the person did: who watches the window may keep it.
bool reachesApp(const Event& event) {
    using Input = imlui::platform::CharacterInput;
    if (!watched || !watched->input) return true;
    Input input;
    const auto held = [&input](const Mods& mods) {
        input.ctrl = mods.ctrl;
        input.shift = mods.shift;
        input.alt = mods.alt;
    };
    if (const auto* key = std::get_if<KeyEvent>(&event)) {
        input.what = ImGui::GetKeyName(key->key);
        held(key->mods);
    } else if (const auto* text = std::get_if<TextEvent>(&event)) {
        input.kind = Input::Kind::Text;
        input.what = text->text;
    } else if (const auto* mouse = std::get_if<MouseEvent>(&event)) {
        input.kind = Input::Kind::Pointer;
        held(mouse->mods);
    }
    return watched->input(input);
}

/// The top left of `picture`, as a terminal of another size shows it.
Grid cropped(const Grid& picture, std::pair<int, int> size) {
    Grid out{size.first, size.second};
    for (int y = 0; y < std::min(out.rows(), picture.rows()); ++y) {
        for (int x = 0; x < std::min(out.columns(), picture.columns()); ++x)
            out.at(x, y) = picture.at(x, y);
        // The left half of a wide character alone.
        if (const int x = out.columns(); x > 0 && picture.contains(x, y) && picture.at(x, y).ch == 0)
            out.at(x - 1, y).ch = U' ';
    }
    if (picture.cursor && out.contains(picture.cursor->first, picture.cursor->second)) out.cursor = picture.cursor;
    return out;
}

/// What a renderer backend does with the frame's textures: nothing is drawn from them after the cells are read, so each
/// is only marked as made, updated or destroyed.
void updateTextures(std::uint64_t& next) {
    for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) {
        if (texture->Status == ImTextureStatus_WantCreate) {
            texture->SetTexID(static_cast<ImTextureID>(next++));
            texture->SetStatus(ImTextureStatus_OK);
        } else if (texture->Status == ImTextureStatus_WantUpdates) {
            texture->SetStatus(ImTextureStatus_OK);
        } else if (texture->Status == ImTextureStatus_WantDestroy && texture->UnusedFrames > 0) {
            texture->SetTexID(ImTextureID_Invalid);
            texture->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

std::uint8_t toByte(float v) { return static_cast<std::uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); }

} // namespace

void watchTerminal(imlui::platform::CharacterWatch* watch) { watched = watch; }

TerminalWindow::~TerminalWindow() { destroy(); }

bool TerminalWindow::create(const Config& cfg) {
    m_title = cfg.title;
    m_shouldClose = false;
    ImGui::CreateContext();
    m_context = true;
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr; // the layout is the script's
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    useCellFonts();
    imlui::platform::setOsServices(terminalServices());
    return true;
}

bool TerminalWindow::open(imlui::platform::GraphicsApi) {
    imlui::platform::useClipboard();
    try {
        auto screen = std::make_unique<Screen>();
        m_cells = screen->size();
        const std::scoped_lock lock{m_wakeMutex};
        m_screen = std::move(screen);
    } catch (const std::exception& e) {
        imlui::log::error("terminal: {}", e.what());
        return false;
    }
    // Until destroy(): a line written over the app's picture would break it.
    imlui::log::holdConsole(true);
    clipboardScreen = m_screen.get();
    m_grid = Grid{m_cells.first, m_cells.second};
    m_titleSent = false; // a terminal just opened has another's
    setTitle(m_title);
    return true;
}

void TerminalWindow::destroy() {
    clipboardScreen = nullptr;
    {
        const std::scoped_lock lock{m_wakeMutex};
        m_screen.reset();
    }
    imlui::log::holdConsole(false);
    if (!std::exchange(m_context, false)) return;
    imlui::platform::setOsServices({});
    for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) { // as a renderer's shutdown
        texture->SetTexID(ImTextureID_Invalid);
        texture->SetStatus(ImTextureStatus_Destroyed);
    }
    ImGui::DestroyContext();
}

void TerminalWindow::wake() {
    const std::scoped_lock lock{m_wakeMutex};
    if (m_screen) m_screen->wake();
}

imlui::platform::Window::Received TerminalWindow::waitEvents(double seconds) {
    using namespace std::chrono;
    if (!m_screen) return Received::Nothing;
    // Keys wait for their frames (a press and its release are two): those run at once, and draw() leaves most of them
    // out. Paced as the others, a held key's repeats would pile up and go on after it is let go.
    const bool queued = m_events.waiting();
    const auto paced = duration_cast<milliseconds>(m_presented + frameInterval - steady_clock::now());
    milliseconds wait = std::max(paced, milliseconds::zero());
    if (queued)
        wait = milliseconds::zero();
    else if (std::isinf(seconds) || seconds > 3600.0)
        wait = milliseconds::max();
    else
        wait = std::max(wait, milliseconds{static_cast<int>(std::max(seconds, 0.0) * 1000.0)});
    wait = std::min(wait, m_input.patience(steady_clock::now()));
    bool input = queued;
    bool hover = false;
    try {
        const std::string bytes = m_screen->read(wait);
        const auto now = steady_clock::now();
        std::vector<Event> events = m_input.take(bytes, now);
        std::erase_if(events, [](const Event& event) { return !reachesApp(event); });
        // Only pointer motion with no button held (a drag's motion is input): fewer frames after it (Received::Hover).
        const bool moves = std::ranges::all_of(events, [](const Event& event) {
            const auto* mouse = std::get_if<MouseEvent>(&event);
            return mouse && mouse->kind == MouseKind::Move;
        });
        if (moves && !events.empty() && !(ImGui::GetCurrentContext() && ImGui::IsAnyMouseDown()))
            hover = true;
        else
            input = input || !events.empty();
        m_events.add(std::move(events), now);
        m_events.send();
    } catch (const std::exception& e) { // its window closed
        imlui::log::warn("terminal: {}", e.what());
        m_shouldClose = true;
        return Received::Nothing;
    }
    if (const std::pair<int, int> now = m_screen->size(); now != m_cells) {
        m_cells = now;
        input = true;
    }
    return input ? Received::Input : hover ? Received::Hover : Received::Nothing;
}

std::pair<int, int> TerminalWindow::size() const {
    if (watched && watched->width > 0 && watched->height > 0) return {watched->width, watched->height};
    return {m_cells.first * static_cast<int>(cellWidth), m_cells.second * static_cast<int>(cellHeight)};
}

void TerminalWindow::beginFrame() {
    ImGuiIO& io = ImGui::GetIO();
    const auto [w, h] = size();
    io.DisplaySize = {static_cast<float>(w), static_cast<float>(h)};
    if (watched) {
        watched->shownWidth = std::min(w, m_cells.first * static_cast<int>(cellWidth));
        watched->shownHeight = std::min(h, m_cells.second * static_cast<int>(cellHeight));
    }
    const auto now = std::chrono::steady_clock::now();
    io.DeltaTime = std::max(std::chrono::duration<float>(now - std::exchange(m_lastFrame, now)).count(), 1e-4f);
    // Between two frames, and not at the second one, where ImGui asserts: that one waits.
    if (!m_docking)
        io.ConfigFlags &= ~ImGuiConfigFlags_DockingEnable;
    else if (ImGui::GetFrameCount() != 1)
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ImGui::NewFrame();
}

void TerminalWindow::draw(float r, float g, float b) {
    ImGui::Render();
    if (!watched && unclaimedInterrupt()) m_shouldClose = true;
    if (watched && watched->drawn) watched->drawn();
    // The terminal gets no more pictures than its pace while more input waits; the one after the last event is drawn.
    m_drawn = !m_events.waiting() || std::chrono::steady_clock::now() - m_presented >= frameInterval;
    if (m_drawn) {
        const auto [w, h] = size();
        const int columns = w / static_cast<int>(cellWidth), rows = h / static_cast<int>(cellHeight);
        if (m_grid.columns() != columns || m_grid.rows() != rows) m_grid = Grid{columns, rows};
        drawCells(*ImGui::GetDrawData(), m_grid, Rgb{toByte(r), toByte(g), toByte(b)});
    }
    updateTextures(m_nextTexture);
}

void TerminalWindow::present() {
    if (!m_drawn) return;
    if (m_screen) {
        const bool fits = std::pair{m_grid.columns(), m_grid.rows()} == m_cells;
        m_screen->present(fits ? m_grid : cropped(m_grid, m_cells));
    }
    m_presented = std::chrono::steady_clock::now();
}

void TerminalWindow::setTitle(const std::string& title) {
    const bool sent = m_titleSent && title == m_title;
    m_title = title;
    if (!m_screen || sent) return;
    m_screen->send("\x1b]2;" + titleText(title) + "\x07");
    m_titleSent = true;
}

} // namespace imlui::terminal
