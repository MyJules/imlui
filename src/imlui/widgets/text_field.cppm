// Material text field (filled or outlined) with floating label, icons and supporting text.
export module imlui.widgets.text_field;

import std;

import imgui;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.widgets.common;
import imlui.widgets.field;
import imlui.runtime.focus_request;
import imlui.runtime.frame_request;
import imlui.input.keyboard;

export namespace imlui::md {

/// Material text field (filled or outlined) with floating label, icons and supporting text.
TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o);
/// The size of textField() with the same options (`o.width` resolved like itemWidth()).
[[nodiscard]] ImVec2 textFieldSize(const TextFieldOptions& o);

// The input logic of textField(), shared with the other skins' text fields, which draw around it. Inside the field's
// ID scope (PushID(id)): textFieldState() first, then the skin draws its container (with `focused`, last frame's),
// pushes its input style and calls textFieldInput(), then textFieldContainerClick(), textFieldTrailingButton() (when
// the field has a trailing icon) and, after drawing the rest, textFieldClaimHover().

/// A text field's state, from the ImGui storage under the current ID scope.
struct TextFieldState {
    ImGuiStorage* storage = nullptr;
    ImGuiID focusKey = 0, revealKey = 0, clickFocusKey = 0, focusRequestKey = 0;
    bool focused = false; ///< the input was being edited last frame (the container is drawn before the input)
    bool reveal = false;  ///< a password field shows its text (its visibility toggle)
    // Set by textFieldInput(), of the input item:
    bool active = false;   ///< being edited
    bool disabled = false; ///< itemDisabled()
    bool hovered = false;
    // Set by the skin before textFieldInput(): the box, which a FieldOpener::Button's button covers.
    ImVec2 boxMin{}, boxMax{};
};
/// Reads the field's focus and reveal state.
[[nodiscard]] TextFieldState textFieldState();
/// The trailing icon of a field with options `o`: its own, else a password's visibility toggle, `show` while the text is
/// hidden and `hide` while it is revealed (the skin's pack's names: Material Icons' by default).
[[nodiscard]] std::string_view textFieldTrailingIcon(const TextFieldOptions& o, bool reveal,
                                                     std::string_view show = "visibility",
                                                     std::string_view hide = "visibility_off");
/// Submits the input ("##input") at the cursor: `size.x` wide, and `size.y` high when multiline (a single line takes
/// the font's height). `hint` is a single line's placeholder. A password hides its text unless revealed, a click in
/// the container last frame focuses the input, the value grows as typed. While it is edited it asks for the
/// on-screen keyboard `o.keyboard` describes (keyboard::request); accepted with the Next action, it moves the focus to
/// the next text field (keyboard::focusNext), which it takes in turn when it is that one. Takes the focus a
/// script asked for (focus::take), its text selected; one being edited shows `value` again (a text set meanwhile).
/// Reports the arrow keys with `o.arrowKeys`, and what asks an opener to open (the Down key, a FieldOpener::Button's
/// press: it is a button, `st.active` while it shows the keyboard focus or is open). Fills `res` (changed, accepted,
/// canceled, committed, active, arrow, opened) and `st` (active, disabled, hovered), and stores whether the input is
/// active.
void textFieldInput(TextFieldState& st, std::string& value, const TextFieldOptions& o, ImVec2 size,
                    std::string_view hint, TextFieldResult& res);
/// Whether the container claims the pointer: hovered (field::containerHovered) while the input isn't active and the
/// field isn't disabled. A click there, but on the trailing button (from `trailingX` on, when `trailing`), focuses
/// the input on the next frame.
bool textFieldContainerClick(const TextFieldState& st, const field::FieldFrame& f, bool trailing, float trailingX);
/// The trailing icon's button ("##trailing", `size`, at the cursor, not a tab stop): sets `res.trailingClicked`, and
/// toggles a password's reveal when the icon is its visibility toggle.
void textFieldTrailingButton(const TextFieldState& st, const TextFieldOptions& o, ImVec2 size, TextFieldResult& res);
/// When `claim` (textFieldContainerClick()) and nothing inside took the hover (the input, the trailing button), claims
/// it for the container: a click there is the field's (it focuses it), so an element around the field (a clickable
/// Card's press item, submitted later) doesn't take the press.
void textFieldClaimHover(bool claim);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// A text field's measurements.
struct TextFieldLayout {
    float w = 0.0f;
    float h = 0.0f;
    float lineH = 0.0f;  ///< the input's line (bodyLarge; a multiline input's is a line height)
    float inputY = 0.0f; ///< the input's top, from the container's
    bool trail = false;  ///< a trailing icon button (also a password's visibility toggle)
    ImVec2 size;         ///< the whole: the container, what overhangs it (a tall font, a short multiline field), the
                         ///< supporting text below
};

TextFieldLayout textFieldLayout(const TextFieldOptions& o) {
    TextFieldLayout l;
    l.w = itemWidth(o.width, dp(280));
    l.h = o.multiline ? (o.height > 0 ? o.height : dp(120)) : controlHeight(16);
    l.trail = showsIcon(textFieldTrailingIcon(o, false));
    // GetFontSize() inside the font pushed for the input, without the push.
    l.lineH = o.multiline ? multilinePixels(TextStyle::BodyLarge) : linePixels(TextStyle::BodyLarge);
    const bool hasLabel = !o.label.empty();
    if (o.multiline) l.inputY = (hasLabel && !o.outlined) ? dp(24) : dp(16);
    // Under the floating label: a 24dp line 8dp above the bottom (at 24dp in Material's 56dp field), closer in a
    // shorter field, centered in one too short for a floating label (field::filledLayout).
    else if (hasLabel && !o.outlined && l.h >= dp(56))
        l.inputY = l.h - dp(32) + (dp(24) - l.lineH) * 0.5f;
    else if (hasLabel && !o.outlined)
        l.inputY = field::filledLayout(l.h).lineCenter - l.lineH * 0.5f;
    else
        l.inputY = (l.h - l.lineH) * 0.5f;
    // The items textField() submits: the input (at least a line), the trailing button, the container's dummy and
    // the supporting text's below it. The group takes an item placed inside it down to where ImGui's ItemSize puts
    // the next line (whole pixels: the end plus the item spacing, truncated) less that spacing: the field's top is at
    // a whole pixel (where layouts place it), so an end at a fraction of a pixel counts truncated. (The container's
    // dummy is the group's last item, whose rect counts as it is.)
    const auto inGroup = [](float end, float spacing) { return std::trunc(end + spacing) - spacing; };
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    // (The margin around a single line, field::inputMargin(), stays inside the container.)
    const float input =
        inGroup(o.multiline ? l.inputY + std::max(l.h - l.inputY - dp(8), l.lineH) : l.inputY + l.lineH, spacing);
    // The button is submitted with no item spacing (textFieldTrailingButton()).
    const float button = l.trail ? inGroup((o.multiline ? dp(4) : (l.h - dp(48)) * 0.5f) + dp(48), 0.0f) : 0.0f;
    l.size = {l.w, std::max({l.h, input, button})};
    if (!o.supporting.empty()) l.size.y = std::max(l.size.y, l.h + dp(20));
    return l;
}

/// What the input's callback works on: the text, and for a field that hands its arrow keys on, the arrow pressed and
/// where the caret was before ImGui moved it.
struct InputCallback {
    std::string* value = nullptr;
    ArrowKey arrow = ArrowKey::None;
    int cursor = 0, selectionStart = 0, selectionEnd = 0;
};

int inputCallback(ImGuiInputTextCallbackData* data) {
    const auto* c = static_cast<const InputCallback*>(data->UserData);
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        c->value->resize(static_cast<std::size_t>(data->BufTextLen));
        data->Buf = c->value->data();
    } else if (data->EventFlag == ImGuiInputTextFlags_CallbackAlways &&
               (c->arrow == ArrowKey::Left || c->arrow == ArrowKey::Right)) {
        // ImGui's input reads Left and Right itself, whoever owns them: the caret is put back before it is drawn.
        data->CursorPos = c->cursor;
        data->SelectionStart = c->selectionStart;
        data->SelectionEnd = c->selectionEnd;
    }
    return 0;
}

/// A FieldOpener::Button's input: a button over the whole box, and the text (or `hint`) where the input would be, in
/// the font, the colors and the frame padding the skin pushed.
void openerButton(TextFieldState& st, std::string_view value, const TextFieldOptions& o, float width,
                  std::string_view hint, TextFieldResult& res) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float pad = ImGui::GetStyle().FramePadding.y, line = ImGui::GetFontSize();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    ImGui::Dummy({width, line + 2.0f * pad}); // the input's room, which is more than the box in a small size
    ImGui::SetCursorScreenPos(st.boxMin);
    res.opened = navButton("##press", {std::max(1.0f, st.boxMax.x - st.boxMin.x), st.boxMax.y - st.boxMin.y});
    ImGui::PopStyleVar();
    st.disabled = itemDisabled();
    st.hovered = ImGui::IsItemHovered();
    st.active = focusVisible() || o.open;
    const std::string_view text = value.empty() ? hint : value;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect({at.x, at.y}, {at.x + width, at.y + line + 2.0f * pad}, true);
    dl->AddText(ImGui::GetFont(), line, {at.x, at.y + pad},
                ImGui::GetColorU32(value.empty() ? ImGuiCol_TextDisabled : ImGuiCol_Text), text.data(),
                text.data() + text.size());
    dl->PopClipRect();
    st.storage->SetBool(st.focusKey, st.active);
}

/// The plain arrow key pressed this frame (repeats too), if any.
ArrowKey pressedArrow() {
    if (ImGui::GetIO().KeyMods != ImGuiMod_None) return ArrowKey::None;
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) return ArrowKey::Left;
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) return ArrowKey::Right;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) return ArrowKey::Up;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) return ArrowKey::Down;
    return ArrowKey::None;
}

} // namespace

ImVec2 textFieldSize(const TextFieldOptions& o) { return textFieldLayout(o).size; }

std::string_view textFieldTrailingIcon(const TextFieldOptions& o, bool reveal, std::string_view show,
                                       std::string_view hide) {
    if (o.password && o.trailingIcon.empty()) return reveal ? hide : show;
    return o.trailingIcon;
}

TextFieldState textFieldState() {
    TextFieldState st;
    st.storage = ImGui::GetStateStorage();
    st.focusKey = ImGui::GetID("##focused");
    st.revealKey = ImGui::GetID("##reveal");
    st.clickFocusKey = ImGui::GetID("##clickFocus");
    st.focusRequestKey = ImGui::GetID("##focusRequest");
    st.focused = st.storage->GetBool(st.focusKey, false);
    windows::noteStorage(st.focusKey);
    windows::noteStorage(st.revealKey);
    windows::noteStorage(st.clickFocusKey);
    windows::noteStorage(st.focusRequestKey);
    st.reveal = st.storage->GetBool(st.revealKey, false);
    return st;
}

void textFieldInput(TextFieldState& st, std::string& value, const TextFieldOptions& o, ImVec2 size,
                    std::string_view hint, TextFieldResult& res) {
    res.box = {st.boxMin.x, st.boxMin.y, st.boxMax.x - st.boxMin.x, st.boxMax.y - st.boxMin.y};
    if (o.opener == FieldOpener::Button) {
        openerButton(st, value, o, size.x, hint, res);
        return;
    }
    ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackResize;
    if (o.password && !st.reveal) flags |= ImGuiInputTextFlags_Password;
    if (o.readOnly) flags |= ImGuiInputTextFlags_ReadOnly;
    const bool clickFocus = st.storage->GetBool(st.clickFocusKey, false);
    if (clickFocus) st.storage->SetBool(st.clickFocusKey, false);
    // The field after one accepted with Next takes the focus (and the keyboard stays up); a read-only, disabled or
    // inert one isn't typed in, so it lets the next one take it.
    const bool inert = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    const bool nextFocus = !o.readOnly && !inert && keyboard::takeFocusNext();
    auto* edited = ImGui::GetInputTextState(ImGui::GetID("##input")); // null unless it is being edited
    const bool asked = focus::take();
    if ((asked || o.reload) && edited && ImGui::GetActiveID() == edited->ID) {
        edited->ReloadUserBufAndSelectAll(); // ImGui shows its own copy of the text while it is edited
    } else if (clickFocus || nextFocus || (asked && !inert)) {
        ImGui::SetKeyboardFocusHere();
        st.storage->SetBool(st.focusRequestKey, true);
    }
    if (o.multiline) {
        const int children = ImGui::GetCurrentWindow()->DC.ChildWindows.Size;
        res.changed = ImGui::InputTextMultiline("##input", value.data(), value.capacity() + 1, size, flags,
                                                field::inputResizeCallback, &value);
        windows::noteChildWindowsSince(children); // the child window ImGui scrolls a multiline input in
    } else {
        flags |= ImGuiInputTextFlags_EnterReturnsTrue;
        ImGui::SetNextItemWidth(size.x);
        // ImGui takes a C string; one buffer, reused (the UI runs on one thread), saves an allocation per field and
        // frame.
        static std::string hintBuffer;
        hintBuffer.assign(hint);
        InputCallback callback{.value = &value};
        if (o.arrowKeys) {
            // History makes Up and Down the input's (they don't move the keyboard focus), Always sees Left and Right.
            flags |= ImGuiInputTextFlags_CallbackHistory | ImGuiInputTextFlags_CallbackAlways;
            if (edited && ImGui::GetActiveID() == edited->ID) {
                callback.arrow = res.arrow = pressedArrow();
                callback.cursor = edited->GetCursorPos();
                callback.selectionStart = edited->GetSelectionStart();
                callback.selectionEnd = edited->GetSelectionEnd();
            }
        }
        res.accepted = ImGui::InputTextWithHint("##input", hintBuffer.c_str(), value.data(), value.capacity() + 1,
                                                flags, inputCallback, &callback);
        res.changed = ImGui::IsItemEdited();
    }
    res.committed = ImGui::IsItemDeactivatedAfterEdit();
    res.canceled = ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    st.active = ImGui::IsItemActive();
    st.disabled = itemDisabled();
    st.hovered = ImGui::IsItemHovered();
    res.active = st.active;
    if (o.opener == FieldOpener::Typed) {
        if (st.active) {
            // Down opens, so it isn't keyboard navigation's: the key is the input's from the next frame on.
            ImGui::SetKeyOwner(ImGuiKey_DownArrow, ImGui::GetItemID());
            res.opened = ImGui::IsKeyPressed(ImGuiKey_DownArrow, false);
        }
    }
    // ImGui activates a focus request as a keyboard-navigation move and turns its navigation frame on; a tap (on the
    // container, or Next on the on-screen keyboard) moved the focus here, so the field shows it by its own look.
    if (st.active && st.storage->GetBool(st.focusRequestKey, false)) {
        st.storage->SetBool(st.focusRequestKey, false);
        if (ImGui::IsItemActivated()) ImGui::SetNavCursorVisible(false);
    }
    if (st.active) {
        keyboard::Options k = o.keyboard;
        k.password = o.password;
        k.passwordVisible = o.password && st.reveal;
        k.multiline = o.multiline;
        keyboard::request(k);
        // A tap on a field already being edited brings the keyboard back if the system hid it meanwhile.
        if (st.focused && ImGui::IsItemClicked()) keyboard::requestShow();
    }
    if (res.accepted && !o.multiline && o.keyboard.action == keyboard::ImeAction::Next) keyboard::focusNext();
    // The on-screen keyboard's action key arrives as an Enter, which turns ImGui's keyboard-navigation frame on: on a
    // phone nothing is navigated by keys, so it stays off (the field shows its focus by its own look).
    if (res.accepted && !o.multiline && keyboard::visible()) ImGui::SetNavCursorVisible(false);
    if (o.open) st.active = true; // looks focused; the popup has the keyboard
    st.storage->SetBool(st.focusKey, st.active);
}

bool textFieldContainerClick(const TextFieldState& st, const field::FieldFrame& f, bool trailing, float trailingX) {
    const bool claim = !st.active && !st.disabled && field::containerHovered(f);
    if (!claim) return false;
    const bool onTrailing = trailing && ImGui::GetMousePos().x >= trailingX;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive() && !onTrailing &&
        ImGui::IsWindowHovered()) {
        st.storage->SetBool(st.clickFocusKey, true);
        requestFrame();
    }
    return true;
}

void textFieldTrailingButton(const TextFieldState& st, const TextFieldOptions& o, ImVec2 size, TextFieldResult& res) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    const ImVec2 at = ImGui::GetCursorScreenPos();
    res.trailing = {at.x, at.y, size.x, size.y};
    if (o.opener == FieldOpener::Button) { // part of the field's button
        ImGui::Dummy(size);
        ImGui::PopStyleVar();
        return;
    }
    if (ImGui::InvisibleButton("##trailing", size)) {
        res.trailingClicked = true;
        if (o.opener != FieldOpener::None) res.opened = true;
        if (o.password && o.trailingIcon.empty()) st.storage->SetBool(st.revealKey, !st.reveal);
    }
    ImGui::PopStyleVar();
}

void textFieldClaimHover(bool claim) {
    if (claim && ImGui::GetCurrentContext()->HoveredId == 0) ImGui::SetHoveredID(ImGui::GetID("##container"));
}

TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) {
    const Scheme& s = scheme();
    TextFieldResult res;
    const TextFieldLayout l = textFieldLayout(o);
    const float w = l.w, h = l.h;
    const bool hasLabel = !o.label.empty();
    const bool lead = showsIcon(o.leadingIcon);
    ImGui::PushID(id);
    TextFieldState st = textFieldState();
    // Password fields get a visibility toggle unless another trailing icon was asked for.
    const std::string_view trailing = textFieldTrailingIcon(o, st.reveal);
    const bool trail = l.trail;

    field::FieldFrame f;
    f.p = ImGui::GetCursorScreenPos();
    f.w = w;
    f.h = h;
    f.outlined = o.outlined;
    f.inputX = f.p.x + (lead ? dp(52) : controlPadding(16));
    // At least a pixel, also in a field narrower than its insets: ImGui takes a width <= 0 as "the available width
    // minus that", which would stretch the input past the field, over its siblings.
    f.inputW = std::max(1.0f, w - (f.inputX - f.p.x) - (trail ? dp(52) : controlPadding(16)));

    st.boxMin = f.p;
    st.boxMax = {f.p.x + w, f.p.y + h};
    ImGui::BeginGroup();
    field::drawFieldBackground(f, st.focused, field::containerHovered(f), field::scopeDisabled());
    // Body text at bodyLarge, vertically placed per variant.
    const float lineH = l.lineH, inputY = l.inputY;
    const float margin = o.multiline ? 0.0f : field::inputMargin(h, inputY, TextStyle::BodyLarge);
    if (o.multiline)
        pushMultilineFont(TextStyle::BodyLarge);
    else
        pushFont(TextStyle::BodyLarge);

    ImGui::SetCursorScreenPos({f.inputX, f.p.y + inputY - margin});
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Color{0, 0, 0, 0}.vec4());
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Color{0, 0, 0, 0}.vec4());
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, Color{0, 0, 0, 0}.vec4());
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, (o.error ? s.error : s.primary).vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, margin});
    // A multiline input is at least a line, also in a short field: ImGui takes a height <= 0 as "the available height
    // minus that", which would grow the input to the window's height. With a label, the placeholder shows only while
    // editing (the label sits where it would).
    const float inputH = o.multiline ? std::max(h - inputY - dp(8), lineH) : 0.0f;
    const std::string_view hint =
        (!o.placeholder.empty() && (!hasLabel || st.focused)) ? std::string_view{o.placeholder} : std::string_view{};
    textFieldInput(st, value, o, {f.inputW, inputH}, hint, res);
    const bool active = st.active, dis = st.disabled;
    bool hovered = st.hovered;
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    ImGui::PopFont();

    // Clicking anywhere in the container (but the trailing icon) focuses the input, on the next frame.
    const bool claimContainer =
        o.opener != FieldOpener::Button && textFieldContainerClick(st, f, trail, f.p.x + w - dp(50));
    if (claimContainer) hovered = true;
    if (trail) {
        ImGui::SetCursorScreenPos({f.p.x + w - dp(48) - dp(2), f.p.y + (o.multiline ? dp(4) : (h - dp(48)) * 0.5f)});
        textFieldTrailingButton(st, o, {dp(48), dp(48)}, res);
    }
    field::drawFieldDecor(f, field::requiredLabel(o.label, o.field.required), active, hovered, !value.empty(), o.error,
                          dis, o.leadingIcon, trailing, ImGui::GetID("##lbl"), o.multiline);
    textFieldClaimHover(claimContainer);

    ImGui::SetCursorScreenPos(f.p);
    ImGui::Dummy({w, h});
    if (!o.supporting.empty()) {
        ImVec2 sp = ImGui::GetCursorScreenPos();
        field::drawSupporting({f.p.x, f.p.y + h}, w, o.supporting, o.error, dis);
        ImGui::SetCursorScreenPos({sp.x, f.p.y + h});
        ImGui::Dummy({w, dp(20)});
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return res;
}

} // namespace imlui::md
