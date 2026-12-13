// The clipboard, text only: the Lua functions clipboardText(), setClipboardText() and hasClipboardText(), and ImGui's
// text fields (Ctrl+C, Ctrl+X, Ctrl+V), through useClipboard(). The system's, where the running backend gives it
// (imlui.platform.os_services).
//
// A process without a window (the test harness) has a clipboard of its own, in memory, and so has one with
// injectClipboard(true) (UI tests watched in a window): the user's is neither read nor changed. Main thread only.
module;

#include "imgui.h"

export module imlui.platform.clipboard;

import std;

import imlui.platform.os_services;

export namespace imlui::platform {

/// The clipboard's text (UTF-8, lines ending in "\n"), "" when it holds none.
[[nodiscard]] std::string clipboardText();
/// Puts `text` on the clipboard in place of what it holds (an empty one clears it); up to its first zero byte. False
/// when the system refuses.
bool setClipboardText(const std::string& text);
/// `text` with "\n" in place of Windows' "\r\n", for text from other programs.
[[nodiscard]] std::string withNewlines(std::string text);
/// Whether the clipboard holds text (not ""). Doesn't read it: Android tells the user when a program does.
[[nodiscard]] bool hasClipboardText();

/// From now on an in-memory clipboard, empty, in place of the system's (true), or the system's again (false).
void injectClipboard(bool injected);
/// From now on this process never uses the system's clipboard, only the in-memory one, whatever injectClipboard() is
/// told (a new Lua state turns the injection off until its script turns it on): a run of UI tests in a window.
void neverUseSystemClipboard();

/// Makes the current ImGui context's text fields use this clipboard. After its platform backend started (which installs
/// its own), or without one (ImGui's default is the system's).
void useClipboard();

/// The system says another text is on the clipboard: whether something asked about it since it last did, so a frame is
/// due for what shows it (a Paste button's `enabled`).
bool clipboardChanged();

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

struct Clipboard {
    bool injected = false;
    bool memoryOnly = false; ///< neverUseSystemClipboard()
    bool asked = false;      ///< clipboardText() or hasClipboardText() since the last clipboardChanged()
    std::string memory;      ///< what the in-memory one holds
    std::string forImGui;    ///< what ImGui got last: it keeps the pointer until the next call
};

Clipboard& clipboard() {
    static Clipboard c;
    return c;
}

bool inMemory() { return clipboard().injected || clipboard().memoryOnly || !osServices().clipboardText; }

} // namespace

std::string withNewlines(std::string text) {
    std::size_t to = 0;
    for (std::size_t from = 0; from < text.size(); ++from)
        if (text[from] != '\r' || from + 1 == text.size() || text[from + 1] != '\n') text[to++] = text[from];
    text.resize(to);
    return text;
}

std::string clipboardText() {
    Clipboard& c = clipboard();
    c.asked = true;
    if (inMemory()) return c.memory;
    return withNewlines(osServices().clipboardText()); // Windows' line ends, and those other programs there leave
}

bool setClipboardText(const std::string& text) {
    if (inMemory()) {
        clipboard().memory = text.c_str(); // as SDL: up to a zero byte
        return true;
    }
    return osServices().setClipboardText(text);
}

bool hasClipboardText() {
    clipboard().asked = true;
    return inMemory() ? !clipboard().memory.empty() : osServices().hasClipboardText();
}

void injectClipboard(bool injected) {
    clipboard().injected = injected;
    clipboard().memory.clear();
}

void neverUseSystemClipboard() { clipboard().memoryOnly = true; }

void useClipboard() {
    if (const auto prepare = osServices().useClipboard) prepare();
    ImGuiPlatformIO& io = ImGui::GetPlatformIO();
    io.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) { setClipboardText(text ? text : ""); };
    io.Platform_GetClipboardTextFn = [](ImGuiContext*) -> const char* {
        if (!hasClipboardText()) return nullptr;
        clipboard().forImGui = clipboardText();
        return clipboard().forImGui.c_str();
    };
}

bool clipboardChanged() { return std::exchange(clipboard().asked, false); }

} // namespace imlui::platform
