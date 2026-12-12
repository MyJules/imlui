// The colorpicker feature's neutral look, and the look a color field draws with (colorFieldLook()). The neutral look
// is what a skin with no color field look of its own and no base that has one draws with (a skin written from scratch,
// `imlui_skin(<name> ...)` without BASE): it draws only through the active skin and the theme, never in a design of
// its own. The field is the skin's own text field (Skin::textField, a FieldOpener::Button: the whole field opens the
// picker) showing the hex value, with the color's swatch at its right end in the skin's control radius, outlined in
// `outlineVariant`; the popup is a surface in `surfaceContainerHigh` with the skin's overlay radius and border, the
// shared picker in it (widgets::colorPickerBody()) with the skin's text field as its hex box, which has the keyboard
// as the popup opens (Enter on the field, then type a color: an invalid one shows the skin's error state, Escape puts
// the color back).
export module imlui.features.colorpicker.neutral;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.colorpicker.look;
import imlui.features.looks;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.widgets.anchored_popup;
import imlui.widgets.calendar_view;
import imlui.widgets.color_field;
import imlui.widgets.common;
import imlui.widgets.surface;

export namespace imlui::colorpicker {

/// The neutral color field look (see above). Final: a skin that wants its own derives from ColorFieldLook, or from
/// another skin's look.
class NeutralColorFieldLook final : public ColorFieldLook {
public:
    bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                    const FieldOptions& field) const override;
    [[nodiscard]] ImVec2 colorFieldSize(Color c, std::string_view label, float width,
                                        const FieldOptions& field) const override;
};

/// The neutral look, one for the program.
[[nodiscard]] const NeutralColorFieldLook& neutralColorFieldLook();

/// The look the color fields draw with: the active skin's (its own, else its base's: imlui.features.looks), else the
/// neutral one.
[[nodiscard]] const ColorFieldLook& colorFieldLook();
/// The look the skin registered as `skin` draws color fields with (its own, a base's, else the neutral one).
[[nodiscard]] const ColorFieldLook& colorFieldLookOf(std::string_view skin);

} // namespace imlui::colorpicker

module :private;

namespace imlui::colorpicker {

namespace {

constexpr float pickerWidth = 240.0f; ///< dp, the picker in the popup
constexpr float popupMargin = 8.0f;   ///< dp, between the popup and the window's edges

TextFieldOptions fieldOptions(std::string_view label, float width, const FieldOptions& field) {
    TextFieldOptions o;
    o.label = label;
    o.field = field;
    o.width = width;
    o.opener = FieldOpener::Button;
    return o;
}

} // namespace

ImVec2 NeutralColorFieldLook::colorFieldSize(Color, std::string_view label, float width,
                                             const FieldOptions& field) const {
    return skin().textFieldSize(fieldOptions(label, width, field));
}

bool NeutralColorFieldLook::colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                                       const FieldOptions& field) const {
    const Scheme& s = widgets::scheme();
    const SkinTokens& tk = skin().tokens();
    ImGui::PushID(id);
    std::string hex = toHex(*c);
    TextFieldOptions o = fieldOptions(label, width, field);
    o.open = ImGui::IsPopupOpen("##picker");
    const TextFieldResult res = skin().textField("##field", hex, o);
    const bool disabled = widgets::itemDisabled();
    if (res.opened) ImGui::OpenPopup("##picker");

    // The swatch, square, at the box's right end inside its padding.
    const ImVec2 a{res.box.x, res.box.y}, b{a.x + res.box.width, a.y + res.box.height};
    const float side = std::floor(std::min(res.box.height - 2.0f * dp(tk.gap), dp(tk.iconSize)));
    if (side > 0) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 sa{std::round(b.x - dp(tk.paddingX) - side), std::round((a.y + b.y - side) * 0.5f)};
        const ImVec2 sb{sa.x + side, sa.y + side};
        const float r = std::min(dp(tk.controlRadius), side * 0.5f);
        draw::fillRoundRect(dl, sa, sb, r, disabled ? widgets::disabledContainer() : c->withAlpha(1.0f));
        draw::strokeRoundRect(dl, sa, sb, r, s.outlineVariant, std::max(1.0f, dp(1)));
    }

    bool changed = false;
    // The picker and the padding on each side: the width assumed before the first open.
    const float pad = dp(tk.gap) * 2.0f, whole = dp(pickerWidth) + 2.0f * pad, radius = dp(tk.overlayRadius);
    const auto [pa, pb] = widgets::popupAnchor(a, b, whole, dp(popupMargin));
    const widgets::AnchoredPopup anchored = widgets::placeAnchoredPopup("##picker", pa, pb, whole, dp(4), radius);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, s.surfaceContainerHigh.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, s.outlineVariant.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, pad});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, radius);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, tk.strokeWidth > 0 ? std::max(1.0f, dp(tk.strokeWidth)) : 0.0f);
    const bool open = ImGui::BeginPopup("##picker", ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the picker's window, the element's
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    widgets::trackAnchoredPopup(anchored, open);
    if (open) {
        widgets::pushSurface(s.surfaceContainerHigh);
        // The hex box is the skin's text field, without the icon a look of its own gives it (the skin's pack's). It
        // takes the keyboard as the popup opens: the field is a button, so a color is typed here.
        changed = widgets::colorPickerBody(
            c, hex, alpha, dp(pickerWidth),
            [](std::string& value, const TextFieldOptions& h) {
                TextFieldOptions plain = h;
                plain.leadingIcon = {};
                return skin().textField("##hex", value, plain);
            },
            ImGui::IsWindowAppearing());
        widgets::popSurface();
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return changed;
}

const NeutralColorFieldLook& neutralColorFieldLook() {
    static const NeutralColorFieldLook look;
    return look;
}

const ColorFieldLook& colorFieldLook() { return lookOf<ColorFieldLook>(featureName, neutralColorFieldLook()); }

const ColorFieldLook& colorFieldLookOf(std::string_view skin) {
    const auto* look = dynamic_cast<const ColorFieldLook*>(resolveLook(featureName, skin).look);
    return look ? *look : neutralColorFieldLook();
}

} // namespace imlui::colorpicker
