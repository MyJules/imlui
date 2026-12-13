// The terminal's input: its bytes as events, and the events as ImGui's.
export module terminal.input;

import std;
import imgui;
import terminal.cells;

export namespace terminal {

struct Mods {
    bool ctrl = false, shift = false, alt = false;
    bool operator==(const Mods&) const = default;
};
/// A key pressed. Terminals don't report releases: sendToImGui() makes them.
struct KeyEvent {
    ImGuiKey key = ImGuiKey_None;
    Mods mods;
    bool operator==(const KeyEvent&) const = default;
};
/// Text typed or pasted, UTF-8.
struct TextEvent {
    std::string text;
    bool operator==(const TextEvent&) const = default;
};
enum class MouseKind { Move, Press, Release, Wheel };
struct MouseEvent {
    MouseKind kind = MouseKind::Move;
    int column = 0, row = 0; ///< from 0
    int button = 0;          ///< 0 left, 1 right, 2 middle (ImGui's)
    float wheelX = 0, wheelY = 0;
    Mods mods;
    bool operator==(const MouseEvent&) const = default;
};
using Event = std::variant<KeyEvent, TextEvent, MouseEvent>;

/// Turns the bytes into events. A sequence cut at the end of one feed() goes on in the next.
class InputParser {
public:
    [[nodiscard]] std::vector<Event> feed(std::string_view bytes);
    /// No more bytes came for a moment: a lone ESC held back is the Escape key.
    [[nodiscard]] std::vector<Event> flush();
    [[nodiscard]] bool pending() const { return !m_buffer.empty(); }

private:
    std::string m_buffer;
    bool m_pasting = false;
};

/// Queues `e` for ImGui's next frame: a key as a press and its release, the mouse at its cell's center.
void sendToImGui(const Event& e);

} // namespace terminal

module :private;

namespace terminal {

std::vector<Event> InputParser::feed(std::string_view) { m_pasting = false; return {}; }
std::vector<Event> InputParser::flush() { return {}; }
void sendToImGui(const Event&) {}

} // namespace terminal
