// imlui's own text editor: an ImGui item that edits a std::string, in place of ImGui's InputText. This is its single
// line (every skin's text field, through widgets::textFieldInput, and the time picker's boxes); a multi-line field
// still uses ImGui's InputTextMultiline.
//
// It behaves as ImGui's single-line InputText (imgui_widgets.cpp, InputTextEx) does, which it was checked against: it
// is a tab stop (ImGuiItemFlags_Inputable) and activates on a click, a Tab, keyboard navigation (Enter or Space on it)
// and SetKeyboardFocusHere(), the last three with the text selected; it ends with a click elsewhere, Tab, Enter
// (accepted), Escape (canceled: the text goes back to what it was when the editing began) and the window losing the
// focus. While active it owns the keys an input owns, takes the typed characters (io.InputQueueCharacters) through
// ImGui's filters, edits by ImGui's keys (macOS's too, io.ConfigMacOSXBehaviors), scrolls sideways to keep the caret in
// view, blinks the caret, and sets ImGui's IME data (g.PlatformImeData, so io.WantTextInput) as InputText does. The
// value is written back as it is edited (ImGui's live edit), and a text the caller sets while it is edited is shown
// only when it says so (TextEditorOptions::reload); otherwise the editor writes its own text back.
//
// What is edited lives in one EditorState (an EditBuffer: the text, the selection, the undo history; an EditLayout:
// where the caret and the selection are), for the field being edited: made when a field activates, kept a few frames
// after it ends (Tab to a button and Shift + Tab back keep the caret, as ImGui keeps its state) and dropped then, or
// when another field activates. So the undo history lives while the field is edited, as ImGui's does. A field not being
// edited draws its string (text::addText, so the shaper draws what it takes) and keeps nothing.
// imlui.input.text_edit_state tells the rest of imlui about the field being edited.
//
// Mouse: a click puts the caret, a drag selects (and scrolls), a double click selects a word and a drag after it goes
// by words, a triple click selects all, Shift + click extends. Under a finger a press puts the caret, a drag is left to
// the views that scroll, and a long press selects the word (a drag after it goes by words), as selectable text does.
// Main thread only, like ImGui.
export module imlui.widgets.text_editor;

import std;

import imgui;
import imlui.controls;
import imlui.diag.cache_registry;
import imlui.input.text_edit_state;
import imlui.runtime.context_key;
import imlui.runtime.frame_request;
import imlui.runtime.touch_scroll;
import imlui.text.edit_buffer;
import imlui.text.edit_layout;
import imlui.text.shaping;
import imlui.text.text_layout;
import imlui.theme.dpi;

export namespace imlui::widgets {

/// How a text editor edits.
struct TextEditorOptions {
    /// Shown in ImGuiCol_TextDisabled while the text is empty.
    std::string_view hint;
    /// Shows a '*' for each character, copies and cuts nothing, and moves by words over the whole text.
    bool password = false;
    /// Selectable and copyable, not editable (also with ImGuiItemFlags_ReadOnly).
    bool readOnly = false;
    /// Every activation (a click too) selects the whole text (ImGui's AutoSelectAll).
    bool selectAllOnActivate = false;
    /// The plain Left and Right keys (no modifier, repeats too) are reported in TextEditorResult::arrow, the caret
    /// staying where it is; Up and Down too, with ownVerticalArrows.
    bool reportArrows = false;
    /// Up and Down are the editor's while it is active: keyboard navigation doesn't move the focus with them.
    bool ownVerticalArrows = false;
    /// The value set from outside while it is edited: shown, all selected or the caret kept. EditBuffer::setText clears
    /// the undo history: a reload starts a new one.
    FieldReload reload = FieldReload::None;
    /// At most this many characters typed or pasted.
    std::optional<std::uint32_t> maxLength = std::nullopt;
    /// Whether a character typed or pasted may go in; empty: all may. Called only during textEditor().
    std::function<bool(char32_t)> filter = nullptr;
};

/// What a text editor did this frame. ImGui's item queries tell the rest (IsItemActive, IsItemHovered,
/// IsItemActivated, IsItemDeactivated, IsItemDeactivatedAfterEdit, IsItemEdited).
struct TextEditorResult {
    bool changed = false;            ///< the value was written (an edit, or Escape putting it back)
    bool accepted = false;           ///< Enter ended the editing
    bool canceled = false;           ///< Escape ended the editing
    ArrowKey arrow = ArrowKey::None; ///< TextEditorOptions::reportArrows
};

/// Edits `value` in a single-line item `id` at the cursor, `width` wide (ImGui's item width rules: 0 the default, < 0
/// the available width less that) and the font's height with the frame padding (ImGui's FramePadding, the frame drawn
/// in ImGuiCol_FrameBg as InputText draws it). The text is in ImGuiCol_Text, the selection in ImGuiCol_TextSelectedBg,
/// the caret in ImGuiCol_InputTextCursor.
TextEditorResult textEditor(const char* id, std::string& value, float width, const TextEditorOptions& o = {});
/// Drops what is kept of the editor of item `id` when it isn't active: its next activation starts afresh (a focus
/// request selects the whole text, which a kept editor's caret would otherwise stay instead of).
void forgetTextEditor(ImGuiID id);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

namespace {

/// Frames the editor of a field that ended is kept: coming back to it (Shift + Tab) keeps its caret and history.
constexpr int editorKeepFrames = 120;
/// Typing or erasing after this long a pause (seconds) is an undo step of its own.
constexpr double editorUndoPause = 1.0;
/// ImGui's caret blink: shown for 0.8 s of every 1.2 s, and for 0.3 s after it moved.
constexpr float caretBlinkPeriod = 1.2f, caretBlinkOn = 0.8f, caretBlinkHold = 0.3f;
/// What a password shows for each character: ImGui's (PushPasswordFont).
constexpr char editorBullet = '*';
/// A longer text is drawn from its first character in view, not from its start.
constexpr std::size_t editorCullBytes = 512;

/// What a drag of the press selects by: characters, words (after a double click or a long press), everything (after a
/// triple click).
enum class EditorUnit { Character, Word, All };
/// A finger's press: watched (a tap, a scroll or a long press), or selecting by words after a long press.
enum class EditorTouch { None, Watching, Selecting };

struct EditorState {
    EditorState() = default;
    EditorState(const EditorState&) = delete;
    EditorState& operator=(const EditorState&) = delete;
    EditorState(EditorState&&) = delete;
    EditorState& operator=(EditorState&&) = delete;
    ~EditorState() { text_edit::detach(id); }

    ImGuiID id = 0;
    std::uint64_t context = 0;
    text::EditBuffer buffer;
    text::EditLayout layout;
    std::string revertTo; ///< the value when the editing began: Escape puts it back
    float scrollX = 0.0f;
    float caretAnim = 0.0f; ///< ImGui's CursorAnim
    bool follow = false;    ///< the view scrolls to the caret on the next draw (ImGui's CursorFollow)
    bool selectAllLock = false;
    bool pressed = false; ///< a press that began on the text: a drag selects
    bool pressByTouch = false;
    EditorUnit unit = EditorUnit::Character;
    text::EditBuffer::Range unitAnchor; ///< what the press selected first: a drag keeps it selected
    EditorTouch touch = EditorTouch::None;
    std::uint32_t touched = 0;         ///< where the finger's press is
    int seenFrame = 0;                 ///< the last frame it was active
    double editedAt = -1e9;            ///< when it was last typed in or erased (ImGui's time)
    text::EditBuffer::Selection drawn; ///< the selection last drawn: another one set from outside is followed
};

std::unique_ptr<EditorState> editorState;

const bool editorRegistered = diag::registerCache(
    "widgets.textEditor", diag::Bound::cap(1),
    [](const diag::CacheContext&) {
        if (!editorState) return diag::CacheSize{.entries = 0, .bytes = 0};
        const text::EditBuffer& b = editorState->buffer;
        return diag::CacheSize{.entries = 1,
                               .bytes = sizeof(EditorState) + b.text().capacity() + editorState->revertTo.capacity() +
                                        b.historyBytes()};
    },
    [] {
        // Kept for coming back to: dropped unless it is being edited.
        if (editorState && (!ImGui::GetCurrentContext() || ImGui::GetActiveID() != editorState->id))
            editorState.reset();
    });

/// Drops the editor kept for a field that ended a while ago, or of another context.
void dropStaleEditor() {
    if (!editorState) return;
    const bool otherContext = editorState->context != contextKey();
    const bool stale =
        ImGui::GetActiveID() != editorState->id && ImGui::GetFrameCount() - editorState->seenFrame > editorKeepFrames;
    if (otherContext || stale) editorState.reset();
}

text::EditBuffer::Options editorOptions(const TextEditorOptions& o, bool readOnly) {
    return {.singleLine = true,
            .readOnly = readOnly,
            .password = o.password,
            .wordEnds = ImGui::GetIO().ConfigMacOSXBehaviors,
            .maxLength = o.maxLength,
            .filter = o.filter};
}

text::EditLayout::Style editorLayoutStyle(bool password) {
    const float size = ImGui::GetFontSize();
    return {.font = ImGui::GetFont(),
            .size = size,
            .lineAdvance = size,
            .wrapWidth = 0.0f,
            .bullet = password ? static_cast<unsigned int>(editorBullet) : 0u};
}

/// ImGui::CalcTextSize's rounding of a width: up to a whole pixel.
float editorCeil(float w) { return std::trunc(w + 0.99999f); }

/// Whether a typed character goes in, as ImGui's InputTextFilterCharacter decides for a single line before its own
/// filters: no control characters (a tab neither), no DEL (macOS's Backspace), nothing of the private use area (keys
/// some backends send as characters).
bool editorTypable(unsigned int c) {
    if (c < 0x20 || c == 0x7F) return false;
    if (c >= 0xE000 && c <= 0xF8FF) return false;
    return c <= 0x10FFFF;
}

/// The plain arrow key pressed this frame (repeats too), if any.
ArrowKey editorArrow() {
    if (ImGui::GetIO().KeyMods != ImGuiMod_None) return ArrowKey::None;
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) return ArrowKey::Left;
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) return ArrowKey::Right;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) return ArrowKey::Up;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) return ArrowKey::Down;
    return ArrowKey::None;
}

/// `s` with each cluster shown as a bullet.
std::string editorBullets(std::string_view s) {
    std::string out;
    for (std::size_t at = 0; at < s.size();) {
        out += editorBullet;
        std::size_t next = at + 1;
        // On to the next cluster's start.
        while (next < s.size() &&
               ((static_cast<unsigned char>(s[next]) & 0xC0) == 0x80 || text::clusterStart(s, next) != next))
            ++next;
        at = next;
    }
    return out;
}

/// Draws a line of text with its top left at `origin` (ImGui truncates it to whole pixels), clipped to `clip` as
/// InputText clips it. A long line not shaped is drawn from its first character in view to its last.
void editorDrawLine(ImDrawList* dl, ImFont* font, float size, ImVec2 origin, ImU32 color, std::string_view s,
                    const ImVec4& clip) {
    if (s.empty() || (color & imgui::colAlphaMask) == 0) return;
    if (text::shapes(font, s)) {
        dl->PushClipRect({clip.x, clip.y}, {clip.z, clip.w}, true);
        text::addText(dl, font, size, origin, color, s);
        dl->PopClipRect();
        return;
    }
    if (s.size() <= editorCullBytes) {
        dl->AddText(font, size, origin, color, s.data(), s.data() + s.size(), 0.0f, &clip);
        return;
    }
    const ImVec2 at{std::trunc(origin.x), std::trunc(origin.y)};
    float x = at.x, from = at.x;
    std::uint32_t begin = 0, end = 0;
    bool started = false;
    text::walkText(s, 0, static_cast<std::uint32_t>(s.size()), font, size,
                   [&](std::uint32_t offset, std::uint32_t next, float w) {
                       if (x > clip.z + size) return false; // a letter may reach left of where it starts
                       if (!started && x + w >= clip.x - size) {
                           started = true;
                           begin = offset;
                           from = x;
                       }
                       x += w;
                       end = next;
                       return true;
                   });
    if (!started || begin >= end) return;
    const auto flags = dl->Flags;
    dl->Flags |= ImDrawFlags_TextNoPixelSnap; // at the fraction the characters before it put it at
    dl->AddText(font, size, {from, at.y}, color, s.data() + begin, s.data() + end, 0.0f, &clip);
    dl->Flags = flags;
}

/// Selects from the press's first unit to the unit at `offset`, as a drag does.
void editorDragTo(EditorState& st, std::uint32_t offset) {
    text::EditBuffer& b = st.buffer;
    switch (st.unit) {
    case EditorUnit::Character: b.moveTo(offset, true); break;
    case EditorUnit::All: break;
    case EditorUnit::Word: {
        b.selectWordAt(offset);
        const text::EditBuffer::Selection word = b.selection();
        if (offset < st.unitAnchor.begin)
            b.select(st.unitAnchor.end, word.begin());
        else
            b.select(st.unitAnchor.begin, word.end());
        break;
    }
    }
}

/// The press's first unit: what is selected now.
void editorStartUnit(EditorState& st, EditorUnit unit) {
    const text::EditBuffer::Selection s = st.buffer.selection();
    st.unit = unit;
    st.unitAnchor = {s.begin(), s.end()};
}

} // namespace

void forgetTextEditor(ImGuiID id) {
    if (editorState && editorState->id == id && ImGui::GetActiveID() != id) editorState.reset();
}

TextEditorResult textEditor(const char* label, std::string& value, float width, const TextEditorOptions& o) {
    TextEditorResult res;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return res;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiIO& io = g.IO;
    const ImGuiStyle& style = g.Style;
    dropStaleEditor();

    const ImGuiID id = window->GetID(label);
    const ImVec2 frameSize =
        ImGui::CalcItemSize({width, 0.0f}, ImGui::CalcItemWidth(), g.FontSize + style.FramePadding.y * 2.0f);
    const ImVec2 pos = window->DC.CursorPos;
    const ImRect frame{pos, {pos.x + frameSize.x, pos.y + frameSize.y}};
    ImGui::ItemSize(frame, style.FramePadding.y);
    if (!ImGui::ItemAdd(frame, id, &frame, ImGuiItemFlags_Inputable)) return res;
    bool hovered = ImGui::ItemHoverable(frame, id, g.LastItemData.ItemFlags | ImGuiItemFlags_NoNavDisableMouseHover);
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    if (hovered && g.NavHighlightItemUnderNav) hovered = false;

    const bool readOnly = o.readOnly || (g.LastItemData.ItemFlags & ImGuiItemFlags_ReadOnly) != 0;
    const bool osx = io.ConfigMacOSXBehaviors;
    EditorState* st = editorState && editorState->id == id ? editorState.get() : nullptr;
    const bool wasActive = g.ActiveId == id && st != nullptr;

    // Activation: a click, keyboard navigation (Tab, Enter or Space on it, SetKeyboardFocusHere), or Enter again with
    // io.ConfigInputTextEnterKeepActive.
    const bool userClicked = hovered && io.MouseClicked[0];
    const bool byNav = g.ActiveId != id && g.NavActivateId == id;
    const bool byReactivate = g.InputTextReactivateId == id;
    const bool makeActive = userClicked || byNav || byReactivate;
    bool selectAll = false;
    if (makeActive && g.ActiveId != id) {
        // Coming back to the field kept keeps its caret and history, unless its text changed meanwhile.
        const bool recycle = st != nullptr && st->buffer.text() == value;
        if (!recycle) {
            editorState.reset(); // its detach() first, then the new one's attach()
            editorState = std::make_unique<EditorState>();
            st = editorState.get();
            st->id = id;
            st->context = contextKey();
            st->buffer.setOptions(editorOptions(o, readOnly));
            st->buffer.setText(value);
        }
        text_edit::attach({.id = id, .buffer = &st->buffer, .multiline = false});
        st->revertTo = value;
        st->scrollX = 0.0f;
        st->caretAnim = -caretBlinkHold;
        selectAll = o.selectAllOnActivate ||
                    (byNav && (!recycle || (g.NavActivateFlags & ImGuiActivateFlags_TryToPreserveState) == 0)) ||
                    (userClicked && io.KeyCtrl);
        ImGui::SetActiveID(id, window);
        ImGui::SetFocusID(id, window);
        ImGui::FocusWindow(window);
        if (byNav) ImGui::SetNavCursorVisibleAfterMove();
    }
    if (g.ActiveId == id && st == nullptr) ImGui::ClearActiveID(); // made active by something else: nothing to edit

    if (g.ActiveId == id) {
        // The keys an input owns; the others are asked for through Shortcut() below, routed to it as the active item.
        for (const ImGuiKey key : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_Delete, ImGuiKey_Backspace,
                                   ImGuiKey_Home, ImGuiKey_End})
            ImGui::SetKeyOwner(key, id);
        if (userClicked) ImGui::SetKeyOwner(ImGuiKey_MouseLeft, id);
        g.ActiveIdUsingNavDirMask |= (1 << ImGuiDir_Left) | (1 << ImGuiDir_Right);
        if (o.ownVerticalArrows) {
            g.ActiveIdUsingNavDirMask |= (1 << ImGuiDir_Up) | (1 << ImGuiDir_Down);
            ImGui::SetKeyOwner(ImGuiKey_UpArrow, id);
            ImGui::SetKeyOwner(ImGuiKey_DownArrow, id);
        }
        if (osx) ImGui::SetKeyOwner(ImGuiMod_Alt, id);

        st->seenFrame = ImGui::GetFrameCount();
        st->buffer.setOptions(editorOptions(o, readOnly));
        text::EditBuffer& b = st->buffer;
        if (wasActive && b.selection() != st->drawn) { // selected through text_edit::select() (the web's keyboard)
            st->follow = true;
            st->caretAnim = -caretBlinkHold;
        }
        if (o.reload == FieldReload::SelectAll) {
            b.setTextSelectAll(value);
        } else if (o.reload == FieldReload::KeepCaret) {
            b.setText(value);
            b.select(b.caret(), b.caret());
        } else if (readOnly) {
            b.setText(value); // a read-only field shows its value as it is (nothing when it is the same)
        }
    }

    // A click elsewhere ends the editing.
    bool clearActive = g.ActiveId == id && io.MouseClicked[0] && !makeActive;
    bool accepted = false, revert = false;

    if (g.ActiveId == id) {
        text::EditBuffer& b = st->buffer;
        // Hovering another item doesn't end the editing; pressing it does.
        g.ActiveIdAllowOverlap = !io.MouseDown[0];
        st->layout.update(b.displayText(), b.revision(), editorLayoutStyle(o.password));
        const float mouseX = io.MousePos.x - frame.Min.x - style.FramePadding.x + st->scrollX;
        const auto mouseOffset = [&] { return st->layout.offsetAt(mouseX, g.FontSize * 0.5f).offset; };
        const bool touch = io.MouseSource == ImGuiMouseSource_TouchScreen;
        if (selectAll) {
            b.selectAll();
            st->selectAllLock = true;
        } else if (hovered && io.MouseClickedCount[0] >= 2 && !io.KeyShift) {
            const std::uint32_t at = mouseOffset();
            if ((io.MouseClickedCount[0] - 2) % 2 == 0) {
                b.selectWordAt(at);
                editorStartUnit(*st, EditorUnit::Word);
            } else {
                b.selectAll();
                editorStartUnit(*st, EditorUnit::All);
            }
            st->pressed = true;
            st->pressByTouch = touch;
            st->touch = EditorTouch::None;
            st->caretAnim = -caretBlinkHold;
        } else if (io.MouseClicked[0] && !st->selectAllLock) {
            if (hovered) {
                const std::uint32_t at = mouseOffset();
                b.moveTo(at, io.KeyShift);
                editorStartUnit(*st, EditorUnit::Character);
                st->unitAnchor = {b.selection().anchor, b.selection().anchor};
                st->pressed = true;
                st->pressByTouch = touch;
                st->touch = touch ? EditorTouch::Watching : EditorTouch::None;
                st->touched = at;
                st->caretAnim = -caretBlinkHold;
            }
        } else if (io.MouseDown[0] && st->pressed && !st->selectAllLock) {
            if (st->pressByTouch) {
                // A finger: a drag is a scroll's (touch_scroll takes it), a long press selects the word.
                const float slop = dp(touch::slopDp);
                if (st->touch == EditorTouch::Watching) {
                    const float left = touch::longPress - io.MouseDownDuration[0];
                    if (touch::owner() != 0 || io.MouseDragMaxDistanceSqr[0] > slop * slop) {
                        st->touch = EditorTouch::None;
                    } else if (left > 0.0f) {
                        requestFrameAfter(static_cast<double>(left));
                    } else {
                        touch::claimPress(); // the finger is the selection's from here on: no view scrolls with it
                        b.selectWordAt(st->touched);
                        editorStartUnit(*st, EditorUnit::Word);
                        st->touch = EditorTouch::Selecting;
                        st->follow = true;
                        st->caretAnim = -caretBlinkHold;
                    }
                } else if (st->touch == EditorTouch::Selecting &&
                           (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
                    editorDragTo(*st, mouseOffset());
                    st->follow = true;
                    st->caretAnim = -caretBlinkHold;
                }
            } else if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
                editorDragTo(*st, mouseOffset());
                st->follow = true;
                st->caretAnim = -caretBlinkHold;
            }
        }
        if (!io.MouseDown[0]) {
            st->pressed = false;
            st->touch = EditorTouch::None;
            st->selectAllLock = false;
        }

        // Typed characters (Ctrl's are shortcuts, but AltGr's, which is Ctrl + Alt, are characters). Taken even when
        // they don't go in, as InputText takes them.
        const bool ignoreCharacters = (io.KeyCtrl && !io.KeyAlt) || (osx && io.KeyCtrl);
        if (io.InputQueueCharacters.Size > 0) {
            if (!ignoreCharacters && !readOnly && !byNav) {
                for (const ImWchar c : io.InputQueueCharacters) {
                    const auto code = static_cast<unsigned int>(c);
                    if (!editorTypable(code)) continue;
                    std::array<char, 5> utf8{};
                    const int n = ImTextCharToUtf8(utf8.data(), code);
                    if (g.Time - st->editedAt >= editorUndoPause) b.breakUndo();
                    if (b.insert({utf8.data(), static_cast<std::size_t>(n)})) {
                        st->editedAt = g.Time;
                        st->follow = true;
                        st->caretAnim = -caretBlinkHold;
                    }
                }
            }
            io.InputQueueCharacters.resize(0);
        }
    }

    // The other keys, from the frame after the activation on.
    if (g.ActiveId == id && !g.ActiveIdIsJustActivated && !clearActive) {
        text::EditBuffer& b = st->buffer;
        const bool shift = io.KeyShift;
        const bool wordMove = osx ? io.KeyAlt : io.KeyCtrl;
        const bool startEnd = osx && io.KeyCtrl && !io.KeySuper && !io.KeyAlt; // macOS: Cmd + arrows
        if (o.reportArrows) res.arrow = wasActive ? editorArrow() : ArrowKey::None;
        // Asked for whether they apply or not, so their routes stay the editor's (a window's Ctrl + A doesn't fire).
        const auto repeat = ImGuiInputFlags_Repeat;
        const bool cut = (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_X, repeat, id) ||
                          ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_Delete, repeat, id)) &&
                         !readOnly && !o.password;
        const bool copy = (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C, 0, id) ||
                           ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Insert, 0, id)) &&
                          !o.password;
        const bool paste = (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_V, repeat, id) ||
                            ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_Insert, repeat, id)) &&
                           !readOnly;
        const bool undo = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, repeat, id) && !readOnly;
        const bool redo = (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, repeat, id) ||
                           ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, repeat, id)) &&
                          !readOnly;
        const bool selectAllKey = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_A, 0, id);
        const bool enter =
            ImGui::Shortcut(ImGuiKey_Enter, repeat, id) || ImGui::Shortcut(ImGuiKey_KeypadEnter, repeat, id);
        const bool ctrlEnter = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Enter, repeat, id) ||
                               ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_KeypadEnter, repeat, id);
        const bool shiftEnter = ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_Enter, repeat, id) ||
                                ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_KeypadEnter, repeat, id);
        const bool cancel = ImGui::Shortcut(ImGuiKey_Escape, repeat, id);
        // Typing or erasing after a pause is an undo step of its own.
        const auto erasing = [&] {
            if (g.Time - st->editedAt >= editorUndoPause) b.breakUndo();
        };
        const auto edited = [&](bool did) {
            if (did) st->editedAt = g.Time;
        };
        bool moved = true; // the caret moved or the text changed: it shows, and the view follows it
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
            if (res.arrow == ArrowKey::Left)
                moved = false;
            else if (startEnd)
                b.moveToParagraphStart(shift);
            else if (wordMove)
                b.moveToPreviousWord(shift);
            else
                b.moveToPreviousCluster(shift);
        } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
            if (res.arrow == ArrowKey::Right)
                moved = false;
            else if (startEnd)
                b.moveToParagraphEnd(shift);
            else if (wordMove)
                b.moveToNextWord(shift);
            else
                b.moveToNextCluster(shift);
        } else if (ImGui::IsKeyPressed(ImGuiKey_Home)) {
            if (io.KeyCtrl)
                b.moveToTextStart(shift);
            else
                b.moveToParagraphStart(shift);
        } else if (ImGui::IsKeyPressed(ImGuiKey_End)) {
            if (io.KeyCtrl)
                b.moveToTextEnd(shift);
            else
                b.moveToParagraphEnd(shift);
        } else if (ImGui::IsKeyPressed(ImGuiKey_Delete) && !readOnly && !cut) {
            erasing();
            edited(wordMove ? b.eraseWordForward() : b.eraseForward());
        } else if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && !readOnly) {
            erasing();
            if (wordMove) {
                edited(b.eraseWordBackward());
            } else if (osx && io.KeyCtrl && !io.KeyAlt && !io.KeySuper && !b.hasSelection()) {
                b.moveToParagraphStart(true); // macOS: Cmd + Backspace erases to the line's start
                edited(b.eraseSelection());
            } else {
                edited(b.eraseBackward());
            }
        } else if (enter || ctrlEnter || shiftEnter) {
            accepted = clearActive = true;
            if (io.ConfigInputTextEnterKeepActive && !ctrlEnter && !shiftEnter) {
                b.selectAll();
                g.InputTextReactivateId = id; // active again on the next frame, everything selected
            }
            moved = false;
        } else if (cancel) {
            clearActive = revert = true;
            moved = false;
        } else if (undo || redo) {
            if (undo)
                b.undo();
            else
                b.redo();
        } else if (selectAllKey) {
            b.selectAll();
        } else if (cut || copy) {
            // A single line without a selection copies (and cuts) all of it.
            const std::string_view taken = b.hasSelection() ? b.selectedText() : std::string_view{b.text()};
            ImGui::SetClipboardText(std::string{taken}.c_str());
            if (cut) {
                if (!b.hasSelection()) b.selectAll();
                edited(b.eraseSelection());
            }
        } else if (paste) {
            if (const char* clipboard = ImGui::GetClipboardText()) {
                // A tab isn't typed in a single line, pasted neither (ImGui's filter): a line break becomes a space.
                std::string pasted{clipboard};
                std::erase(pasted, '\t');
                edited(b.insert(pasted, text::EditBuffer::Input::Pasted));
            }
        } else {
            moved = false;
        }
        if (moved) {
            st->follow = true;
            st->caretAnim = -caretBlinkHold;
        }
    } else if (g.ActiveId == id && o.reportArrows && wasActive) {
        res.arrow = editorArrow();
    }

    // Escape puts back the text the editing began with; the value follows the editor's text (ImGui's live edit).
    if (g.ActiveId == id) {
        text::EditBuffer& b = st->buffer;
        if (revert && !readOnly) b.setText(st->revertTo);
        if (!readOnly && value != b.text()) {
            value = b.text();
            res.changed = true;
        }
        if (o.filter) {
            // The filter may refer to the caller's frame: not kept past this call.
            text::EditBuffer::Options kept = b.options();
            kept.filter = nullptr;
            b.setOptions(std::move(kept));
        }
    }
    res.accepted = accepted;
    res.canceled = revert;
    if (g.ActiveId == id && clearActive) ImGui::ClearActiveID();

    // ---- drawing, as InputText draws a single line
    ImGui::RenderNavCursor(frame, id);
    ImGui::RenderFrame(frame.Min, frame.Max, ImGui::GetColorU32(ImGuiCol_FrameBg), true, style.FrameRounding);
    ImDrawList* dl = window->DrawList;
    const ImVec2 drawPos{frame.Min.x + style.FramePadding.x, frame.Min.y + style.FramePadding.y};
    const ImVec4 clip{frame.Min.x, frame.Min.y, frame.Max.x, frame.Max.y};
    const bool editing = g.ActiveId == id && st != nullptr;
    const std::string_view shown = editing && !readOnly ? st->buffer.displayText() : std::string_view{value};
    const bool showHint = !o.hint.empty() && shown.empty();
    const bool bullets = o.password && !showHint;
    ImFont* font = ImGui::GetFont();
    const ImU32 textColor = ImGui::GetColorU32(showHint ? ImGuiCol_TextDisabled : ImGuiCol_Text);
    if (!editing) {
        if (showHint)
            editorDrawLine(dl, font, g.FontSize, drawPos, textColor, o.hint, clip);
        else if (bullets)
            editorDrawLine(dl, font, g.FontSize, drawPos, textColor, editorBullets(shown), clip);
        else
            editorDrawLine(dl, font, g.FontSize, drawPos, textColor, shown, clip);
    } else {
        text::EditBuffer& b = st->buffer;
        text::EditLayout& l = st->layout;
        l.update(b.displayText(), b.revision(), editorLayoutStyle(o.password));
        const text::EditBuffer::Selection sel = b.displaySelection();
        st->drawn = b.selection();
        const float caretX = l.caretPos({.offset = sel.caret}).x;
        if (st->follow) {
            // Scrolls by a quarter of the width to keep the caret in view.
            const float step = frameSize.x * 0.25f, visible = frameSize.x - style.FramePadding.x;
            if (caretX < st->scrollX)
                st->scrollX = std::trunc(std::max(0.0f, caretX - step));
            else if (caretX - visible >= st->scrollX)
                st->scrollX = std::trunc(caretX - visible + step);
            st->follow = false;
        }
        if (!sel.empty()) {
            std::vector<text::EditLayout::Rect> rects;
            l.selectionRects(sel.begin(), sel.end(), 0.0f, g.FontSize, rects);
            const ImU32 color = ImGui::GetColorU32(ImGuiCol_TextSelectedBg);
            for (const text::EditLayout::Rect& r : rects) {
                // InputText's single-line selection: a pixel above the text and two below it.
                ImRect box;
                box.Min.x = drawPos.x - st->scrollX + editorCeil(r.min.x);
                box.Max.x = box.Min.x + editorCeil(r.max.x - r.min.x);
                box.Min.y = drawPos.y - 1.0f;
                box.Max.y = drawPos.y + g.FontSize + 2.0f;
                box.ClipWith(frame);
                dl->AddRectFilled(box.Min, box.Max, color);
            }
        }
        const ImVec2 origin{drawPos.x - st->scrollX, drawPos.y};
        if (showHint) {
            editorDrawLine(dl, font, g.FontSize, origin, textColor, o.hint, clip);
        } else if (bullets) {
            std::string scratch;
            editorDrawLine(dl, font, g.FontSize, origin, textColor, l.lineText(0, scratch), clip);
        } else {
            editorDrawLine(dl, font, g.FontSize, origin, textColor, b.displayText(), clip);
        }
        // The caret, blinking.
        st->caretAnim += io.DeltaTime;
        const bool caretShown = !io.ConfigInputTextCursorBlink || st->caretAnim <= 0.0f ||
                                std::fmod(st->caretAnim, caretBlinkPeriod) <= caretBlinkOn;
        const ImVec2 caret{std::trunc(drawPos.x + caretX - st->scrollX), std::trunc(drawPos.y + g.FontSize)};
        const ImRect caretRect{caret.x, caret.y - g.FontSize + 1.0f, caret.x + 1.0f, caret.y - 1.0f};
        if (caretShown && caretRect.Overlaps(frame))
            dl->AddLineV(caretRect.Min.x, caretRect.Min.y, caretRect.Max.y,
                         ImGui::GetColorU32(ImGuiCol_InputTextCursor), style.InputTextCursorSize,
                         ImDrawFlags_StrokeInside);
        // Where the IME shows (a pixel left, so its own caret covers this one), and the platform's text input on; not
        // for a field that takes no text.
        if (!readOnly) {
            ImGuiPlatformImeData& ime = g.PlatformImeData;
            ime.WantVisible = true;
            ime.WantTextInput = true;
            ime.InputPos = {caret.x - 1.0f, caret.y - g.FontSize};
            ime.InputLineHeight = g.FontSize;
            ime.ViewportId = window->Viewport->ID;
        }
    }
    if (res.changed) ImGui::MarkItemEdited(id);
    return res;
}

} // namespace imlui::widgets
