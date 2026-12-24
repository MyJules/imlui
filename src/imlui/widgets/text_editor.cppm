// imlui's own text editor: an ImGui item that edits a std::string, in place of ImGui's InputText: a single line (every
// skin's text field, through widgets::textFieldInput, a spin box's number, widgets::spinBoxInput, and the time picker's
// boxes) and several lines (every skin's TextArea, textAreaEditor()).
//
// It behaves as ImGui's InputText (imgui_widgets.cpp, InputTextEx) does, which it was checked against: it is a tab stop
// (ImGuiItemFlags_Inputable) and activates on a click, a Tab, keyboard navigation (Enter or Space on it) and
// SetKeyboardFocusHere(), a single line's with the text selected; it ends with a click elsewhere, Tab, Enter (a single
// line's; Ctrl + Enter a multi-line one's: accepted), Escape (canceled: the text goes back to what it was when the
// editing began) and the window losing the focus. While active it owns the keys an input owns, takes the typed
// characters (io.InputQueueCharacters) through ImGui's filters, edits by ImGui's keys (macOS's too,
// io.ConfigMacOSXBehaviors), keeps the caret in view, blinks the caret (asking for the frame of each blink only:
// secondsToCaretBlink), and sets ImGui's IME data (g.PlatformImeData,
// so io.WantTextInput) as InputText does. The value is written back as it is edited (ImGui's live edit), and a text the
// caller sets while it is edited is shown only when it says so (TextEditorOptions::reload); otherwise the editor writes
// its own text back.
//
// An input method's composition (imlui.input.text_edit_state's, which the platform reports) is shown inline in place of
// the selection, underlined in the text's color (the part being converted twice as thick), the caret where the input
// method puts it; the IME data then point at its start (or the converted part's), where the candidates show. It isn't
// the value: the value, the change it reports and the undo history only get the text the input method commits, which
// comes typed (one undo step). While it composes the input method owns the keys: the editor edits nothing with them,
// but Escape drops the composition. A click, Escape, the editing ending all cancel it, as SDL does when the text input
// stops (and the platform cancels the input method's: text_edit::cancelComposition()). A password field doesn't show it
// (what it commits goes in), a read-only one takes none.
//
// What is edited lives in one EditorState (an EditBuffer: the text, the selection, the undo history; an EditLayout:
// where the caret and the selection are), for the field being edited: made when a field activates, kept a few frames
// after it ends (Tab to a button and Shift + Tab back keep the caret, as ImGui keeps its state) and dropped then, or
// when another field activates. So the undo history lives while the field is edited, as ImGui's does. A single line not
// being edited draws its string (text::addText, so the shaper draws what it takes) and keeps nothing.
// imlui.input.text_edit_state tells the rest of imlui about the field being edited.
//
// Several lines. The text scrolls in a child window of the item's ID, as InputTextMultiline's does, so the scrollbar,
// the wheel and a finger (imlui.runtime.touch_scroll: a drag, a fling, the views around it taking what it can't) scroll
// it as any view; where it is scrolled is the child window's (ImGui keeps it, and the element's windows::Owner deletes
// it with the element: the caller notes the child, windows::noteChildWindowsSince). Long lines wrap at the view's width
// (TextEditorOptions::wrap), less a vertical scrollbar while one shows: ImGui decides that from the last frame's
// content, and a narrower width never makes fewer lines, so it can't flip back and forth. Unwrapped, a line scrolls
// sideways to the caret as a single line does (no scrollbar, as InputText). Lines are TextEditorOptions::lineAdvance
// apart (the design's line height, as text::text spaces its lines), each one's letters centered in it; only the lines
// in view are laid out and drawn (EditLayout::visibleLines), and an inactive field's layout is kept in a small cache
// (areaLayouts: an LRU of 16, by item, dropped after 120 frames unused, its text told apart by a hash) so a long text
// isn't laid out again every frame. Dragging the scrollbar or a finger scrolling the view doesn't end the editing: it
// goes on once they let go, as InputText's does.
//
// Mouse: a click puts the caret, a drag selects (and scrolls, on as long as the mouse is held past an edge), a double
// click selects a word and a drag after it goes by words, a triple click selects all (several lines: the paragraph, and
// a drag goes by paragraphs), Shift + click extends. Under a finger a tap puts the caret (when the finger is let go: a
// drag is left to the views that scroll, and leaves the caret where it was), and a long press selects the word (a drag
// after it goes by words), as selectable text does.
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
    /// Shows a '*' for each character, copies and cuts nothing, and moves by words over the whole text. Several lines
    /// keep their line breaks and don't wrap.
    bool password = false;
    /// Selectable and copyable, not editable (also with ImGuiItemFlags_ReadOnly).
    bool readOnly = false;
    /// Every activation (a click too) selects the whole text (ImGui's AutoSelectAll).
    bool selectAllOnActivate = false;
    /// The plain Left and Right keys (no modifier, repeats too) are reported in TextEditorResult::arrow, the caret
    /// staying where it is; Up and Down too, with ownVerticalArrows. A single line's.
    bool reportArrows = false;
    /// Up and Down are the editor's while it is active: keyboard navigation doesn't move the focus with them (several
    /// lines own them anyway).
    bool ownVerticalArrows = false;
    /// The value set from outside while it is edited: shown, all selected or the caret kept. EditBuffer::setText clears
    /// the undo history: a reload starts a new one.
    FieldReload reload = FieldReload::None;
    /// At most this many characters typed or pasted.
    std::optional<std::uint32_t> maxLength = std::nullopt;
    /// Whether a character typed or pasted may go in; empty: all may. Called only during the editor's call.
    std::function<bool(char32_t)> filter = nullptr;
    /// The field's own buffer, kept by the caller: the editor edits it (making it at the first activation when it is
    /// null), so its undo history and selection last as long as the caller keeps it, not only while it is edited.
    /// Null: a buffer of the editor's own, dropped a while after the editing ends.
    TextEditSession* session = nullptr;
    /// Several lines: long lines wrap at the view's width; false: they scroll sideways.
    bool wrap = true;
    /// Several lines: pixels from a line's top to the next one's (the text style's lineAdvance(), whole pixels); 0 or
    /// less than the font size: the font size, ImGui's.
    float lineAdvance = 0.0f;
};

/// What a text editor did this frame. ImGui's item queries tell the rest (IsItemActive, IsItemHovered,
/// IsItemActivated, IsItemDeactivated, IsItemDeactivatedAfterEdit, IsItemEdited).
struct TextEditorResult {
    bool changed = false;            ///< the value was written (an edit, or Escape putting it back)
    bool accepted = false;           ///< Enter (several lines: Ctrl + Enter) ended the editing
    bool canceled = false;           ///< Escape ended the editing
    ArrowKey arrow = ArrowKey::None; ///< TextEditorOptions::reportArrows
};

/// Edits `value` in a single-line item `id` at the cursor, `width` wide (ImGui's item width rules: 0 the default, < 0
/// the available width less that) and the font's height with the frame padding (ImGui's FramePadding, the frame drawn
/// in ImGuiCol_FrameBg as InputText draws it). The text is in ImGuiCol_Text, the selection in ImGuiCol_TextSelectedBg,
/// the caret in ImGuiCol_InputTextCursor.
TextEditorResult textEditor(const char* id, std::string& value, float width, const TextEditorOptions& o = {});
/// Edits `value` in a multi-line item `id` at the cursor, `size` large (ImGui's item size rules; a height of 0: eight
/// lines), as textEditor() does, its text in a child window of the item's ID (ImGuiCol_FrameBg its background, the
/// frame's rounding and border size its own, FramePadding around the text). Enter types a line break, Ctrl + Enter
/// ends the editing; Up, Down, Page Up and Page Down move by lines, Home and End to a visual line's ends.
TextEditorResult textAreaEditor(const char* id, std::string& value, ImVec2 size, const TextEditorOptions& o = {});
/// Drops what is kept of the editor of item `id` when it isn't active: its next activation starts afresh (a focus
/// request selects the whole text, which a kept editor's caret would otherwise stay instead of).
void forgetTextEditor(ImGuiID id);
/// How many paragraphs the layout of the multi-line editor `id` measured (text::EditLayout::paragraphsMeasured): its
/// editor's while it is edited, else the one it is drawn with; 0 when it has none. For tests.
[[nodiscard]] std::size_t textAreaParagraphsMeasured(ImGuiID id);
/// Seconds until a caret drawn with blink time `caretAnim` (the editor's, or ImGui's ImGuiInputTextState::CursorAnim:
/// the same blink) turns on or off, a few milliseconds past that edge so the frame finds it turned; +infinity when the
/// caret doesn't blink (io.ConfigInputTextCursorBlink off). For requestFrameAfter: a field idling with the focus renders
/// a frame at each edge, not more.
[[nodiscard]] double secondsToCaretBlink(float caretAnim);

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
/// How late (seconds) the frame for a caret blink is asked for: past the edge whatever the rounding of the blink time
/// (a float summed from the frames' DeltaTime), so that frame doesn't find the caret a hair short of it and ask again.
constexpr double caretBlinkLate = 0.005;
/// What a password shows for each character: ImGui's (PushPasswordFont).
constexpr char editorBullet = '*';
/// A longer text is drawn from its first character in view, not from its start.
constexpr std::size_t editorCullBytes = 512;
/// The layouts of inactive multi-line fields kept at most (areaLayouts).
constexpr std::size_t areaLayoutsKept = 16;
/// The line under a composition, and under the part of it being converted (dp).
constexpr float compositionLineDp = 1.0f, compositionTargetLineDp = 2.0f;

/// What a drag of the press selects by: characters, words (after a double click or a long press), paragraphs (after a
/// multi-line triple click), everything (after a single line's triple click).
enum class EditorUnit { Character, Word, Paragraph, All };
/// A finger's press: watched (a tap, a scroll or a long press), or selecting by words after a long press.
enum class EditorTouch { None, Watching, Selecting };

struct EditorState {
    EditorState() = default;
    EditorState(const EditorState&) = delete;
    EditorState& operator=(const EditorState&) = delete;
    EditorState(EditorState&&) = delete;
    EditorState& operator=(EditorState&&) = delete;
    ~EditorState() { text_edit::detach(id); }

    [[nodiscard]] text::EditBuffer& buffer() const { return *edited; }
    /// The buffer holds `value`, set from outside; whether its text changed.
    bool load(std::string_view value) {
        const bool changed = buffer().setText(value);
        madeValid = buffer().text() == value ? std::string_view{} : value;
        madeValidRevision = buffer().textRevision();
        return changed;
    }
    /// Whether the buffer holds `value`: it is its text, or was made valid from it and not edited since.
    [[nodiscard]] bool holds(std::string_view value) const {
        return buffer().text() == value ||
               (!value.empty() && value == madeValid && buffer().textRevision() == madeValidRevision);
    }

    ImGuiID id = 0;
    std::uint64_t context = 0;
    /// What is edited: the field's (TextEditorOptions::session), shared with it, or the editor's own.
    std::shared_ptr<text::EditBuffer> edited = std::make_shared<text::EditBuffer>();
    bool ownBuffer = true; ///< `edited` is the editor's own (counted in its cache), not a field's session's
    text::EditLayout layout;
    std::string revertTo; ///< the value when the editing began: Escape puts it back
    /// The value last loaded where the buffer had to make it valid ("\r\n", invalid UTF-8), else empty, and the
    /// buffer's textRevision() then: until an edit the value isn't the buffer's text, and isn't written back.
    std::string madeValid;
    std::uint64_t madeValidRevision = 0;
    float scrollX = 0.0f;
    float caretAnim = 0.0f; ///< ImGui's CursorAnim
    bool follow = false;    ///< the view scrolls to the caret on the next draw (ImGui's CursorFollow)
    bool selectAllLock = false;
    bool pressed = false; ///< a press that began on the text: a drag selects
    bool pressByTouch = false;
    bool pressActivated = false; ///< the press now held made the field active
    /// Several lines: the scrollbar or a finger scrolls the view of the field being edited; the editing goes on when
    /// they let go.
    bool suspended = false;
    EditorUnit unit = EditorUnit::Character;
    text::EditBuffer::Range unitAnchor; ///< what the press selected first: a drag keeps it selected
    EditorTouch touch = EditorTouch::None;
    text::EditLayout::Position touched; ///< where the finger's press is: the caret's, if it is let go as a tap
    int seenFrame = 0;                 ///< the last frame it was active
    double editedAt = -1e9;            ///< when it was last typed in or erased (ImGui's time)
    text::EditBuffer::Selection drawn; ///< the selection last drawn: another one set from outside is followed
    /// Several lines: the caret's side of a soft wrap (End on a wrapped line stays on it), and the x Up and Down keep
    /// (set by the first of them, dropped by any other move or edit).
    text::EditLayout::Affinity affinity = text::EditLayout::Affinity::Downstream;
    std::optional<float> desiredX;
    /// text_edit::compositionRevision() last taken: the input method's composition is shown once for each change.
    std::uint64_t compositionRevision = 0;
};

std::unique_ptr<EditorState> editorState;

const bool editorRegistered = diag::registerCache(
    "widgets.textEditor", diag::Bound::cap(1),
    [](const diag::CacheContext&) {
        if (!editorState) return diag::CacheSize{.entries = 0, .bytes = 0};
        // A field's session buffer is counted where the field keeps it.
        const text::EditBuffer& b = editorState->buffer();
        const std::size_t buffer = editorState->ownBuffer ? b.text().capacity() + b.historyBytes() : 0;
        return diag::CacheSize{.entries = 1,
                               .bytes = sizeof(EditorState) + editorState->revertTo.capacity() +
                                        editorState->madeValid.capacity() + buffer};
    },
    [] {
        // Kept for coming back to: dropped unless it is being edited.
        if (editorState && (!ImGui::GetCurrentContext() || ImGui::GetActiveID() != editorState->id))
            editorState.reset();
    });

/// The layout an inactive multi-line field is drawn with, kept between frames: its text is told apart by its size and
/// a hash of its bytes (a few hundred microseconds for a megabyte in a debug build), not laid out again.
struct AreaLayout {
    ImGuiID id = 0;
    std::uint64_t context = 0;
    text::EditLayout layout;
    std::size_t bytes = 0;
    std::uint64_t hash = 0;
    std::uint64_t revision = 0;
    int seenFrame = 0;
};

std::vector<std::unique_ptr<AreaLayout>> areaLayouts;

const bool areaLayoutsRegistered = diag::registerCache(
    "widgets.textAreaLayouts", diag::Bound::lru(areaLayoutsKept, editorKeepFrames),
    [](const diag::CacheContext&) {
        std::size_t bytes = 0;
        for (const auto& a : areaLayouts)
            bytes += sizeof(AreaLayout) + a->layout.paragraphCount() * sizeof(std::uint32_t) * 2;
        return diag::CacheSize{.entries = areaLayouts.size(), .bytes = bytes};
    },
    [] { areaLayouts.clear(); });

/// The layout kept for the multi-line field `id` (a new one when there is none), the least recently used one and those
/// unused for editorKeepFrames dropped.
AreaLayout& areaLayout(ImGuiID id) {
    const std::uint64_t context = contextKey();
    const int frame = ImGui::GetFrameCount();
    std::erase_if(areaLayouts, [&](const auto& a) {
        return a->context != context || frame - a->seenFrame > editorKeepFrames || frame < a->seenFrame;
    });
    const auto it = std::ranges::find_if(areaLayouts, [&](const auto& a) { return a->id == id; });
    if (it != areaLayouts.end()) {
        (*it)->seenFrame = frame;
        return **it;
    }
    if (areaLayouts.size() >= areaLayoutsKept)
        areaLayouts.erase(std::ranges::min_element(areaLayouts, {}, [](const auto& a) { return a->seenFrame; }));
    auto& added = areaLayouts.emplace_back(std::make_unique<AreaLayout>());
    added->id = id;
    added->context = context;
    added->seenFrame = frame;
    return *added;
}

/// A hash of `s`, 32 bytes at a time in four lanes (few steps: cheap in a debug build too): tells a text that changed
/// from the one laid out.
std::uint64_t editorHash(std::string_view s) {
    constexpr std::uint64_t multiplier = 0x9E3779B97F4A7C15ULL;
    std::array<std::uint64_t, 4> lanes{s.size(), 1, 2, 3};
    std::size_t at = 0;
    for (std::array<std::uint64_t, 4> words{}; at + sizeof(words) <= s.size(); at += sizeof(words)) {
        std::memcpy(words.data(), s.data() + at, sizeof(words));
        lanes[0] = (lanes[0] ^ words[0]) * multiplier;
        lanes[1] = (lanes[1] ^ words[1]) * multiplier;
        lanes[2] = (lanes[2] ^ words[2]) * multiplier;
        lanes[3] = (lanes[3] ^ words[3]) * multiplier;
    }
    std::uint64_t h = lanes[0] ^ std::rotl(lanes[1], 16) ^ std::rotl(lanes[2], 32) ^ std::rotl(lanes[3], 48);
    for (; at < s.size(); ++at)
        h = (h ^ static_cast<unsigned char>(s[at])) * multiplier;
    return h ^ (h >> 32);
}

/// Drops the editor kept for a field that ended a while ago, or of another context.
void dropStaleEditor() {
    if (!editorState) return;
    const bool otherContext = editorState->context != contextKey();
    const bool stale =
        ImGui::GetActiveID() != editorState->id && ImGui::GetFrameCount() - editorState->seenFrame > editorKeepFrames;
    if (otherContext || stale) editorState.reset();
}

text::EditBuffer::Options editorOptions(const TextEditorOptions& o, bool readOnly, bool multiline) {
    return {.singleLine = !multiline,
            .readOnly = readOnly,
            .password = o.password,
            .wordEnds = ImGui::GetIO().ConfigMacOSXBehaviors,
            .maxLength = o.maxLength,
            .filter = o.filter};
}

text::EditLayout::Style editorLayoutStyle(bool password, float advance, float wrapWidth) {
    return {.font = ImGui::GetFont(),
            .size = ImGui::GetFontSize(),
            .lineAdvance = advance,
            .wrapWidth = wrapWidth,
            .bullet = password ? static_cast<unsigned int>(editorBullet) : 0u};
}

/// ImGui::CalcTextSize's rounding of a width: up to a whole pixel.
float editorCeil(float w) { return std::trunc(w + 0.99999f); }

/// Whether a typed character goes in, as ImGui's InputTextFilterCharacter decides before its own filters: no control
/// characters (a tab neither: Tab moves the focus; a line break only in several lines), no DEL (macOS's Backspace),
/// nothing of the private use area (keys some backends send as characters).
bool editorTypable(unsigned int c, bool multiline) {
    if (c == '\n') return multiline;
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
/// InputText clips it, measured and drawn as `how` says (an EditLayout line's LineRange::shaping). A long line not
/// shaped is drawn from its first character in view to its last.
void editorDrawLine(ImDrawList* dl, ImFont* font, float size, ImVec2 origin, ImU32 color, std::string_view s,
                    const ImVec4& clip, text::Shaping how = text::Shaping::Auto) {
    if (s.empty() || (color & imgui::colAlphaMask) == 0) return;
    if (how == text::Shaping::Always ? text::shaper() != nullptr : text::shapes(font, s)) {
        dl->PushClipRect({clip.x, clip.y}, {clip.z, clip.w}, true);
        text::addText(dl, font, size, origin, color, s, 0.0f, how);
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
    text::EditBuffer& b = st.buffer();
    switch (st.unit) {
    case EditorUnit::Character: b.moveTo(offset, true); break;
    case EditorUnit::All: break;
    case EditorUnit::Word:
    case EditorUnit::Paragraph: {
        if (st.unit == EditorUnit::Word)
            b.selectWordAt(offset);
        else
            b.selectParagraphAt(offset);
        const text::EditBuffer::Selection unit = b.selection();
        if (offset < st.unitAnchor.begin)
            b.select(st.unitAnchor.end, unit.begin());
        else
            b.select(st.unitAnchor.begin, unit.end());
        break;
    }
    }
}

/// The press's first unit: what is selected now.
void editorStartUnit(EditorState& st, EditorUnit unit) {
    const text::EditBuffer::Selection s = st.buffer().selection();
    st.unit = unit;
    st.unitAnchor = {s.begin(), s.end()};
}

/// Underlines the composition being shown in `b`, laid out in `l`: a thin line in `color` under all of it, a thick one
/// under the part the input method converts (`c`'s target). `top` is the text's top left on the screen (scrolled),
/// `lead` how far below a line's top its letters are; only the lines in the band [bandTop, bandBottom) of the text, and
/// what shows in `clip`.
void editorUnderlineComposition(ImDrawList* dl, const text::EditBuffer& b, const text::EditLayout& l,
                                const text_edit::Composition& c, ImVec2 top, float lead, float bandTop,
                                float bandBottom, const ImRect& clip, ImU32 color) {
    const text::EditBuffer::Range range = b.compositionRange();
    const float fontSize = ImGui::GetFontSize();
    std::vector<text::EditLayout::Rect> rects;
    const auto underline = [&](std::uint32_t from, std::uint32_t to, float thickness) {
        rects.clear();
        l.selectionRects(from, to, bandTop, bandBottom, rects);
        for (const text::EditLayout::Rect& r : rects) {
            const float bottom = std::trunc(top.y + r.min.y + lead + fontSize);
            ImRect box{top.x + editorCeil(r.min.x), bottom - thickness, 0.0f, bottom};
            box.Max.x = box.Min.x + editorCeil(r.max.x - r.min.x);
            box.ClipWith(clip);
            if (box.Min.x < box.Max.x) dl->AddRectFilled(box.Min, box.Max, color);
        }
    };
    underline(range.begin, range.end, std::max(1.0f, std::round(dp(compositionLineDp))));
    // The converted part, as the input method counts it in its text (the buffer's is the same but for an invalid byte).
    const std::uint32_t from = std::min(range.begin + c.targetBegin, range.end);
    const std::uint32_t to = std::min(range.begin + c.targetEnd, range.end);
    const auto snapped = [&](std::uint32_t at) {
        return static_cast<std::uint32_t>(text::clusterStart(b.displayText(), at));
    };
    if (from < to) underline(snapped(from), snapped(to), std::max(1.0f, std::round(dp(compositionTargetLineDp))));
}

/// Where the input method's candidates show while it composes: the start of the part it converts, or of the
/// composition (an offset in the buffer's displayText()).
std::uint32_t editorCompositionAnchor(const text::EditBuffer& b) {
    const text::EditBuffer::Range range = b.compositionRange();
    const text_edit::Composition& c = text_edit::composition();
    return c.targetBegin < c.targetEnd ? std::min(range.begin + c.targetBegin, range.end) : range.begin;
}

/// Where a multi-line editor's text is: in its child window, `origin` the screen position of the text's top left (the
/// frame padding in, not scrolled), `scroll` how far it is scrolled, `clip` what shows of it.
struct EditorView {
    ImGuiWindow* window = nullptr; ///< the child window (a single line: the item's)
    ImVec2 origin{};
    ImVec2 scroll{};
    ImVec2 inner{}; ///< the view's size, less a vertical scrollbar
    ImVec4 clip{};
    float scrollMaxY = 0.0f;
};

/// The editor's item, as InputTextEx makes it. Several lines open a group and a child window (`view.window`), which
/// editorEnd() closes. False when it isn't submitted (clipped, or the window skips its items): nothing is left open.
bool editorBegin(const char* label, ImVec2 sizeArg, float lineHeight, bool multiline, ImGuiID& id, ImRect& frame,
                 EditorView& view) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* window = g.CurrentWindow;
    const ImGuiStyle& style = g.Style;
    if (multiline) ImGui::BeginGroup(); // before the ID: the group takes the child window's scrollbar in
    id = window->GetID(label);
    const ImVec2 frameSize = ImGui::CalcItemSize(
        sizeArg, ImGui::CalcItemWidth(), (multiline ? lineHeight * 8.0f : g.FontSize) + style.FramePadding.y * 2.0f);
    const ImVec2 pos = window->DC.CursorPos;
    frame = {pos, {pos.x + frameSize.x, pos.y + frameSize.y}};
    if (!multiline) {
        ImGui::ItemSize(frame, style.FramePadding.y);
        view = {.window = window, .inner = frameSize};
        return ImGui::ItemAdd(frame, id, &frame, ImGuiItemFlags_Inputable);
    }
    ImGui::ItemSize(frame, style.FramePadding.y);
    const bool keep =
        g.ActiveId == id || g.NavActivateId == id || (editorState && editorState->id == id && editorState->suspended);
    if (!ImGui::ItemAdd(frame, id, &frame, ImGuiItemFlags_Inputable) && !keep) {
        ImGui::EndGroup();
        return false;
    }
    const auto item = g.LastItemData;
    window->DC.CursorPos = pos;
    // A finger's scroll of this frame: applied once the window began (a field's view isn't scrolled by the app).
    const ImVec2 touchMove = touch::scrollDelta(id);
    // Not activated again by the navigation in BeginChild while it is active.
    const ImGuiID navActivate = g.NavActivateId;
    if (g.ActiveId == id) g.NavActivateId = 0;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, style.Colors[ImGuiCol_FrameBg]);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, style.FrameRounding);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, style.FrameBorderSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0.0f, 0.0f}); // the hover reaches the padding's edges
    const bool shown = ImGui::BeginChildEx(label, id, frameSize, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoMove);
    g.NavActivateId = navActivate;
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
    if (!shown && !keep) {
        ImGui::EndChild();
        ImGui::EndGroup();
        return false;
    }
    ImGuiWindow* child = g.CurrentWindow;
    child->DC.NavLayersActiveMaskNext |= static_cast<short>(1 << child->DC.NavLayerCurrent); // EndChild's nav item
    child->DC.CursorPos.x += style.FramePadding.x;
    child->DC.CursorPos.y += style.FramePadding.y;
    view.window = child;
    view.origin = {child->DC.CursorPos.x + child->Scroll.x, child->DC.CursorPos.y + child->Scroll.y};
    view.scrollMaxY = child->ScrollMax.y;
    view.scroll = {0.0f, std::clamp(child->Scroll.y + touchMove.y, 0.0f, std::max(0.0f, view.scrollMaxY))};
    view.inner = {frameSize.x - child->ScrollbarSizes.x, frameSize.y - child->ScrollbarSizes.y};
    ImRect clip{frame.Min, {frame.Min.x + view.inner.x, frame.Min.y + view.inner.y}};
    clip.ClipWith(child->ClipRect);
    view.clip = {clip.Min.x, clip.Min.y, clip.Max.x, clip.Max.y};
    // The item is the editor's again (BeginChild made the child window the last item).
    g.LastItemData.ID = id;
    g.LastItemData.ItemFlags = item.ItemFlags;
    g.LastItemData.StatusFlags = item.StatusFlags;
    // Touch: the view scrolls with a finger, nested in the views around it.
    const bool over = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    touch::scrolled(id, view.scroll, {0.0f, view.scrollMaxY}, child->InnerRect.GetSize());
    touch::offer(id, over, false, view.scrollMaxY > 0.0f);
    touch::holdActive(id);
    touch::wheelOver(child->ID, over, view.scroll, {0.0f, view.scrollMaxY});
    (void)touch::overscroll(id); // not drawn: the text stops at its ends
    return true;
}

/// Closes what editorBegin() opened for several lines: the child window, as tall as the text (`textHeight`) with the
/// frame padding around it, scrolled to `view.scroll`, and the group; the item is the editor's again.
void editorEnd(ImGuiID id, const EditorView& view, float textHeight) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* child = view.window;
    child->Scroll.y = view.scroll.y;
    auto item = g.LastItemData;
    ImGui::Dummy({0.0f, textHeight + g.Style.FramePadding.y});
    // A focus request reaches the editor's item through the child's (EndChild's), not a tab stop of its own.
    g.NextItemData.ItemFlagsSet |= static_cast<ImGuiItemFlags>(ImGuiItemFlags_Inputable) | ImGuiItemFlags_NoTabStop;
    ImGui::EndChild();
    item.StatusFlags |= g.LastItemData.StatusFlags & ImGuiItemStatusFlags_HoveredWindow;
    ImGui::EndGroup();
    if (g.LastItemData.ID == 0 || g.LastItemData.ID != ImGui::GetWindowScrollbarID(child, ImGuiAxis_Y)) {
        g.LastItemData.ID = id;
        g.LastItemData.ItemFlags = item.ItemFlags;
        g.LastItemData.StatusFlags = item.StatusFlags;
    }
}

/// The editor of both kinds: a single line (`multiline` false) or several.
TextEditorResult editorItem(const char* label, std::string& value, ImVec2 sizeArg, const TextEditorOptions& o,
                            bool multiline) {
    TextEditorResult res;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return res;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiIO& io = g.IO;
    const ImGuiStyle& style = g.Style;
    dropStaleEditor();

    const float advance = multiline ? std::max(g.FontSize, std::round(o.lineAdvance)) : g.FontSize;
    ImGuiID id = 0;
    ImRect frame;
    EditorView view;
    if (!editorBegin(label, sizeArg, advance, multiline, id, frame, view)) return res;
    bool hovered = ImGui::ItemHoverable(frame, id, g.LastItemData.ItemFlags | ImGuiItemFlags_NoNavDisableMouseHover);
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    if (hovered && g.NavHighlightItemUnderNav) hovered = false;

    const bool readOnly = o.readOnly || (g.LastItemData.ItemFlags & ImGuiItemFlags_ReadOnly) != 0;
    const bool osx = io.ConfigMacOSXBehaviors;
    const int frameCount = ImGui::GetFrameCount();
    EditorState* st = editorState && editorState->id == id ? editorState.get() : nullptr;
    const bool wasActive = g.ActiveId == id && st != nullptr;
    // Wrapped at the view's width less a vertical scrollbar (ImGui shows it from the last frame's content height).
    const bool wraps = multiline && o.wrap && !o.password; // a password's bullets don't wrap
    const float wrapWidth = wraps ? std::max(1.0f, view.inner.x - style.FramePadding.x) : 0.0f;
    const text::EditLayout::Style layoutStyle = editorLayoutStyle(o.password, advance, wrapWidth);

    // Several lines: the scrollbar or a finger scrolling the view of the field being edited holds the editing, which
    // goes on when they let go (not when the press that scrolls it is the one that activated it).
    bool resume = false;
    if (multiline && st != nullptr && g.ActiveId != id) {
        const ImGuiID scrollbar = ImGui::GetWindowScrollbarID(view.window, ImGuiAxis_Y);
        const bool scrolling = (g.ActiveId != 0 && g.ActiveId == scrollbar) || touch::owner() == id;
        if (scrolling && (st->suspended || (st->seenFrame == frameCount - 1 && !st->pressActivated))) {
            st->suspended = true;
            st->seenFrame = frameCount; // kept as long as it scrolls
            st->touch = EditorTouch::None; // the finger scrolls: no tap, its caret isn't placed
            if (st->buffer().composing()) { // the editing is held: so is the input method, which drops it
                st->buffer().cancelComposition();
                text_edit::cancelComposition();
            }
        } else if (st->suspended && g.ActiveId == 0 && !io.MouseDown[0])
            resume = true;
        else if (st->suspended && g.ActiveId != 0 && !scrolling)
            st->suspended = false; // something else took the press
    }

    // Activation: a click, keyboard navigation (Tab, Enter or Space on it, SetKeyboardFocusHere), or Enter again with
    // io.ConfigInputTextEnterKeepActive.
    const bool userClicked = hovered && io.MouseClicked[0];
    const bool byNav = g.ActiveId != id && g.NavActivateId == id;
    const bool byReactivate = g.InputTextReactivateId == id;
    const bool makeActive = userClicked || byNav || byReactivate || resume;
    bool selectAll = false;
    if (makeActive && g.ActiveId != id) {
        if (resume) {
            st->suspended = false;
            text_edit::attach({.id = id, .buffer = &st->buffer(), .multiline = multiline});
        } else {
            // Coming back to the field kept keeps its caret and history, unless its text changed meanwhile. A field
            // with a session keeps them in it: they last as long as it does.
            TextEditSession* session = o.session;
            const bool recycle = st != nullptr && (!session || st->edited == session->buffer) && st->holds(value);
            if (!recycle) {
                editorState.reset(); // its detach() first, then the new one's attach()
                editorState = std::make_unique<EditorState>();
                st = editorState.get();
                st->id = id;
                st->context = contextKey();
                if (session) {
                    if (!session->buffer) session->buffer = std::make_shared<text::EditBuffer>();
                    st->edited = session->buffer;
                    st->ownBuffer = false;
                }
                st->buffer().setOptions(editorOptions(o, readOnly, multiline));
                st->load(value);
            }
            // A selection the field's owner made while it wasn't edited is kept (a click puts the caret anyway).
            const bool keepSelection = session && std::exchange(session->keepSelection, false);
            text_edit::attach({.id = id, .buffer = &st->buffer(), .multiline = multiline});
            st->suspended = false;
            st->revertTo = value;
            st->scrollX = 0.0f;
            st->caretAnim = -caretBlinkHold;
            st->pressActivated = userClicked;
            if (keepSelection && !userClicked) st->follow = true; // the view shows it
            // A single line's text is selected when the keyboard brings it in (InputText's; not several lines').
            selectAll = o.selectAllOnActivate ||
                        (!multiline && !keepSelection &&
                         ((byNav && (!recycle || (g.NavActivateFlags & ImGuiActivateFlags_TryToPreserveState) == 0)) ||
                          (userClicked && io.KeyCtrl)));
        }
        // A composition of before (another field's, or of this one's last editing) isn't this editing's.
        st->buffer().cancelComposition();
        st->compositionRevision = text_edit::compositionRevision();
        ImGui::SetActiveID(id, window);
        ImGui::SetFocusID(id, window);
        ImGui::FocusWindow(window);
        if (byNav) ImGui::SetNavCursorVisibleAfterMove();
        // An Enter held since before (the one that ended the last field, or brought the focus here) doesn't repeat into
        // this editing, as line breaks or as an accept: it counts again once it was let go.
        for (const ImGuiKey key : {ImGuiKey_Enter, ImGuiKey_KeypadEnter})
            if (ImGui::IsKeyDown(key))
                ImGui::SetKeyOwner(key, ImGui::GetID("##heldBefore"), ImGuiInputFlags_LockUntilRelease);
    }
    if (g.ActiveId == id && st == nullptr) ImGui::ClearActiveID(); // made active by something else: nothing to edit

    if (g.ActiveId == id) {
        // The keys an input owns; the others are asked for through Shortcut() below, routed to it as the active item.
        for (const ImGuiKey key : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_Delete, ImGuiKey_Backspace,
                                   ImGuiKey_Home, ImGuiKey_End})
            ImGui::SetKeyOwner(key, id);
        if (userClicked) ImGui::SetKeyOwner(ImGuiKey_MouseLeft, id);
        g.ActiveIdUsingNavDirMask |= (1 << ImGuiDir_Left) | (1 << ImGuiDir_Right);
        if (multiline || o.ownVerticalArrows) {
            g.ActiveIdUsingNavDirMask |= (1 << ImGuiDir_Up) | (1 << ImGuiDir_Down);
            ImGui::SetKeyOwner(ImGuiKey_UpArrow, id);
            ImGui::SetKeyOwner(ImGuiKey_DownArrow, id);
        }
        if (multiline) {
            ImGui::SetKeyOwner(ImGuiKey_PageUp, id);
            ImGui::SetKeyOwner(ImGuiKey_PageDown, id);
        }
        if (osx) ImGui::SetKeyOwner(ImGuiMod_Alt, id);

        st->seenFrame = frameCount;
        st->buffer().setOptions(editorOptions(o, readOnly, multiline));
        text::EditBuffer& b = st->buffer();
        if (wasActive && b.selection() != st->drawn) { // selected through text_edit::select() (the web's keyboard)
            st->follow = true;
            st->caretAnim = -caretBlinkHold;
            st->affinity = text::EditLayout::Affinity::Downstream;
            st->desiredX.reset();
        }
        if (o.reload == FieldReload::SelectAll) {
            st->load(value);
            b.selectAll();
        } else if (o.reload == FieldReload::KeepCaret) {
            if (st->load(value)) b.select(b.caret(), b.caret());
        } else if (readOnly && !st->holds(value)) {
            st->load(value); // a read-only field shows its value as it is
        }
    }

    // A click elsewhere ends the editing.
    bool clearActive = g.ActiveId == id && io.MouseClicked[0] && !makeActive;
    bool accepted = false, revert = false;

    // The layout of the text as it is now (call again after an edit).
    const auto relayout = [&] { st->layout.update(st->buffer().displayText(), st->buffer().revision(), layoutStyle); };
    const auto caretAt = [&] {
        return text::EditLayout::Position{.offset = st->buffer().caret(), .affinity = st->affinity};
    };
    const auto setCaret = [&](text::EditLayout::Position p, bool extend) {
        st->buffer().moveTo(p.offset, extend);
        st->affinity = p.affinity;
    };

    if (g.ActiveId == id) {
        text::EditBuffer& b = st->buffer();
        // Hovering another item doesn't end the editing; pressing it does.
        g.ActiveIdAllowOverlap = !io.MouseDown[0];
        relayout();
        // The mouse in the text's coordinates; a single line's on its middle.
        const ImVec2 mouse{io.MousePos.x - (multiline ? view.origin.x : frame.Min.x + style.FramePadding.x) +
                               st->scrollX,
                           multiline ? io.MousePos.y - view.origin.y + view.scroll.y : g.FontSize * 0.5f};
        // Where it is in the text: the layout is of the text as it is shown, a composition in it.
        const auto mouseAt = [&] {
            text::EditLayout::Position at = st->layout.offsetAt(mouse.x, mouse.y);
            at.offset = b.fromDisplay(at.offset);
            return at;
        };
        const auto mouseOffset = [&] { return mouseAt().offset; };
        const bool touch = io.MouseSource == ImGuiMouseSource_TouchScreen;
        // A press that cancels a composition starts no drag: the text shifts under it as the composition's goes.
        const bool composing = b.composing();
        if (selectAll) {
            b.selectAll();
            st->selectAllLock = true;
        } else if (hovered && io.MouseClickedCount[0] >= 2 && !io.KeyShift) {
            const std::uint32_t at = mouseOffset();
            if ((io.MouseClickedCount[0] - 2) % 2 == 0) {
                b.selectWordAt(at);
                editorStartUnit(*st, EditorUnit::Word);
            } else if (multiline) {
                b.selectParagraphAt(at);
                editorStartUnit(*st, EditorUnit::Paragraph);
            } else {
                b.selectAll();
                editorStartUnit(*st, EditorUnit::All);
            }
            st->affinity = text::EditLayout::Affinity::Downstream;
            st->desiredX.reset();
            st->pressed = !composing;
            st->pressByTouch = touch;
            st->touch = EditorTouch::None;
            st->caretAnim = -caretBlinkHold;
        } else if (io.MouseClicked[0] && !st->selectAllLock) {
            if (hovered) {
                const text::EditLayout::Position at = mouseAt();
                // A finger's press puts the caret only once it is let go as a tap: a drag scrolls (the caret
                // stays), a long press selects the word.
                if (!touch) setCaret(at, io.KeyShift);
                st->desiredX.reset();
                editorStartUnit(*st, EditorUnit::Character);
                st->unitAnchor = {b.selection().anchor, b.selection().anchor};
                st->pressed = touch || !composing; // a finger's cancels it later: as a tap or a long press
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
                        b.selectWordAt(st->touched.offset);
                        editorStartUnit(*st, EditorUnit::Word);
                        st->touch = composing ? EditorTouch::None : EditorTouch::Selecting;
                        st->follow = true;
                        st->caretAnim = -caretBlinkHold;
                    }
                } else if (st->touch == EditorTouch::Selecting &&
                           (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
                    editorDragTo(*st, mouseOffset());
                    st->follow = true;
                    st->caretAnim = -caretBlinkHold;
                }
            } else {
                // Several lines: held past the view's top or bottom edge (or a side of an unwrapped text), the drag
                // goes on selecting, and the view scrolling, on every frame.
                const bool outside =
                    multiline && (io.MousePos.y < view.clip.y || io.MousePos.y >= view.clip.w ||
                                  (!wraps && (io.MousePos.x < view.clip.x || io.MousePos.x >= view.clip.z)));
                if (outside || io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
                    if (st->unit == EditorUnit::Character) {
                        setCaret(mouseAt(), true);
                    } else {
                        editorDragTo(*st, mouseOffset());
                        st->affinity = text::EditLayout::Affinity::Downstream;
                    }
                    st->desiredX.reset();
                    st->follow = true;
                    st->caretAnim = -caretBlinkHold;
                    if (outside) requestFrame();
                }
            }
        }
        if (!io.MouseDown[0]) {
            // A finger let go where it pressed, before a long press: a tap, which puts the caret there.
            const float slop = dp(touch::slopDp);
            if (st->pressed && st->pressByTouch && st->touch == EditorTouch::Watching && touch::owner() == 0 &&
                io.MouseDragMaxDistanceSqr[0] <= slop * slop) {
                setCaret(st->touched, false);
                st->desiredX.reset();
                st->follow = true;
                st->caretAnim = -caretBlinkHold;
            }
            st->pressed = false;
            st->pressActivated = false;
            st->touch = EditorTouch::None;
            st->selectAllLock = false;
        }

        // Typed characters (Ctrl's are shortcuts, but AltGr's, which is Ctrl + Alt, are characters). Taken even when
        // they don't go in, as InputText takes them.
        const bool ignoreCharacters = (io.KeyCtrl && !io.KeyAlt) || (osx && io.KeyCtrl);
        if (io.InputQueueCharacters.Size > 0) {
            if (!ignoreCharacters && !readOnly && !byNav) {
                // The text an input method commits (the composition shown, or one that ended since the last frame) is
                // an undo step of its own.
                const bool committed = b.composing() || text_edit::compositionRevision() != st->compositionRevision;
                if (committed) b.breakUndo();
                for (const ImWchar c : io.InputQueueCharacters) {
                    const auto code = static_cast<unsigned int>(c);
                    if (!editorTypable(code, multiline)) continue;
                    std::array<char, 5> utf8{};
                    const int n = ImTextCharToUtf8(utf8.data(), code);
                    if (g.Time - st->editedAt >= editorUndoPause) b.breakUndo();
                    if (b.insert({utf8.data(), static_cast<std::size_t>(n)})) {
                        st->editedAt = g.Time;
                        st->follow = true;
                        st->caretAnim = -caretBlinkHold;
                        st->affinity = text::EditLayout::Affinity::Downstream;
                        st->desiredX.reset();
                    }
                }
                if (committed) b.breakUndo();
            }
            io.InputQueueCharacters.resize(0);
        }
    }

    // The other keys, from the frame after the activation on.
    if (g.ActiveId == id && !g.ActiveIdIsJustActivated && !clearActive) {
        text::EditBuffer& b = st->buffer();
        const bool shift = io.KeyShift;
        const bool wordMove = osx ? io.KeyAlt : io.KeyCtrl;
        const bool startEnd = osx && io.KeyCtrl && !io.KeySuper && !io.KeyAlt; // macOS: Cmd + arrows
        // While an input method composes, its keys are its own (a platform that sends them anyway).
        const bool composing = b.composing();
        if (o.reportArrows && !multiline) res.arrow = wasActive && !composing ? editorArrow() : ArrowKey::None;
        // Asked for whether they apply or not, so their routes stay the editor's (a window's Ctrl + A doesn't fire).
        const auto repeat = ImGuiInputFlags_Repeat;
        // Several lines copy and cut only a selection; a single line all of it when nothing is selected.
        const bool someText = !multiline || b.hasSelection();
        const bool cut = (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_X, repeat, id) ||
                          ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_Delete, repeat, id)) &&
                         !readOnly && !o.password && someText;
        const bool copy = (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C, 0, id) ||
                           ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Insert, 0, id)) &&
                          !o.password && someText;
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
        // A move by lines (Up, Down, Page Up, Page Down) keeps the x the first of them started from.
        const auto byLines = [&](auto&& to) {
            relayout();
            const text::EditLayout::Position at = caretAt();
            const float x = st->desiredX.value_or(st->layout.caretPos(at).x);
            setCaret(to(at, x), shift);
            st->desiredX = x;
        };
        const auto toLineStart = [&] {
            relayout();
            setCaret(st->layout.lineStart(caretAt()), shift);
        };
        const auto toLineEnd = [&] {
            relayout();
            setCaret(st->layout.lineEnd(caretAt()), shift);
        };
        bool moved = true;         // the caret moved or the text changed: it shows, and the view follows it
        bool keepsDesired = false; // a move by lines: Up and Down after it keep its x
        text::EditLayout::Affinity affinity = text::EditLayout::Affinity::Downstream;
        float scrollBy = 0.0f; // several lines: the view moves too (Page Up / Down, Ctrl + Up / Down)
        if (composing) {
            // Nothing is edited, nor does the editing end; Escape drops the composition (the input method's too).
            if (cancel) b.cancelComposition();
            moved = false;
        } else if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
            if (res.arrow == ArrowKey::Left)
                moved = false;
            else if (startEnd && multiline)
                toLineStart();
            else if (startEnd)
                b.moveToParagraphStart(shift);
            else if (wordMove)
                b.moveToPreviousWord(shift);
            else
                b.moveToPreviousCluster(shift);
        } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
            if (res.arrow == ArrowKey::Right) {
                moved = false;
            } else if (startEnd && multiline) {
                toLineEnd();
                affinity = st->affinity;
            } else if (startEnd) {
                b.moveToParagraphEnd(shift);
            } else if (wordMove) {
                b.moveToNextWord(shift);
            } else {
                b.moveToNextCluster(shift);
            }
        } else if (multiline && ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
            if (startEnd) {
                b.moveToTextStart(shift);
            } else if (io.KeyCtrl) {
                scrollBy = -advance; // the view a line up, the caret where it is
                moved = false;
            } else {
                byLines([&](auto at, float x) { return st->layout.offsetAbove(at, x); });
                keepsDesired = true;
                affinity = st->affinity;
            }
        } else if (multiline && ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
            if (startEnd) {
                b.moveToTextEnd(shift);
            } else if (io.KeyCtrl) {
                scrollBy = advance;
                moved = false;
            } else {
                byLines([&](auto at, float x) { return st->layout.offsetBelow(at, x); });
                keepsDesired = true;
                affinity = st->affinity;
            }
        } else if (multiline && (ImGui::IsKeyPressed(ImGuiKey_PageUp) || ImGui::IsKeyPressed(ImGuiKey_PageDown))) {
            // By as many lines as the view shows, the view with them.
            const float page = std::max(advance, view.inner.y - style.FramePadding.y * 2.0f);
            const float lines = std::max(1.0f, std::floor(page / advance));
            const float by = ImGui::IsKeyPressed(ImGuiKey_PageUp) ? -page : page;
            byLines([&](auto at, float x) { return st->layout.offsetPaged(at, x, by); });
            scrollBy = (by < 0.0f ? -lines : lines) * advance;
            keepsDesired = true;
            affinity = st->affinity;
        } else if (ImGui::IsKeyPressed(ImGuiKey_Home)) {
            if (io.KeyCtrl)
                b.moveToTextStart(shift);
            else if (multiline)
                toLineStart();
            else
                b.moveToParagraphStart(shift);
        } else if (ImGui::IsKeyPressed(ImGuiKey_End)) {
            if (io.KeyCtrl) {
                b.moveToTextEnd(shift);
            } else if (multiline) {
                toLineEnd();
                affinity = st->affinity;
            } else {
                b.moveToParagraphEnd(shift);
            }
        } else if (ImGui::IsKeyPressed(ImGuiKey_Delete) && !readOnly && !cut) {
            erasing();
            edited(wordMove ? b.eraseWordForward() : b.eraseForward());
        } else if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && !readOnly) {
            erasing();
            if (wordMove) {
                edited(b.eraseWordBackward());
            } else if (osx && io.KeyCtrl && !io.KeyAlt && !io.KeySuper && !b.hasSelection()) {
                // macOS: Cmd + Backspace erases to the line's start
                if (multiline)
                    toLineStart();
                else
                    b.moveToParagraphStart(true);
                edited(b.eraseSelection());
            } else {
                edited(b.eraseBackward());
            }
        } else if (multiline && (enter || shiftEnter) && !ctrlEnter) {
            // A line break (keypad Enter too), as typed.
            if (!readOnly) {
                if (g.Time - st->editedAt >= editorUndoPause) b.breakUndo();
                edited(b.insert("\n"));
            } else {
                moved = false;
            }
        } else if (enter || ctrlEnter || shiftEnter) {
            accepted = clearActive = true;
            if (!multiline && io.ConfigInputTextEnterKeepActive && !ctrlEnter && !shiftEnter) {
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
                // A tab isn't typed in a single line, pasted neither (ImGui's filter), and a line break becomes a
                // space; several lines take them as they are.
                std::string pasted{clipboard};
                if (!multiline) std::erase(pasted, '\t');
                edited(b.insert(pasted, text::EditBuffer::Input::Pasted));
            }
        } else {
            moved = false;
        }
        if (moved) {
            st->follow = true;
            st->caretAnim = -caretBlinkHold;
            st->affinity = affinity;
            if (!keepsDesired) st->desiredX.reset();
        }
        if (scrollBy != 0.0f)
            view.scroll.y = std::clamp(view.scroll.y + scrollBy, 0.0f, std::max(0.0f, view.scrollMaxY));
    } else if (g.ActiveId == id && o.reportArrows && !multiline && wasActive) {
        res.arrow = editorArrow();
    }

    // The input method's composition, after the text typed this frame (the text it committed before it): a change is
    // shown; the editor dropping it (a click, Escape, the editing ending) cancels the input method's.
    const bool takesComposition = !readOnly && !o.password;
    if (g.ActiveId == id) {
        text::EditBuffer& b = st->buffer();
        if (!takesComposition || clearActive) {
            b.cancelComposition();
            if (clearActive) text_edit::cancelComposition();
        } else if (text_edit::compositionRevision() != st->compositionRevision) {
            const text_edit::Composition& c = text_edit::composition();
            if (c.text.empty())
                b.cancelComposition();
            else
                b.setComposition(c.text, c.caret);
            st->follow = true;
            st->caretAnim = -caretBlinkHold;
            st->desiredX.reset();
        } else if (!b.composing()) {
            text_edit::cancelComposition(); // nothing when the input method composes nothing
        }
        st->compositionRevision = text_edit::compositionRevision();
    }

    // Escape puts back the text the editing began with; the value follows the editor's text (ImGui's live edit).
    if (g.ActiveId == id) {
        text::EditBuffer& b = st->buffer();
        if (revert && !readOnly) {
            st->load(st->revertTo);
            if (value != st->revertTo) { // as it was given, not as the buffer made it valid
                value = st->revertTo;
                res.changed = true;
            }
        } else if (!readOnly && !st->holds(value)) {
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

    ImDrawList* dl = view.window->DrawList;
    ImFont* font = ImGui::GetFont();
    // Shows the caret and the selection: being edited, or held by a scroll of its view.
    const bool editing = st != nullptr && (g.ActiveId == id || (multiline && st->suspended));
    const std::string_view shown = editing && !readOnly ? st->buffer().displayText() : std::string_view{value};
    const bool showHint = !o.hint.empty() && shown.empty();
    const ImU32 textColor = ImGui::GetColorU32(showHint ? ImGuiCol_TextDisabled : ImGuiCol_Text);

    if (!multiline) {
        // ---- a single line, as InputText draws it
        ImGui::RenderNavCursor(frame, id);
        ImGui::RenderFrame(frame.Min, frame.Max, ImGui::GetColorU32(ImGuiCol_FrameBg), true, style.FrameRounding);
        const ImVec2 drawPos{frame.Min.x + style.FramePadding.x, frame.Min.y + style.FramePadding.y};
        const ImVec4 clip{frame.Min.x, frame.Min.y, frame.Max.x, frame.Max.y};
        const bool bullets = o.password && !showHint;
        if (!editing) {
            if (showHint)
                editorDrawLine(dl, font, g.FontSize, drawPos, textColor, o.hint, clip);
            else if (bullets)
                editorDrawLine(dl, font, g.FontSize, drawPos, textColor, editorBullets(shown), clip);
            else
                editorDrawLine(dl, font, g.FontSize, drawPos, textColor, shown, clip);
        } else {
            text::EditBuffer& b = st->buffer();
            text::EditLayout& l = st->layout;
            relayout();
            const text::EditBuffer::Selection sel = b.displaySelection();
            st->drawn = b.selection();
            const float caretX = l.caretPos({.offset = sel.caret}).x;
            if (st->follow) {
                // Scrolls by a quarter of the width to keep the caret in view.
                const float step = frame.GetWidth() * 0.25f, visible = frame.GetWidth() - style.FramePadding.x;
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
            std::string scratch;
            if (showHint)
                editorDrawLine(dl, font, g.FontSize, origin, textColor, o.hint, clip);
            else if (bullets && l.lineCount() > 1)
                editorDrawLine(dl, font, g.FontSize, origin, textColor, editorBullets(b.displayText()), clip);
            else
                // As the layout measured it (its first line: a single line has no other, but for a line break set
                // from outside, which the layout and InputText both show as one).
                editorDrawLine(dl, font, g.FontSize, origin, textColor,
                               l.lineCount() == 1 ? l.lineText(0, scratch) : b.displayText(), clip,
                               l.lineRange(0).shaping);
            if (b.composing())
                editorUnderlineComposition(dl, b, l, text_edit::composition(), origin, 0.0f, 0.0f, g.FontSize, frame,
                                           textColor);
            // The caret, blinking.
            st->caretAnim += io.DeltaTime;
            const bool caretShown = !io.ConfigInputTextCursorBlink || st->caretAnim <= 0.0f ||
                                    std::fmod(st->caretAnim, caretBlinkPeriod) <= caretBlinkOn;
            const ImVec2 caret{std::trunc(drawPos.x + caretX - st->scrollX), std::trunc(drawPos.y + g.FontSize)};
            const ImRect caretRect{caret.x, caret.y - g.FontSize + 1.0f, caret.x + 1.0f, caret.y - 1.0f};
            if (caretRect.Overlaps(frame)) {
                if (caretShown)
                    dl->AddLineV(caretRect.Min.x, caretRect.Min.y, caretRect.Max.y,
                                 ImGui::GetColorU32(ImGuiCol_InputTextCursor), style.InputTextCursorSize,
                                 ImDrawFlags_StrokeInside);
                // The frame where it blinks next: an idle field asks for nothing else.
                requestFrameAfter(secondsToCaretBlink(st->caretAnim));
            }
            // Where the IME shows (a pixel left, so its own caret covers this one; while it composes, at the start of
            // what it converts), and the platform's text input on; not for a field that takes no text.
            if (!readOnly && g.ActiveId == id) {
                const float imeX =
                    b.composing()
                        ? std::trunc(drawPos.x + l.caretPos({.offset = editorCompositionAnchor(b)}).x - st->scrollX)
                        : caret.x;
                ImGuiPlatformImeData& ime = g.PlatformImeData;
                ime.WantVisible = true;
                ime.WantTextInput = true;
                ime.InputPos = {imeX - 1.0f, caret.y - g.FontSize};
                ime.InputLineHeight = g.FontSize;
                ime.ViewportId = window->Viewport->ID;
            }
        }
        if (res.changed) ImGui::MarkItemEdited(id);
        return res;
    }

    // ---- several lines, in the child window: the lines in view, the selection under them, the caret
    // Each line's letters in the middle of its line (the font size high, in a line advance).
    const float lead = std::floor((advance - g.FontSize) * 0.5f);
    text::EditLayout* l = nullptr;
    std::uint32_t caretOffset = 0;
    text::EditBuffer::Selection sel;
    if (editing) {
        relayout();
        l = &st->layout;
        sel = st->buffer().displaySelection();
        st->drawn = st->buffer().selection();
        caretOffset = sel.caret;
    } else {
        AreaLayout& a = areaLayout(id);
        const std::uint64_t hash = editorHash(shown);
        if (hash != a.hash || shown.size() != a.bytes) {
            a.hash = hash;
            a.bytes = shown.size();
            ++a.revision;
        }
        a.layout.update(shown, a.revision, layoutStyle);
        l = &a.layout;
    }
    const auto lineCount = static_cast<float>(l->lineCount());
    const float textHeight = lineCount * advance;
    // The caret: kept in view after it moved, a line up or down and a quarter of the width sideways (unwrapped).
    text::EditLayout::Caret caret{};
    if (editing) {
        caret = l->caretPos({.offset = caretOffset, .affinity = st->affinity});
        if (st->follow) {
            const float visibleH = view.inner.y - style.FramePadding.y * 2.0f;
            if (caret.y < view.scroll.y)
                view.scroll.y = caret.y;
            else if (caret.y + advance - visibleH > view.scroll.y)
                view.scroll.y = caret.y + advance - visibleH;
            view.scroll.y = std::clamp(view.scroll.y, 0.0f,
                                       std::max(0.0f, textHeight + style.FramePadding.y * 2.0f - view.inner.y));
            if (wraps) {
                st->scrollX = 0.0f;
            } else {
                const float step = view.inner.x * 0.25f, visible = view.inner.x - style.FramePadding.x;
                if (caret.x < st->scrollX)
                    st->scrollX = std::trunc(std::max(0.0f, caret.x - step));
                else if (caret.x - visible >= st->scrollX)
                    st->scrollX = std::trunc(caret.x - visible + step);
            }
            st->follow = false;
        }
    }
    const float scrollX = editing ? st->scrollX : 0.0f; // inactive, an unwrapped text shows its start (InputText's)
    const ImVec2 top{view.origin.x - scrollX, view.origin.y - view.scroll.y}; // the text's top left on the screen
    const float bandTop = view.clip.y - top.y, bandBottom = view.clip.w - top.y;
    if (editing && !sel.empty()) {
        std::vector<text::EditLayout::Rect> rects;
        l->selectionRects(sel.begin(), sel.end(), bandTop, bandBottom, rects);
        const ImU32 color = ImGui::GetColorU32(ImGuiCol_TextSelectedBg);
        const ImRect clip{view.clip.x, view.clip.y, view.clip.z, view.clip.w};
        for (const text::EditLayout::Rect& r : rects) {
            ImRect box{top.x + editorCeil(r.min.x), top.y + r.min.y, 0.0f, top.y + r.max.y};
            box.Max.x = box.Min.x + editorCeil(r.max.x - r.min.x);
            box.ClipWith(clip);
            dl->AddRectFilled(box.Min, box.Max, color);
        }
    }
    if (showHint) {
        // The hint's first line, where the text's would be.
        const std::string_view hint = o.hint.substr(0, o.hint.find('\n'));
        editorDrawLine(dl, font, g.FontSize, {top.x, top.y + lead}, textColor, hint, view.clip);
    } else {
        const text::EditLayout::Lines lines = l->visibleLines(bandTop, bandBottom);
        std::string scratch;
        for (std::size_t n = lines.first; n < lines.last; ++n) {
            const text::EditLayout::LineRange r = l->lineRange(n);
            editorDrawLine(dl, font, g.FontSize, {top.x, top.y + r.y + lead}, textColor, l->lineText(n, scratch),
                           view.clip, r.shaping);
        }
        if (editing && st->buffer().composing())
            editorUnderlineComposition(dl, st->buffer(), *l, text_edit::composition(), top, lead, bandTop, bandBottom,
                                       {view.clip.x, view.clip.y, view.clip.z, view.clip.w}, textColor);
    }
    if (editing) {
        // The caret, blinking, a line advance high (as InputText's on the design's lines); at the view's right edge
        // at most (the blanks a line wrapped at hang past it).
        st->caretAnim += io.DeltaTime;
        const bool caretShown = !io.ConfigInputTextCursorBlink || st->caretAnim <= 0.0f ||
                                std::fmod(st->caretAnim, caretBlinkPeriod) <= caretBlinkOn;
        const float x = wraps ? std::min(caret.x, wrapWidth) : caret.x;
        const ImVec2 at{std::trunc(top.x + x), std::trunc(top.y + caret.y)};
        const ImRect caretRect{at.x, at.y + 1.0f, at.x + 1.0f, at.y + advance - 1.0f};
        const ImRect clip{view.clip.x, view.clip.y, view.clip.z, view.clip.w};
        if (caretRect.Overlaps(clip)) {
            if (caretShown)
                dl->AddLineV(caretRect.Min.x, caretRect.Min.y, caretRect.Max.y,
                             ImGui::GetColorU32(ImGuiCol_InputTextCursor), style.InputTextCursorSize,
                             ImDrawFlags_StrokeInside);
            // The frame where it blinks next: an idle field asks for nothing else.
            requestFrameAfter(secondsToCaretBlink(st->caretAnim));
        }
        // The IME's place: the caret's line, a line advance high (keyboard_reveal keeps it above a phone's keyboard);
        // while it composes, the start of what it converts, on its line.
        if (!readOnly && g.ActiveId == id) {
            ImVec2 imeAt = at;
            if (st->buffer().composing()) {
                const text::EditLayout::Caret start = l->caretPos({.offset = editorCompositionAnchor(st->buffer())});
                imeAt = {std::trunc(top.x + (wraps ? std::min(start.x, wrapWidth) : start.x)),
                         std::trunc(top.y + start.y)};
            }
            ImGuiPlatformImeData& ime = g.PlatformImeData;
            ime.WantVisible = true;
            ime.WantTextInput = true;
            ime.InputPos = {imeAt.x - 1.0f, imeAt.y};
            ime.InputLineHeight = advance;
            ime.ViewportId = window->Viewport->ID;
        }
    }
    editorEnd(id, view, textHeight);
    if (res.changed) ImGui::MarkItemEdited(id);
    return res;
}

} // namespace

double secondsToCaretBlink(float caretAnim) {
    if (!ImGui::GetIO().ConfigInputTextCursorBlink) return std::numeric_limits<double>::infinity();
    // Held (below 0) and the first caretBlinkOn of a period: on until caretBlinkOn; then off until the period's end.
    const float phase = caretAnim <= 0.0f ? caretAnim : std::fmod(caretAnim, caretBlinkPeriod);
    const float edge = phase <= caretBlinkOn ? caretBlinkOn : caretBlinkPeriod;
    return static_cast<double>(edge - phase) + caretBlinkLate;
}

void forgetTextEditor(ImGuiID id) {
    if (editorState && editorState->id == id && ImGui::GetActiveID() != id) editorState.reset();
}

std::size_t textAreaParagraphsMeasured(ImGuiID id) {
    if (editorState && editorState->id == id && ImGui::GetActiveID() == id)
        return editorState->layout.paragraphsMeasured();
    const auto it = std::ranges::find_if(areaLayouts, [&](const auto& a) { return a->id == id; });
    return it != areaLayouts.end() ? (*it)->layout.paragraphsMeasured() : 0;
}

TextEditorResult textEditor(const char* id, std::string& value, float width, const TextEditorOptions& o) {
    return editorItem(id, value, {width, 0.0f}, o, false);
}

TextEditorResult textAreaEditor(const char* id, std::string& value, ImVec2 size, const TextEditorOptions& o) {
    return editorItem(id, value, size, o, true);
}

} // namespace imlui::widgets
