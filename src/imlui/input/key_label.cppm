// Key chords as the user reads them, for hint lines and help screens (the scripts' keyLabel() and keyParts()): each
// key the way it is pressed where the app runs. In a terminal a letter is the character typed ("r", "R" for Shift+R)
// and Shift with a symbol key is the symbol ("?"); in a window keys are keycaps ("Ctrl+S", "Shift+R"), and Shift with a
// symbol key is what the user's keyboard layout types; on a Mac the modifiers are the symbols ⌃⌥⇧⌘ before the key.
export module imlui.input.key_label;

import std;

import imgui;
import imlui.input.key_chord;
import imlui.platform.os_services;

export namespace imlui {

/// Where the labels are read: a terminal, a window on Windows or Linux, a window on macOS.
enum class KeyLabelStyle { Terminal, Window, Mac };

/// The character `key` types on the user's keyboard layout, with Shift held or not; "" when it isn't known (the US
/// layout's is used then).
using KeyCharacter = std::function<std::string(ImGuiKey key, bool shift)>;

struct KeyLabelOptions {
    KeyLabelStyle style = KeyLabelStyle::Window;
    /// The Super key's name in a window or a terminal: "Win" on Windows, "Super" elsewhere. A Mac's is ⌘.
    std::string_view super = "Super";
    /// The layout's characters, for a window and a Mac; empty: the US layout's.
    KeyCharacter character;
};

/// The keys of `input` as separate parts, modifiers first (Ctrl, Shift, Alt, Super; on a Mac ⌃⌥⇧⌘), for a look that
/// draws each as a keycap: { "Ctrl", "S" }, { "?" }, { "⌘", "S" }.
[[nodiscard]] std::vector<std::string> keyLabelParts(const ShortcutInput& input, const KeyLabelOptions& options);

/// keyLabelParts() as one label: joined by "+", on a Mac without a separator ("Ctrl+S", "?", "⌘S").
[[nodiscard]] std::string keyLabel(const ShortcutInput& input, const KeyLabelOptions& options);

/// The options for where the app runs now: `terminal` (the terminal backend) or a window, on this OS, with the
/// layout's characters from the backend (imlui.platform.os_services' keyCharacter).
[[nodiscard]] KeyLabelOptions currentKeyLabelOptions(bool terminal);

/// The US layout's symbol keys, each character followed by the one Shift makes of it: a terminal says which character
/// was typed, not with which keys, and its input reads them back with this (imlui.features.tui.input).
inline constexpr std::string_view usShiftedPairs = "`~1!2@3#4$5%6^7&8*9(0)-_=+[{]}\\|;:'\",<.>/?";

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// The character `key` types on a US keyboard, without Shift; 0 for a key that types none.
char usCharacter(ImGuiKey key) {
    if (key >= ImGuiKey_A && key <= ImGuiKey_Z) return static_cast<char>('a' + (key - ImGuiKey_A));
    if (key >= ImGuiKey_0 && key <= ImGuiKey_9) return static_cast<char>('0' + (key - ImGuiKey_0));
    switch (key) {
    case ImGuiKey_Apostrophe: return '\'';
    case ImGuiKey_Comma: return ',';
    case ImGuiKey_Minus: return '-';
    case ImGuiKey_Period: return '.';
    case ImGuiKey_Slash: return '/';
    case ImGuiKey_Semicolon: return ';';
    case ImGuiKey_Equal: return '=';
    case ImGuiKey_LeftBracket: return '[';
    case ImGuiKey_Backslash:
    case ImGuiKey_Oem102: return '\\'; // the key a US keyboard lacks types what Backslash does on those that have it
    case ImGuiKey_RightBracket: return ']';
    case ImGuiKey_GraveAccent: return '`';
    default: return 0;
    }
}

/// The character Shift makes of `c` on a US keyboard; 0 for a letter or none.
char usShifted(char c) {
    for (std::size_t i = 0; i + 1 < usShiftedPairs.size(); i += 2)
        if (usShiftedPairs[i] == c) return usShiftedPairs[i + 1];
    return 0;
}

/// The label of a key that types no character, or of a letter or digit.
std::string namedKeyLabel(ImGuiKey key, KeyLabelStyle style) {
    const bool mac = style == KeyLabelStyle::Mac;
    switch (key) {
    case ImGuiKey_Escape: return "Esc";
    case ImGuiKey_PageUp: return "PgUp";
    case ImGuiKey_PageDown: return "PgDn";
    case ImGuiKey_Delete: return "Del";
    case ImGuiKey_Insert: return "Ins";
    case ImGuiKey_UpArrow: return "↑";
    case ImGuiKey_DownArrow: return "↓";
    case ImGuiKey_LeftArrow: return "←";
    case ImGuiKey_RightArrow: return "→";
    case ImGuiKey_Enter: return mac ? "↩" : "Enter";
    case ImGuiKey_Tab: return mac ? "⇥" : "Tab";
    case ImGuiKey_Backspace: return mac ? "⌫" : "Backspace";
    case ImGuiKey_KeypadDecimal: return "Num .";
    case ImGuiKey_KeypadDivide: return "Num /";
    case ImGuiKey_KeypadMultiply: return "Num *";
    case ImGuiKey_KeypadSubtract: return "Num -";
    case ImGuiKey_KeypadAdd: return "Num +";
    case ImGuiKey_KeypadEnter: return "Num Enter";
    case ImGuiKey_KeypadEqual: return "Num =";
    case ImGuiKey_AppBack: return "Back";
    case ImGuiKey_AppForward: return "Forward";
    default: break;
    }
    if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9)
        return std::format("Num {}", static_cast<char>('0' + (key - ImGuiKey_Keypad0)));
    const char* name = ImGui::GetKeyName(key);
    return name ? name : "?";
}

/// The character the layout (or the US one) types with `key`; "" when it types none.
std::string typedCharacter(ImGuiKey key, bool shift, const KeyLabelOptions& options) {
    const char us = usCharacter(key);
    if (us == 0) return "";
    if (options.style != KeyLabelStyle::Terminal && options.character) {
        if (std::string layout = options.character(key, shift); !layout.empty()) return layout;
    }
    if (!shift) return std::string(1, us);
    const char shifted = usShifted(us);
    return shifted ? std::string(1, shifted) : "";
}

} // namespace

std::vector<std::string> keyLabelParts(const ShortcutInput& input, const KeyLabelOptions& options) {
    const ImGuiKeyChord chord = input.chord;
    const auto key = static_cast<ImGuiKey>(chord & ~ImGuiMod_Mask_);
    const bool ctrl = (chord & ImGuiMod_Ctrl) != 0;
    const bool alt = (chord & ImGuiMod_Alt) != 0;
    const bool super = (chord & ImGuiMod_Super) != 0;
    bool shift = (chord & ImGuiMod_Shift) != 0;
    const bool mac = options.style == KeyLabelStyle::Mac;
    const bool letter = key >= ImGuiKey_A && key <= ImGuiKey_Z;

    // The key first, as Shift may be part of it: a symbol it makes, a letter's case in a terminal.
    std::string keyText;
    if (input.wheel != 0) {
        keyText = input.wheel > 0 ? "Wheel↑" : "Wheel↓";
    } else if (letter) {
        const char upper = static_cast<char>('A' + (key - ImGuiKey_A));
        if (options.style == KeyLabelStyle::Terminal && !ctrl && !alt && !super) {
            keyText = std::string(1, shift ? upper : static_cast<char>(std::tolower(upper)));
            shift = false;
        } else {
            keyText = std::string(1, upper);
        }
    } else if (usCharacter(key) != 0) {
        if (shift) {
            keyText = typedCharacter(key, true, options); // the US layout has a shifted character for each of them
            shift = false;
        } else if (key >= ImGuiKey_0 && key <= ImGuiKey_9) {
            keyText = std::string(1, usCharacter(key)); // the window's ImGuiKey_1 is the key that types "1" (French too)
        } else {
            keyText = typedCharacter(key, false, options);
        }
    } else {
        keyText = namedKeyLabel(key, options.style);
    }

    std::vector<std::string> parts;
    if (mac) {
        if (ctrl) parts.emplace_back("⌃");
        if (alt) parts.emplace_back("⌥");
        if (shift) parts.emplace_back("⇧");
        if (super) parts.emplace_back("⌘");
    } else {
        if (ctrl) parts.emplace_back("Ctrl");
        if (shift) parts.emplace_back("Shift");
        if (alt) parts.emplace_back("Alt");
        if (super) parts.emplace_back(options.super);
    }
    parts.push_back(std::move(keyText));
    return parts;
}

std::string keyLabel(const ShortcutInput& input, const KeyLabelOptions& options) {
    const std::vector<std::string> parts = keyLabelParts(input, options);
    std::string label;
    for (const std::string& part : parts) {
        if (!label.empty() && options.style != KeyLabelStyle::Mac) label += '+';
        label += part;
    }
    return label;
}

KeyLabelOptions currentKeyLabelOptions(bool terminal) {
    KeyLabelOptions options;
#if defined(_WIN32)
    options.super = "Win";
#endif
    if (terminal) {
        options.style = KeyLabelStyle::Terminal;
        return options;
    }
#if defined(__APPLE__)
    options.style = KeyLabelStyle::Mac;
#endif
    if (const auto fn = platform::osServices().keyCharacter)
        options.character = [fn](ImGuiKey key, bool shift) { return fn(static_cast<int>(key), shift); };
    return options;
}

} // namespace imlui
