// Key chords written as text, for the dev hotkeys (the memory overlay's "Ctrl+Shift+M", the fresh reload's
// "Ctrl+Shift+R") and the scripts' Shortcut elements: modifiers Ctrl (or Control), Shift, Alt and Super (or Cmd, Win),
// and one ImGui key name, joined by "+" in any case and spacing. A Shortcut may have the mouse wheel in the key's place
// ("Ctrl+WheelUp").
export module imlui.input.key_chord;

import std;

import imgui;
import imlui.log;

export namespace imlui {

/// `text` ("Ctrl+Shift+M") as an ImGui key chord, or why it isn't one ("unknown key 'Foo'", "names no key, only
/// modifiers"; an empty text: "no key").
[[nodiscard]] std::expected<ImGuiKeyChord, std::string> tryParseKeyChord(std::string_view text);

/// `text` ("Ctrl+Shift+M") as an ImGui key chord; 0 for an empty text, or for one it can't read (logged, naming
/// `what`: the hotkey's owner, "memory overlay").
[[nodiscard]] ImGuiKeyChord parseKeyChord(std::string_view text, std::string_view what);

/// What a Shortcut element waits for: a key chord, or the mouse wheel turned with modifiers held.
struct ShortcutInput {
    ImGuiKeyChord chord = 0; ///< the key chord; for the wheel its modifiers alone
    int wheel = 0;           ///< 1: the wheel turned up, -1: down, 0: a key
};

/// tryParseKeyChord() that reads "WheelUp" and "WheelDown" in the key's place too. They need Ctrl, with which the wheel
/// scrolls nothing.
[[nodiscard]] std::expected<ShortcutInput, std::string> tryParseShortcut(std::string_view text);

/// Whether `chord` types a character into a text field: a letter, a digit, a punctuation key, Space or a keypad digit
/// or operator, alone or with Shift. Other keys (PageUp, F5, Ctrl+S) type none: a field that uses one of them takes
/// it through ImGui's routing (its Escape, Home and End), and the others reach the app's Shortcuts.
[[nodiscard]] bool typesCharacter(ImGuiKeyChord chord);

} // namespace imlui

module :private;

namespace imlui {

namespace {

bool equalsIgnoringCase(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::ranges::equal(a, b, [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && s.front() == ' ')
        s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ')
        s.remove_suffix(1);
    return s;
}

} // namespace

std::expected<ImGuiKeyChord, std::string> tryParseKeyChord(std::string_view text) {
    text = trim(text);
    if (text.empty()) return std::unexpected{"no key"};
    ImGuiKeyChord chord = 0;
    ImGuiKey key = ImGuiKey_None;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t plus = text.find('+', start + 1); // "Ctrl++" : the last part may be "+"
        const std::string_view part = trim(text.substr(start, plus == std::string_view::npos ? plus : plus - start));
        start = plus == std::string_view::npos ? text.size() + 1 : plus + 1;
        if (equalsIgnoringCase(part, "ctrl") || equalsIgnoringCase(part, "control")) {
            chord |= ImGuiMod_Ctrl;
        } else if (equalsIgnoringCase(part, "shift")) {
            chord |= ImGuiMod_Shift;
        } else if (equalsIgnoringCase(part, "alt")) {
            chord |= ImGuiMod_Alt;
        } else if (equalsIgnoringCase(part, "super") || equalsIgnoringCase(part, "cmd") ||
                   equalsIgnoringCase(part, "win")) {
            chord |= ImGuiMod_Super;
        } else {
            key = ImGuiKey_None;
            for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
                const char* name = ImGui::GetKeyName(static_cast<ImGuiKey>(k));
                if (name && equalsIgnoringCase(part, name)) {
                    key = static_cast<ImGuiKey>(k);
                    break;
                }
            }
            if (key == ImGuiKey_None) return std::unexpected{std::format("unknown key '{}'", part)};
        }
    }
    if (key == ImGuiKey_None) return std::unexpected{"names no key, only modifiers"};
    return chord | key;
}

std::expected<ShortcutInput, std::string> tryParseShortcut(std::string_view text) {
    const std::size_t plus = text.rfind('+');
    const std::string_view last = trim(plus == std::string_view::npos ? text : text.substr(plus + 1));
    const int wheel = equalsIgnoringCase(last, "WheelUp") ? 1 : equalsIgnoringCase(last, "WheelDown") ? -1 : 0;
    const std::string keys = wheel == 0 ? std::string{text} : std::string{text.substr(0, plus + 1)} + "F1";
    const auto chord = tryParseKeyChord(keys);
    if (!chord) return std::unexpected{chord.error()};
    if (wheel == 0) return ShortcutInput{.chord = *chord};
    const ImGuiKeyChord modifiers = *chord & ImGuiMod_Mask_;
    if (!(modifiers & ImGuiMod_Ctrl)) return std::unexpected{"the wheel needs Ctrl: without it the wheel scrolls"};
    return ShortcutInput{.chord = modifiers, .wheel = wheel};
}

ImGuiKeyChord parseKeyChord(std::string_view text, std::string_view what) {
    if (trim(text).empty()) return 0;
    const auto chord = tryParseKeyChord(text);
    if (!chord) {
        log::warn("{}: hotkey '{}': {} (no hotkey)", what, text, chord.error());
        return 0;
    }
    return *chord;
}

bool typesCharacter(ImGuiKeyChord chord) {
    if ((chord & (ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiMod_Super)) != 0) return false;
    const int key = chord & ~ImGuiMod_Mask_;
    const auto within = [key](ImGuiKey first, ImGuiKey last) { return key >= first && key <= last; };
    return key == ImGuiKey_Space || within(ImGuiKey_0, ImGuiKey_9) || within(ImGuiKey_A, ImGuiKey_Z) ||
           within(ImGuiKey_Apostrophe, ImGuiKey_GraveAccent) || within(ImGuiKey_Keypad0, ImGuiKey_KeypadAdd) ||
           key == ImGuiKey_KeypadEqual || key == ImGuiKey_Oem102;
}

} // namespace imlui
