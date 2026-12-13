// The terminal the program was started in, as the Engine's window (imlui.platform.window): a frame is drawn by the app's
// skin as always, read as cells (imlui.features.terminal.cell_renderer) and sent to the terminal (imlui.features.terminal.screen), which sends back the
// keys and the mouse (imlui.features.terminal.input). One cell is cellWidth x cellHeight dp, so the app's size is the terminal's.
module;

#include "imgui.h"
#include "imgui_internal.h" // who claimed a shortcut

export module imlui.features.terminal.window;

import std;

import imlui.log;
import imlui.platform.clipboard;
import imlui.platform.os_services;
import imlui.platform.window;
import imlui.features.terminal.cell_font;
import imlui.features.terminal.cell_renderer;
import imlui.features.terminal.cells;
import imlui.features.terminal.input;
import imlui.features.terminal.screen;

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
    /// every program in a terminal. An app whose script failed can be left that way too.
    bool waitEvents(double seconds) override;
    void wake() override;

    void beginFrame() override;
    void draw(float r, float g, float b) override;
    void present() override;

    [[nodiscard]] std::pair<int, int> size() const override;
    [[nodiscard]] std::pair<int, int> framebufferSize() const override { return size(); }
    void setTitle(const std::string& title) override;

private:
    /// What nextEvents() waits for when the parser holds back the start of a sequence, which may be the Escape key.
    static constexpr std::chrono::milliseconds quiet{20};
    /// An animation asks for a frame after every frame, and nothing else paces them (a window's waits for the display).
    static constexpr std::chrono::milliseconds frameInterval{33};

    std::mutex m_wakeMutex; ///< wake() against destroy(), which ends the screen
    std::unique_ptr<Screen> m_screen;
    InputParser m_parser;
    Grid m_grid{80, 24};
    std::pair<int, int> m_cells{80, 24};
    std::chrono::steady_clock::time_point m_lastFrame = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point m_presented;
    std::string m_title;
    std::uint64_t m_nextTexture = 1;
    bool m_context = false;
    bool m_drawn = false; ///< the frame is in m_grid: draw() leaves some out
    bool m_shouldClose = false;
};

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

namespace {

/// The open screen, for the clipboard's functions, which have no `this`. Main thread only.
Screen* clipboardScreen = nullptr;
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
/// `shortcut("Ctrl+C", ...)`. After the frame, when all of them have spoken.
bool unclaimedInterrupt() {
    constexpr ImGuiKeyChord interrupt = ImGuiMod_Ctrl | ImGuiKey_C;
    return ImGui::IsKeyChordPressed(interrupt) && !ImGui::GetIO().WantTextInput &&
           ImGui::GetShortcutRoutingData(interrupt)->RoutingCurr == ImGuiKeyOwner_NoOwner;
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

bool TerminalWindow::waitEvents(double seconds) {
    using namespace std::chrono;
    if (!m_screen) return false;
    // Keys wait for their frames (a press and its release are two): those run at once, and draw() leaves most of them
    // out. Paced as the others, a held key's repeats would pile up and go on after it is let go.
    const bool queued = inputQueued();
    const auto paced = queued ? 0ms : duration_cast<milliseconds>(m_presented + frameInterval - steady_clock::now());
    milliseconds wait = std::max(paced, 0ms);
    if (queued)
        wait = 0ms;
    else if (std::isinf(seconds) || seconds > 3600.0)
        wait = milliseconds::max();
    else
        wait = std::max(wait, milliseconds{static_cast<int>(std::max(seconds, 0.0) * 1000.0)});
    if (m_parser.pending()) wait = std::min(wait, quiet);
    bool input = queued;
    try {
        const std::string bytes = m_screen->read(wait);
        const auto events = bytes.empty() && m_parser.pending() ? m_parser.flush() : m_parser.feed(bytes);
        for (const Event& event : events)
            sendToImGui(event);
        input = input || !events.empty();
    } catch (const std::exception& e) { // its window closed
        imlui::log::warn("terminal: {}", e.what());
        m_shouldClose = true;
        return false;
    }
    if (const std::pair<int, int> now = m_screen->size(); now != m_cells) {
        m_cells = now;
        m_grid = Grid{now.first, now.second};
        input = true;
    }
    return input;
}

std::pair<int, int> TerminalWindow::size() const {
    return {m_cells.first * static_cast<int>(cellWidth), m_cells.second * static_cast<int>(cellHeight)};
}

void TerminalWindow::beginFrame() {
    ImGuiIO& io = ImGui::GetIO();
    const auto [w, h] = size();
    io.DisplaySize = {static_cast<float>(w), static_cast<float>(h)};
    const auto now = std::chrono::steady_clock::now();
    io.DeltaTime = std::max(std::chrono::duration<float>(now - std::exchange(m_lastFrame, now)).count(), 1e-4f);
    ImGui::NewFrame();
}

void TerminalWindow::draw(float r, float g, float b) {
    ImGui::Render();
    if (unclaimedInterrupt()) m_shouldClose = true;
    // The terminal gets no more pictures than its pace while more input waits; the one after the last event is drawn.
    m_drawn = !inputQueued() || std::chrono::steady_clock::now() - m_presented >= frameInterval;
    if (m_drawn) drawCells(*ImGui::GetDrawData(), m_grid, Rgb{toByte(r), toByte(g), toByte(b)});
    updateTextures(m_nextTexture);
}

void TerminalWindow::present() {
    if (!m_drawn) return;
    if (m_screen) m_screen->present(m_grid);
    m_presented = std::chrono::steady_clock::now();
}

void TerminalWindow::setTitle(const std::string& title) {
    m_title = title;
    if (!m_screen) return;
    std::string plain = title;
    std::erase_if(plain, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
    m_screen->send("\x1b]2;" + plain + "\x07");
}

} // namespace imlui::terminal
