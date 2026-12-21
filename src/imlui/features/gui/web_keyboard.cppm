// The on-screen keyboard in a phone's browser. SDL has none there, and a browser shows its keyboard only for an HTML
// field: web/imlui.lib.js has an invisible one, focused while a text input is edited. The keyboard edits that field in
// its own way (it replaces the word being typed, corrects the one before it, moves the caret), so the field holds the
// same text and selection as the text input being edited, and TextMirror carries each side's changes to the other:
// imlui's editor's (every text field and TextArea, a SpinBox's number) through imlui.input.text_edit_state, an ImGui
// InputText's (the ImGuiDemo element's, an app's own) through its state. A keyboard's word being composed is in the
// page's field like any text (the page reports no composition): it is typed into the input as it changes, not shown as
// a composition; the input's text the mirror reads leaves a composition out (text_edit::text()). Used by
// imlui.platform.text_input only; the rest of the module does nothing outside a browser.
module;

#include "imgui.h"
#include "imgui_internal.h" // ImGuiInputTextState

#if defined(__EMSCRIPTEN__)
#include <stdlib.h>
// web/imlui.lib.js
extern "C" {
void imlui_web_keyboard_listen();
void imlui_web_keyboard_show(const char* mode, const char* enter_key, const char* capitalize, bool autocorrect,
                             bool multiline, bool password, bool signed_number);
void imlui_web_keyboard_hide();
bool imlui_web_keyboard_up();
void imlui_web_keyboard_set(const char* text, int start, int end);
char* imlui_web_keyboard_get(int* start, int* end);
}
#endif

export module imlui.platform.web_keyboard;

import std;

import imlui.input.keyboard;
import imlui.input.text_edit_state;
import imlui.text.edit_buffer;

export namespace imlui::platform {

/// The attributes of the page's field for a text input's keyboard.
struct WebKeyboard {
    std::string_view mode;       ///< inputmode
    std::string_view enterKey;   ///< enterkeyhint
    std::string_view capitalize; ///< autocapitalize
    bool autocorrect = false;
    friend bool operator==(const WebKeyboard&, const WebKeyboard&) = default;
};
[[nodiscard]] WebKeyboard webKeyboard(const keyboard::Options& options);

/// A change of a text: the bytes [start, end) become `text`.
struct TextEdit {
    std::size_t start = 0;
    std::size_t end = 0;
    std::string text;
    friend bool operator==(const TextEdit&, const TextEdit&) = default;
};
/// The change that makes `from` into `to` (UTF-8), the smallest one that leaves the caret at byte `caret` of `to` when
/// it can: deleting one of several same letters says which.
[[nodiscard]] TextEdit textEdit(std::string_view from, std::string_view to, std::size_t caret);

/// A text and its selection in bytes; the caret, when they are the same.
struct MirroredText {
    std::string text;
    int start = 0;
    int end = 0;
    friend bool operator==(const MirroredText&, const MirroredText&) = default;
};

/// Keeps the page's field and the text input being edited the same.
class TextMirror {
public:
    /// Before each frame. `typed`: what the page's field holds, when the user changed it. Gives what it has to hold,
    /// when the text input was changed. The user's changes go through ImGui as typed text, so undo, filters and
    /// length limits apply.
    std::optional<MirroredText> sync(std::optional<MirroredText> typed);

private:
    ImGuiID m_id = 0;                    ///< the text input mirrored, 0 for none
    MirroredText m_page;                 ///< what the page's field holds
    std::optional<MirroredText> m_typed; ///< what it holds since, not handed on yet
    int m_waiting = 0;                   ///< frames ImGui still has to show the last change in
};

#if defined(__EMSCRIPTEN__)
/// From now on the page knows whether the user touches or uses a mouse, and reports its keyboard.
void listenWebKeyboard();
/// Focuses the page's field, so the browser shows the keyboard for `options`. Not while the user uses a mouse.
void showWebKeyboard(const keyboard::Options& options);
void hideWebKeyboard();
/// Before each frame while a text input is edited. `changed`: the user changed the page's field.
void syncWebKeyboard(bool changed);
#endif

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

bool continues(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

/// The text input being edited, when it takes text: imlui's editor (no ImGui state) or ImGui's InputText.
struct EditedInput {
    ImGuiID id = 0;
    ImGuiInputTextState* imgui = nullptr;
};

std::optional<EditedInput> activeInput() {
    const ImGuiID id = text_edit::activeId();
    if (id == 0 || text_edit::readOnly()) return std::nullopt;
    if (text_edit::text()) return EditedInput{.id = id};
    ImGuiInputTextState* state = ImGui::GetInputTextState(id);
    return state ? std::optional{EditedInput{.id = id, .imgui = state}} : std::nullopt;
}

MirroredText textOf(const EditedInput& input) {
    if (const ImGuiInputTextState* state = input.imgui) {
        MirroredText out{.text{state->TextA.Data ? state->TextA.Data : "", static_cast<std::size_t>(state->TextLen)}};
        if (state->HasSelection())
            std::tie(out.start, out.end) = std::minmax({state->GetSelectionStart(), state->GetSelectionEnd()});
        else
            out.start = out.end = state->GetCursorPos();
        return out;
    }
    const auto sel = text_edit::selection().value_or(text::EditBuffer::Selection{});
    return {.text{text_edit::text().value_or("")},
            .start = static_cast<int>(sel.begin()),
            .end = static_cast<int>(sel.end())};
}

void select(const EditedInput& input, int start, int end) {
    if (ImGuiInputTextState* state = input.imgui) {
        state->SetSelection(start, end);
        state->CursorFollow = true;
        state->CursorAnimReset();
        return;
    }
    text_edit::select(static_cast<std::uint32_t>(start), static_cast<std::uint32_t>(end));
}

} // namespace

WebKeyboard webKeyboard(const keyboard::Options& o) {
    const bool plain = o.type == keyboard::InputType::Text && !o.password;
    WebKeyboard w{.mode = "text", .enterKey = o.multiline ? "enter" : "done", .capitalize = "none"};
    switch (o.type) {
    case keyboard::InputType::Text: break;
    case keyboard::InputType::Number: w.mode = "numeric"; break;
    case keyboard::InputType::Decimal: w.mode = "decimal"; break;
    case keyboard::InputType::Email: w.mode = "email"; break;
    case keyboard::InputType::Url: w.mode = "url"; break;
    case keyboard::InputType::Phone: w.mode = "tel"; break;
    }
    if (o.action && !o.multiline) {
        switch (*o.action) {
        case keyboard::ImeAction::Done: w.enterKey = "done"; break;
        case keyboard::ImeAction::Next: w.enterKey = "next"; break;
        case keyboard::ImeAction::Search: w.enterKey = "search"; break;
        case keyboard::ImeAction::Go: w.enterKey = "go"; break;
        case keyboard::ImeAction::Send: w.enterKey = "send"; break;
        }
    }
    switch (o.capitalize.value_or(plain ? keyboard::Capitalize::Sentences : keyboard::Capitalize::None)) {
    case keyboard::Capitalize::None: break;
    case keyboard::Capitalize::Sentences: w.capitalize = "sentences"; break;
    case keyboard::Capitalize::Words: w.capitalize = "words"; break;
    case keyboard::Capitalize::Characters: w.capitalize = "characters"; break;
    }
    w.autocorrect = o.autocorrect.value_or(plain);
    return w;
}

TextEdit textEdit(std::string_view from, std::string_view to, std::size_t caret) {
    // What follows the caret first: an edit ends there.
    const std::size_t after = std::min(from.size(), to.size() - std::min(caret, to.size()));
    std::size_t tail = 0;
    while (tail < after && from[from.size() - 1 - tail] == to[to.size() - 1 - tail])
        ++tail;
    while (tail > 0 && continues(to[to.size() - tail])) // only whole characters
        --tail;
    const std::size_t before = std::min(from.size(), to.size()) - tail;
    std::size_t head = 0;
    while (head < before && from[head] == to[head])
        ++head;
    while (head > 0 && ((head < from.size() && continues(from[head])) || (head < to.size() && continues(to[head]))))
        --head;
    return {.start = head, .end = from.size() - tail, .text{to.substr(head, to.size() - tail - head)}};
}

std::optional<MirroredText> TextMirror::sync(std::optional<MirroredText> typed) {
    if (typed) m_typed = std::move(typed);
    const std::optional<EditedInput> input = activeInput();
    if (!input) {
        *this = {};
        return std::nullopt;
    }
    MirroredText now = textOf(*input);
    if (input->id != m_id) {
        *this = {};
        m_id = input->id;
        m_page = now;
        return now;
    }
    if (m_waiting > 0) {
        if (now.text == m_page.text) {
            m_waiting = 0;
            if (now != m_page) select(*input, m_page.start, m_page.end); // typed in the middle of a word it replaced
            now = m_page;
        } else if (--m_waiting > 0) {
            return std::nullopt;
        }
    }
    if (m_typed) {
        m_page = *std::exchange(m_typed, std::nullopt);
        if (m_page.text != now.text) {
            const TextEdit edit = textEdit(now.text, m_page.text, static_cast<std::size_t>(m_page.end));
            select(*input, static_cast<int>(edit.start), static_cast<int>(edit.end));
            ImGuiIO& io = ImGui::GetIO();
            if (!edit.text.empty()) {
                io.AddInputCharactersUTF8(edit.text.c_str());
            } else {
                io.AddKeyEvent(ImGuiKey_Backspace, true);
                io.AddKeyEvent(ImGuiKey_Backspace, false);
            }
            m_waiting = 4; // ImGui takes a key's release a frame later; a filter may leave the text as it was
        } else if (now != m_page) {
            select(*input, m_page.start, m_page.end);
        }
        return std::nullopt;
    }
    if (now == m_page) return std::nullopt;
    m_page = now;
    return now;
}

#if defined(__EMSCRIPTEN__)

namespace {
TextMirror mirror;
}

void listenWebKeyboard() { imlui_web_keyboard_listen(); }

void showWebKeyboard(const keyboard::Options& options) {
    const WebKeyboard w = webKeyboard(options);
    // (Their views are of literals, which end with a zero byte.)
    imlui_web_keyboard_show(w.mode.data(), w.enterKey.data(), w.capitalize.data(), w.autocorrect, options.multiline,
                            options.password && !options.passwordVisible,
                            options.signedNumber || options.type == keyboard::InputType::Decimal);
    mirror = {}; // the field may be a new one: it gets the text
}

void hideWebKeyboard() {
    imlui_web_keyboard_hide();
    mirror = {};
}

void syncWebKeyboard(bool changed) {
    if (!imlui_web_keyboard_up()) return;
    std::optional<MirroredText> typed;
    if (changed) {
        typed.emplace();
        const std::unique_ptr<char, decltype(&free)> text{imlui_web_keyboard_get(&typed->start, &typed->end), &free};
        typed->text = text.get();
    }
    if (const auto now = mirror.sync(std::move(typed))) imlui_web_keyboard_set(now->text.c_str(), now->start, now->end);
}

#endif

} // namespace imlui::platform
