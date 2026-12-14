// The terminal's input: its bytes as events, and the events as ImGui's.
export module imlui.features.tui.input;

import std;
import imgui;
import imlui.platform.injected_pointer;
import imlui.runtime.focus_request;
import imlui.features.tui.cells;

export namespace imlui::terminal {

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
    bool pasted = false; ///< never keys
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

/// Turns the bytes into events. A sequence cut at the end of one feed() goes on in the next. Characters typed in one
/// burst are one TextEvent, and so is a paste (up to 1 MiB; a longer one is several), its line ends "\n".
class InputParser {
public:
    [[nodiscard]] std::vector<Event> feed(std::string_view bytes);
    /// No more bytes came for a moment (some 20 ms): a lone ESC held back is the Escape key. Call it again after every
    /// such moment while pending(): the rest of a longer sequence, or the end of a paste, is given up after several.
    [[nodiscard]] std::vector<Event> flush();
    /// Whether bytes are held back.
    [[nodiscard]] bool pending() const { return !m_buffer.empty(); }

private:
    std::string m_buffer; ///< what isn't an event yet: the start of a sequence or a character, or a paste so far
    bool m_pasting = false;
    std::size_t m_searched = 0; ///< how much of a paste was searched for its end
    int m_quietFlushes = 0;     ///< flush() calls since the last byte
};

/// An InputParser on the clock. The terminal's bytes may come in pieces, and only a moment without any tells that no
/// more follow: a lone ESC is the Escape key then, and until then maybe the start of a mouse report.
class TimedInput {
public:
    using Time = std::chrono::steady_clock::time_point;
    static constexpr std::chrono::milliseconds quiet{20};

    /// The events of `bytes`, read at `now`; empty: nothing had come.
    [[nodiscard]] std::vector<Event> take(std::string_view bytes, Time now);
    /// How long to wait for bytes, at most, before take() is to know that none came: max() while nothing is held back.
    [[nodiscard]] std::chrono::milliseconds patience(Time now) const;

private:
    InputParser m_parser;
    Time m_quietSince; ///< the last byte, or the last flush() since
};

/// Queues `e` for ImGui: a key as a press and its release (a text of one character too, unless pasted), the mouse at
/// its cell's center. ImGui spreads what contradicts itself (a press and its release) over the next frames, so the app
/// must draw until inputQueued() is false, and some more to show the result.
void sendToImGui(const Event& e);

/// Whether ImGui still has events for its next frames.
[[nodiscard]] bool inputQueued();

/// The events on their way to ImGui. Characters typed faster than they are read come in one TextEvent, and are typed
/// here one after the other: each is a key (it may be a shortcut), and the next one waits until the app has had it, as
/// it may go elsewhere (`/` focuses a search field, what follows is typed there).
class EventQueue {
public:
    using Time = TimedInput::Time;
    /// More characters than this at once are text only, as a paste: a terminal without bracketed pastes sends one so,
    /// and its letters mustn't run the app's shortcuts. It is half a second of a held key (some 30 a second), more than
    /// a fast typist's lead on a slow app or connection.
    static constexpr std::size_t maxTyped = 16;

    /// Events read together, at `now`.
    void add(std::vector<Event> events, Time now);
    /// Gives ImGui what it is ready for. Before every frame.
    void send();
    /// Whether the app must draw frames for what is left, here or in ImGui.
    [[nodiscard]] bool waiting() const { return !m_events.empty() || inputQueued(); }

private:
    std::deque<Event> m_events;
    bool m_typed = false;    ///< the last one sent was a character typed
    std::size_t m_burst = 0; ///< how many characters came without a pause so far
    Time m_last;             ///< the last add()
};

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

namespace {

constexpr char escape = '\x1b';
constexpr std::string_view pasteEnd = "\x1b[201~";
/// A sequence longer than this is not one we know: it is skipped without keeping it.
constexpr std::size_t maxSequence = 64;
/// A paste is handed over in parts of this size: ImGui queues an event a character.
constexpr std::size_t maxPaste = 1024 * 1024;
/// How many quiet flush()es before the rest of a sequence (a slow connection may cut one) and the end of a paste are
/// given up.
constexpr int sequencePatience = 8, pastePatience = 200;

unsigned char byteAt(std::string_view bytes, std::size_t i) { return static_cast<unsigned char>(bytes[i]); }

/// The key `n` after `first`, in a range ImGui numbers in order (letters, digits, function keys).
ImGuiKey keyAfter(ImGuiKey first, int n) { return static_cast<ImGuiKey>(static_cast<int>(first) + n); }

/// The key that types the ASCII character `c`, as on a US keyboard: a terminal says which character was typed, not how.
KeyEvent typingKey(char c) {
    if (c >= 'a' && c <= 'z') return {keyAfter(ImGuiKey::ImGuiKey_A, c - 'a'), {}};
    if (c >= 'A' && c <= 'Z') return {keyAfter(ImGuiKey::ImGuiKey_A, c - 'A'), {.shift = true}};
    if (c >= '0' && c <= '9') return {keyAfter(ImGuiKey::ImGuiKey_0, c - '0'), {}};
    switch (c) {
    case ' ': return {ImGuiKey::ImGuiKey_Space, {}};
    case '\'': return {ImGuiKey::ImGuiKey_Apostrophe, {}};
    case ',': return {ImGuiKey::ImGuiKey_Comma, {}};
    case '-': return {ImGuiKey::ImGuiKey_Minus, {}};
    case '.': return {ImGuiKey::ImGuiKey_Period, {}};
    case '/': return {ImGuiKey::ImGuiKey_Slash, {}};
    case ';': return {ImGuiKey::ImGuiKey_Semicolon, {}};
    case '=': return {ImGuiKey::ImGuiKey_Equal, {}};
    case '[': return {ImGuiKey::ImGuiKey_LeftBracket, {}};
    case '\\': return {ImGuiKey::ImGuiKey_Backslash, {}};
    case ']': return {ImGuiKey::ImGuiKey_RightBracket, {}};
    case '`': return {ImGuiKey::ImGuiKey_GraveAccent, {}};
    default: break;
    }
    // With Shift: the second character of each pair is typed by the key of the first.
    constexpr std::string_view shifted = "`~1!2@3#4$5%6^7&8*9(0)-_=+[{]}\\|;:'\",<.>/?";
    for (std::size_t i = 1; i < shifted.size(); i += 2)
        if (shifted[i] == c) return {typingKey(shifted[i - 1]).key, {.shift = true}};
    return {};
}

/// The key of a control character.
KeyEvent controlKey(char c) {
    switch (c) {
    case '\0': return {ImGuiKey::ImGuiKey_Space, {.ctrl = true}};
    case '\b':
    case '\x7f': return {ImGuiKey::ImGuiKey_Backspace, {}};
    case '\t': return {ImGuiKey::ImGuiKey_Tab, {}};
    case '\r': return {ImGuiKey::ImGuiKey_Enter, {}};
    case escape: return {ImGuiKey::ImGuiKey_Escape, {}};
    case '\x1c': return {ImGuiKey::ImGuiKey_Backslash, {.ctrl = true}};
    case '\x1d': return {ImGuiKey::ImGuiKey_RightBracket, {.ctrl = true}};
    case '\x1e': return {ImGuiKey::ImGuiKey_6, {.ctrl = true}};
    case '\x1f': return {ImGuiKey::ImGuiKey_Slash, {.ctrl = true}};
    default: return {keyAfter(ImGuiKey::ImGuiKey_A, c - 1), {.ctrl = true}};
    }
}

/// The key of a sequence's last letter (`CSI A`, `SS3 P`).
ImGuiKey letterKey(char final) {
    switch (final) {
    case 'A': return ImGuiKey::ImGuiKey_UpArrow;
    case 'B': return ImGuiKey::ImGuiKey_DownArrow;
    case 'C': return ImGuiKey::ImGuiKey_RightArrow;
    case 'D': return ImGuiKey::ImGuiKey_LeftArrow;
    case 'F': return ImGuiKey::ImGuiKey_End;
    case 'H': return ImGuiKey::ImGuiKey_Home;
    case 'P':
    case 'Q':
    case 'R':
    case 'S': return keyAfter(ImGuiKey::ImGuiKey_F1, final - 'P');
    default: return ImGuiKey::ImGuiKey_None;
    }
}

/// The key of `CSI <number> ~`.
ImGuiKey numberKey(int number) {
    switch (number) {
    case 1:
    case 7: return ImGuiKey::ImGuiKey_Home;
    case 2: return ImGuiKey::ImGuiKey_Insert;
    case 3: return ImGuiKey::ImGuiKey_Delete;
    case 4:
    case 8: return ImGuiKey::ImGuiKey_End;
    case 5: return ImGuiKey::ImGuiKey_PageUp;
    case 6: return ImGuiKey::ImGuiKey_PageDown;
    default: break;
    }
    // F1 to F12 with the gaps the VT220's keyboard had.
    if (number >= 11 && number <= 15) return keyAfter(ImGuiKey::ImGuiKey_F1, number - 11);
    if (number >= 17 && number <= 21) return keyAfter(ImGuiKey::ImGuiKey_F6, number - 17);
    if (number >= 23 && number <= 24) return keyAfter(ImGuiKey::ImGuiKey_F11, number - 23);
    return ImGuiKey::ImGuiKey_None;
}

/// The modifiers of a key sequence's parameter: 1 + a bit each.
Mods keyMods(int parameter) {
    const int bits = parameter >= 2 && parameter <= 16 ? parameter - 1 : 0;
    return {.ctrl = (bits & 4) != 0, .shift = (bits & 1) != 0, .alt = (bits & 2) != 0};
}

/// `5;2` as numbers; -1 for one that isn't. Only the first few: no sequence we know has more.
struct Parameters {
    std::array<int, 3> values{-1, -1, -1};
    int count = 0;

    explicit Parameters(std::string_view text) {
        if (text.empty()) return;
        for (const auto part : std::views::split(text, ';')) {
            if (count < 3) {
                int value = 0;
                const auto [end, error] = std::from_chars(part.data(), part.data() + part.size(), value);
                if (error == std::errc{} && end == part.data() + part.size())
                    values[static_cast<std::size_t>(count)] = value;
            }
            ++count;
        }
    }
};

/// `CSI < code ; column ; row M`, or m for a release.
std::optional<MouseEvent> mouseEvent(const Parameters& p, bool release) {
    const auto [code, column, row] = p.values;
    if (p.count != 3 || code < 0 || column < 0 || row < 0) return std::nullopt;
    MouseEvent e;
    e.column = std::max(0, column - 1);
    e.row = std::max(0, row - 1);
    e.mods = {.ctrl = (code & 16) != 0, .shift = (code & 4) != 0, .alt = (code & 8) != 0};
    const int button = code & 3;
    if ((code & 128) != 0) { // the side buttons, back and forward
        if (button > 1) return std::nullopt;
        e.button = 3 + button;
    } else if ((code & 64) != 0) {
        if (release) return std::nullopt;
        e.kind = MouseKind::Wheel;
        // Up, down, left, right. ImGui's positive directions are up and left.
        (button < 2 ? e.wheelY : e.wheelX) = button % 2 == 0 ? 1.0f : -1.0f;
        return e;
    } else {
        e.button = button == 1 ? 2 : button == 2 ? 1 : 0;
    }
    if ((code & 32) != 0) return e.button = 0, e; // motion, whatever is held
    if (button == 3) return std::nullopt;
    e.kind = release ? MouseKind::Release : MouseKind::Press;
    return e;
}

/// The character at the start of `bytes`. `length` 0: cut. Not `valid`: `length` bytes that are none.
struct Utf8Start {
    std::size_t length = 1;
    bool valid = false;
};
Utf8Start utf8Start(std::string_view bytes) {
    const unsigned char lead = byteAt(bytes, 0);
    if (lead < 0x80) return {1, true};
    if (lead < 0xC2 || lead > 0xF4) return {1, false};
    const std::size_t length = lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    for (std::size_t i = 1; i < length; ++i) {
        if (i == bytes.size()) return {0, false};
        // The second byte also rules out long forms, surrogates and what is above U+10FFFF.
        const unsigned char low = i != 1 ? 0x80 : lead == 0xE0 ? 0xA0 : lead == 0xF0 ? 0x90 : 0x80;
        const unsigned char high = i != 1 ? 0xBF : lead == 0xED ? 0x9F : lead == 0xF4 ? 0x8F : 0xBF;
        if (byteAt(bytes, i) < low || byteAt(bytes, i) > high) return {i, false};
    }
    return {length, true};
}

/// Takes events from the start of the bytes. Every take function returns how many bytes it used; 0: the rest of what
/// starts there hasn't come.
class InputReader {
public:
    InputReader(std::vector<Event>& events, bool& pasting) : m_events{events}, m_pasting{pasting} {}

    std::size_t take(std::string_view bytes) {
        const char c = bytes[0];
        if (c == escape) return takeEscape(bytes);
        if (byteAt(bytes, 0) < 0x20 || c == '\x7f') return key(controlKey(c)), 1;
        const Utf8Start start = utf8Start(bytes);
        if (start.length != 0) text(start.valid ? bytes.substr(0, start.length) : "�");
        return start.length;
    }

private:
    void key(const KeyEvent& e) {
        if (e.key != ImGuiKey::ImGuiKey_None) add(e);
    }
    void add(const Event& e) {
        m_events.push_back(e);
        m_textOpen = false;
    }
    void altKey(KeyEvent e) {
        e.mods.alt = true;
        key(e);
    }
    void text(std::string_view bytes) {
        // U+0080 to U+009F: control characters in two bytes.
        if (bytes.size() == 2 && bytes[0] == '\xc2' && byteAt(bytes, 1) < 0xA0) return;
        if (!m_textOpen) m_events.emplace_back(TextEvent{});
        std::get<TextEvent>(m_events.back()).text += bytes;
        m_textOpen = true;
    }

    std::size_t takeEscape(std::string_view bytes) {
        if (bytes.size() < 2) return 0;
        const char c = bytes[1];
        switch (c) {
        case '[': return takeCsi(bytes);
        case 'O': return takeSs3(bytes);
        case ']':
        case 'P':
        case '^':
        case '_': return takeString(bytes);
        // The Escape key and then something else: some old terminals mean Alt by it, but here a mouse report follows
        // the key often.
        case escape: return key(controlKey(escape)), 1;
        default: break;
        }
        if (byteAt(bytes, 1) < 0x20 || c == '\x7f') return altKey(controlKey(c)), 2;
        if (byteAt(bytes, 1) < 0x80) return altKey(typingKey(c)), 2;
        const std::size_t length = utf8Start(bytes.substr(1)).length; // no key for it, and it isn't typing
        return length == 0 ? 0 : 1 + length;
    }

    std::size_t takeCsi(std::string_view bytes) {
        if (bytes.size() >= 3 && bytes[2] == '[') { // F1 to F5 on Linux's console
            if (bytes.size() < 4) return 0;
            if (bytes[3] >= 'A' && bytes[3] <= 'E')
                return key({keyAfter(ImGuiKey::ImGuiKey_F1, bytes[3] - 'A'), {}}), 4;
            return 3;
        }
        std::size_t end = 2;
        const auto skip = [&](char from, char to) {
            while (end < bytes.size() && bytes[end] >= from && bytes[end] <= to)
                ++end;
        };
        skip('0', '?');
        const std::string_view parameters = bytes.substr(2, end - 2);
        const std::size_t parametersEnd = end;
        skip(' ', '?'); // the intermediate characters; parameters after them are malformed, and skipped with it
        if (end == bytes.size()) return 0;
        const char final = bytes[end];
        if (final < '@' || final > '~') { // cut by something else, which is read on its own
            if (end == 2) altKey(typingKey('['));
            return end;
        }
        // A mouse report in the oldest form, three bytes after it, from a terminal without SGR ones: skipped.
        if (end == 2 && final == 'M') return bytes.size() >= 6 ? 6 : 0;
        if (end == parametersEnd) control(parameters, final);
        return end + 1;
    }

    /// A whole control sequence, without intermediate characters.
    void control(std::string_view parameters, char final) {
        if (parameters.starts_with('<')) {
            if (final == 'M' || final == 'm')
                if (const auto e = mouseEvent(Parameters{parameters.substr(1)}, final == 'm')) add(*e);
            return;
        }
        if (!parameters.empty() && parameters[0] > ';') return; // private ones: answers to what we never ask
        const Parameters p{parameters};
        const Mods mods = keyMods(p.values[1]);
        if (final == 'Z')
            key({ImGuiKey::ImGuiKey_Tab, {.ctrl = mods.ctrl, .shift = true, .alt = mods.alt}});
        else if (final == '~' && p.values[0] == 200)
            m_pasting = true, m_textOpen = false;
        else if (final == '~')
            key({numberKey(p.values[0]), mods});
        else
            key({letterKey(final), mods});
    }

    std::size_t takeSs3(std::string_view bytes) {
        // Old terminals put the modifiers before the letter: `SS3 5 P`.
        const std::size_t at = bytes.size() > 2 && bytes[2] >= '1' && bytes[2] <= '8' ? 3 : 2;
        if (bytes.size() <= at) return 0;
        const char final = bytes[at];
        if (final < '@' || final > '~') {
            if (at == 2) altKey(typingKey('O'));
            return at;
        }
        const Mods mods = at == 3 ? keyMods(bytes[2] - '0') : Mods{};
        key({final == 'M' ? ImGuiKey::ImGuiKey_KeypadEnter : letterKey(final), mods});
        return at + 1;
    }

    /// A string the terminal sends (an answer to a query we never make): up to BEL or `ESC \`.
    static std::size_t takeString(std::string_view bytes) {
        for (std::size_t i = 2; i < bytes.size(); ++i) {
            if (bytes[i] == '\a') return i + 1;
            if (bytes[i] != escape) continue;
            if (i + 1 == bytes.size()) return 0;
            return bytes[i + 1] == '\\' ? i + 2 : i; // another sequence cuts it
        }
        return 0;
    }

    std::vector<Event>& m_events;
    bool& m_pasting;
    bool m_textOpen = false; ///< the last event is text that the next character continues
};

/// A paste's text as the app gets it: terminals send a line end as CR; other control characters type nothing.
std::string pastedText(std::string_view bytes) {
    std::string out;
    out.reserve(bytes.size());
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        const char c = bytes[i];
        if (c == '\r') {
            out += '\n';
            if (i + 1 < bytes.size() && bytes[i + 1] == '\n') ++i;
        } else if (byteAt(bytes, i) >= 0x20 ? c != '\x7f' : (c == '\n' || c == '\t')) {
            out += c;
        }
    }
    return out;
}

void addPaste(std::vector<Event>& events, std::string_view bytes) {
    if (std::string text = pastedText(bytes); !text.empty()) events.emplace_back(TextEvent{std::move(text), true});
}

void setMods(ImGuiIO& io, const Mods& mods) {
    io.AddKeyEvent(ImGuiMod_Ctrl, mods.ctrl);
    io.AddKeyEvent(ImGuiMod_Shift, mods.shift);
    io.AddKeyEvent(ImGuiMod_Alt, mods.alt);
}

void sendKey(ImGuiIO& io, const KeyEvent& e) {
    setMods(io, e.mods);
    io.AddKeyEvent(e.key, true);
    io.AddKeyEvent(e.key, false);
    setMods(io, {});
}

void sendText(ImGuiIO& io, const TextEvent& e) {
    // One character is a key typed: a space ticks a checkbox, a letter may be a shortcut. More are a paste
    // (EventQueue).
    const KeyEvent key = e.text.size() == 1 && !e.pasted ? typingKey(e.text[0]) : KeyEvent{};
    setMods(io, key.mods); // also ends what a mouse report said is held: with Ctrl down, ImGui types nothing
    if (key.key != ImGuiKey::ImGuiKey_None) io.AddKeyEvent(key.key, true);
    io.AddInputCharactersUTF8(e.text.c_str());
    if (key.key != ImGuiKey::ImGuiKey_None) io.AddKeyEvent(key.key, false);
    setMods(io, {});
}

void sendMouse(ImGuiIO& io, const MouseEvent& e) {
    io.AddMousePosEvent((static_cast<float>(e.column) + 0.5f) * cellWidth,
                        (static_cast<float>(e.row) + 0.5f) * cellHeight);
    // A report says which modifiers are held, and the next one when they no longer are. (Let go right after the event,
    // they would be gone in the frame that scrolls: ImGui doesn't put a key after the wheel off to the next frame.)
    setMods(io, e.mods);
    if (e.kind == MouseKind::Wheel)
        io.AddMouseWheelEvent(e.wheelX, e.wheelY);
    else if (e.kind != MouseKind::Move)
        io.AddMouseButtonEvent(e.button, e.kind == MouseKind::Press);
}

} // namespace

std::vector<Event> InputParser::feed(std::string_view bytes) {
    std::vector<Event> events;
    if (!bytes.empty()) m_quietFlushes = 0;
    m_buffer += bytes;
    InputReader reader{events, m_pasting};
    std::size_t at = 0;
    while (at < m_buffer.size()) {
        const std::string_view rest = std::string_view{m_buffer}.substr(at);
        if (!m_pasting) {
            const std::size_t used = reader.take(rest);
            if (used == 0) break;
            at += used;
            m_searched = 0;
            continue;
        }
        const std::size_t end = rest.find(pasteEnd, m_searched);
        if (end == std::string_view::npos && rest.size() <= maxPaste) {
            m_searched = rest.size() - std::min(rest.size(), pasteEnd.size() - 1); // the end may be cut
            break;
        }
        std::size_t length = std::min(end, rest.size() - (pasteEnd.size() - 1));
        if (end == std::string_view::npos) { // a part, between two characters and not between CR and LF
            while (length > 1 && ((byteAt(rest, length) & 0xC0) == 0x80 || rest[length] == '\n'))
                --length;
        } else {
            m_pasting = false;
        }
        addPaste(events, rest.substr(0, length));
        at += length + (m_pasting ? 0 : pasteEnd.size());
        m_searched = 0;
    }
    m_buffer.erase(0, at);
    // A sequence without an end: its start is kept, so that the rest is skipped too, and what came of it is dropped.
    // The space makes a CSI one we don't know.
    if (!m_pasting && m_buffer.size() > maxSequence)
        m_buffer = m_buffer.substr(0, 2) + (m_buffer[1] == '[' ? " " : m_buffer.back() == escape ? "\x1b" : "");
    return events;
}

std::vector<Event> InputParser::flush() {
    std::vector<Event> events;
    if (m_buffer.empty()) return events;
    ++m_quietFlushes;
    if (m_pasting) {
        if (m_quietFlushes < pastePatience) return events;
        addPaste(events, m_buffer);
        m_pasting = false;
    } else if (m_buffer == "\x1b") {
        events.emplace_back(controlKey(escape));
    } else {
        if (m_quietFlushes < sequencePatience) return events;
        if (m_buffer.size() == 2 && m_buffer[0] == escape) { // Alt with the key that starts a sequence
            KeyEvent key = typingKey(m_buffer[1]);
            key.mods.alt = true;
            if (key.key != ImGuiKey::ImGuiKey_None) events.emplace_back(key);
        }
    }
    m_buffer.clear();
    m_searched = 0;
    m_quietFlushes = 0;
    return events;
}

std::vector<Event> TimedInput::take(std::string_view bytes, Time now) {
    if (bytes.empty() && (!m_parser.pending() || now - m_quietSince < quiet)) return {};
    m_quietSince = now;
    return bytes.empty() ? m_parser.flush() : m_parser.feed(bytes);
}

std::chrono::milliseconds TimedInput::patience(Time now) const {
    if (!m_parser.pending()) return std::chrono::milliseconds::max();
    return std::max(std::chrono::ceil<std::chrono::milliseconds>(m_quietSince + quiet - now),
                    std::chrono::milliseconds{0});
}

void sendToImGui(const Event& e) {
    ImGuiIO& io = ImGui::GetIO();
    if (const auto* key = std::get_if<KeyEvent>(&e))
        sendKey(io, *key);
    else if (const auto* text = std::get_if<TextEvent>(&e))
        sendText(io, *text);
    else if (const auto* mouse = std::get_if<MouseEvent>(&e))
        sendMouse(io, *mouse);
}

bool inputQueued() { return imlui::platform::imguiQueuedEvents() > 0; }

namespace {

/// The typed text of `e`; nullptr: another event, or a paste.
const std::string* typedText(const Event& e) {
    const auto* text = std::get_if<TextEvent>(&e);
    return text && !text->pasted ? &text->text : nullptr;
}

} // namespace

void EventQueue::add(std::vector<Event> events, Time now) {
    if (events.empty()) return;
    // A paste may come in pieces, and in short lines: all that came without a pause counts.
    if (now - m_last >= TimedInput::quiet) m_burst = 0;
    m_last = now;
    for (const Event& e : events)
        if (const std::string* text = typedText(e))
            m_burst +=
                static_cast<std::size_t>(std::ranges::count_if(*text, [](char c) { return (c & 0xC0) != 0x80; }));
    for (Event& e : events) {
        const std::string* text = typedText(e);
        if (!text) {
            m_events.push_back(std::move(e));
        } else if (m_burst > maxTyped) {
            m_events.emplace_back(TextEvent{*text, true});
        } else {
            for (std::string_view rest = *text; !rest.empty();) {
                const std::size_t length = std::max<std::size_t>(1, utf8Start(rest).length);
                m_events.emplace_back(TextEvent{std::string{rest.substr(0, length)}});
                rest.remove_prefix(length);
            }
        }
    }
}

void EventQueue::send() {
    while (!m_events.empty()) {
        const bool typed = typedText(m_events.front()) != nullptr;
        // The focus a key asked for lands a frame or two later.
        if ((typed || m_typed) && (inputQueued() || focus::searching())) return;
        sendToImGui(m_events.front());
        m_events.pop_front();
        m_typed = typed;
    }
}

} // namespace imlui::terminal
