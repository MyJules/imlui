// Color field: swatch + hex value that opens a color picker popup.
export module imlui.widgets.color_field;

import std;

import imgui;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.widgets.common;
import imlui.widgets.anchored_popup;
import imlui.widgets.field;
import imlui.runtime.layout_box;
import imlui.language;

export namespace imlui::widgets {

/// Applies the text of a color field's hex box to `*c`. While the user types (`final` false) only a complete
/// "#RRGGBB" or "#RRGGBBAA" counts, so "#123" on the way to "#123456" isn't taken for #112233 (nor "#1234" for an
/// RGBA color); when the edit ends (`final`: Enter, or the box lost focus) the short "#RGB" and "#RGBA" count too. An
/// alpha ("#RGBA", "#RRGGBBAA") is kept only with `alpha`, else the color is opaque. Returns whether `text` was taken.
bool applyHexInput(Color* c, std::string_view text, bool final, bool alpha);

/// The hex box under the picker, drawn by the skin: textField()'s parameters but the ID ("##hex").
using HexField = std::function<TextFieldResult(std::string& value, const TextFieldOptions& o)>;
/// The hex box of a color field's flyout (`hexField`, editing by applyHexInput()), `width` wide. `hex` is toHex(*c) on
/// the way in, and is kept so when the box changes the color. A text that isn't a color when the edit ends (Enter, the
/// box lost focus) stays in the box with the skin's error state (TextFieldOptions::error) until it is edited, or
/// another color is picked beside it (`picked`: this frame), the box keeping the keyboard after Enter to mend it;
/// Escape puts back the color from before the edit. With `focusHex` the hex box takes the keyboard (as a popup opens:
/// typing a color straight away). Call it inside the open popup. Returns whether `*c` changed.
bool colorHexBox(Color* c, std::string& hex, bool alpha, float width, const HexField& hexField, bool picked = false,
                 bool focusHex = false);
/// A color field's flyout content, shared by the skins: ImGui's color picker `width` wide and, under it, the hex box
/// (colorHexBox(), with its parameters).
bool colorPickerBody(Color* c, std::string& hex, bool alpha, float width, const HexField& hexField,
                     bool focusHex = false);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

namespace {

/// The hex box being edited, and its text. The box's buffer is made from the color each frame, so a short form
/// typed but not applied yet ("#123") is kept here until the edit ends, and a text refused when it ended until it is
/// edited again (`rejected`). One box at a time has the keyboard.
struct HexEdit {
    ImGuiID id = 0;
    std::string text;
    Color before; ///< the color when the edit began: what Escape puts back
    bool rejected = false;
    bool refocus = false; ///< refused by Enter: the box takes the keyboard back, to mend it
};
HexEdit hexEdit;

} // namespace

bool applyHexInput(Color* c, std::string_view text, bool final, bool alpha) {
    const bool hash = text.starts_with('#');
    const std::size_t digits = text.size() - (hash ? 1 : 0);
    if (!final && digits != 6 && digits != 8) return false;
    // The field holds hex digits only, so typing them without the '#' a color spec needs is fine here.
    const auto parsed = hash ? parseHex(text) : parseHex("#" + std::string{text});
    if (!parsed) return false;
    // #RGBA / #RRGGBBAA parse with an alpha, which only an alpha picker keeps.
    *c = alpha ? *parsed : parsed->withAlpha(1.0f);
    return true;
}

bool colorPickerBody(Color* c, std::string& hex, bool alpha, float width, const HexField& hexField, bool focusHex) {
    const Color before = *c;
    // The popup takes its content's width: a fill in it doesn't read the popup's width.
    layout::pushBox(layout::shrinkToFitBox(width, width));
    float v[4] = {c->r, c->g, c->b, c->a};
    ImGui::SetNextItemWidth(width);
    ImGuiColorEditFlags fl = ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview |
                             ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_PickerHueBar |
                             ImGuiColorEditFlags_NoInputs;
    if (alpha)
        fl |= ImGuiColorEditFlags_AlphaBar;
    else
        fl |= ImGuiColorEditFlags_NoAlpha;
    const bool picked = ImGui::ColorPicker4("##pick", v, fl);
    if (picked) {
        *c = {v[0], v[1], v[2], alpha ? v[3] : 1.0f};
        hex = toHex(*c);
    }
    ImGui::Dummy({0, dp(4)});
    colorHexBox(c, hex, alpha, width, hexField, picked, focusHex);
    layout::popBox();
    return *c != before;
}

bool colorHexBox(Color* c, std::string& hex, bool alpha, float width, const HexField& hexField, bool picked,
                 bool focusHex) {
    const Color before = *c;
    const ImGuiID id = ImGui::GetID("##hex");
    if (picked && hexEdit.id == id) hexEdit = {}; // the picker's color replaces a refused text
    TextFieldOptions o;
    o.label = language::text("Hex");
    o.outlined = true;
    o.width = width;
    o.leadingIcon = "tag";
    const bool rejected = hexEdit.id == id && hexEdit.rejected;
    o.error = rejected;
    std::string buf = rejected ? hexEdit.text : hex; // fits the small-string buffer
    if (focusHex || (rejected && std::exchange(hexEdit.refocus, false))) ImGui::SetKeyboardFocusHere();
    const TextFieldResult r = hexField(buf, o);
    if (r.changed) {
        if (hexEdit.id != id) hexEdit = {.id = id, .text = {}, .before = *c, .rejected = false, .refocus = false};
        hexEdit.text = buf;
        hexEdit.rejected = false;
        applyHexInput(c, buf, false, alpha);
    }
    if (r.canceled && hexEdit.id == id) {
        *c = hexEdit.before;
        hex = toHex(*c);
        hexEdit = {};
    } else if ((r.accepted || r.committed) && !(hexEdit.id == id && hexEdit.rejected)) {
        // The box's buffer holds what it was given this frame; the text typed is the last edit's.
        const std::string text = hexEdit.id == id ? hexEdit.text : buf;
        if (applyHexInput(c, text, true, alpha) || text.empty()) {
            hex = toHex(*c);
            hexEdit = {};
        } else {
            hexEdit = {.id = id,
                       .text = text,
                       .before = hexEdit.id == id ? hexEdit.before : *c,
                       .rejected = true,
                       .refocus = r.accepted};
        }
    }
    return *c != before;
}

} // namespace imlui::widgets
