// Fluent inputs: Fluent UI React v9's Field with an Input, Textarea, SpinButton or Dropdown, for Skin::textField,
// Skin::spinBox, Skin::dropdown and ColorFieldLook::colorField (the colorpicker feature's Fluent look). Same items,
// IDs, editing, callbacks and return values as the Material skin's (the core's shared input behaviour, imlui.widgets);
// only the look and the metrics are Fluent's:
//
//   the field  -> v9's Field (vertical): the label (body1, neutralForeground1) above the control, 2dp above and 4dp
//                 below its 20dp line; the hint below it (caption1, neutralForeground3, 2dp above its 16dp line); with
//                 `error` the hint is the validation message: statusDanger.foreground1 after a 12dp error icon.
//                 `required` (v9's Label): an asterisk 4dp after the label, colorPaletteRedForeground3
//                 (neutralForegroundDisabled when disabled). `labelPosition = "side"` (v9's
//                 orientation="horizontal"): the label in a column a third of the field's width (33%, 12dp kept free
//                 at its right), its line centered on the control's first controlHeight; the control and the hint in
//                 the rest. Without a label the column stays empty, so such fields line up. The natural width keeps
//                 the control's (280dp...) and adds the column.
//   the box    -> v9's Input (outline): neutralBackground1 inside a neutralStroke1 border whose bottom edge is
//                 neutralStrokeAccessible (Hover; Pressed while focused), controlRadius corners; focused, a 2dp
//                 compoundBrandStroke underline grows from the middle in 200ms (durationNormal) and shrinks in 50ms
//                 (durationUltraFast) on blur (tokens.inputUnderline; else a brand border); `error` makes the border
//                 statusDanger.border2 while not focused; disabled transparent inside neutralStrokeDisabled. No focus
//                 rectangle: keyboard focus shows the underline, as v9's.
//   textField  -> the text at paddingX, the placeholder in neutralForeground4; a leading icon (neutralForeground3)
//                 at paddingX - 2dp with 4dp after it; a trailing icon (or a password's reveal toggle) mirrored at the
//                 right, a transparent inner button (the icon neutralForeground2BrandHover / Pressed), not a tab stop.
//                 Multiline (Textarea): `height` is the label and the box together.
//   spinBox    -> v9's SpinButton: the text at paddingX - 2dp, the increment and decrement buttons stacked in a column
//                 three quarters of controlHeight wide (24dp) at the right edge, each half the height, transparent
//                 (subtleBackgroundHover / Pressed, chevrons neutralForeground3, Hover, Pressed).
//   dropdown   -> v9's Dropdown: the box with the selected item at paddingX and a chevron (iconSize,
//                 neutralStrokeAccessible) paddingX - 2dp from the right; the underline while open or focused. Its
//                 listbox: 4dp padding, rows controlHeight high 2dp apart, the controlRadius highlight
//                 neutralBackground1Hover / Pressed, a 16dp checkmark before the selected row's text (every row keeps
//                 the room), `icons` after it. The flyout surface is the menus' (beginFlyout).
//   colorField -> a Dropdown showing a swatch and the hex value; its flyout holds ImGui's color picker and a Fluent hex
//                 text box.
//
// `outlined` (Material's variant) doesn't change the Fluent look. Natural widths are the Material skin's (280, 200,
// 240dp), so a layout keeps its widths across designs.
export module imlui.skin.fluent.inputs;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.button;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.runtime.frame_request;
import imlui.runtime.layout_box;
import imlui.widgets.color_field;
import imlui.widgets.common;
import imlui.widgets.field;
import imlui.widgets.spin_box;
import imlui.widgets.text_field;

export namespace imlui::fluent {

/// Fluent constants without a token, in dp.
inline constexpr float innerButtonMargin = 4.0f; ///< a text box's inner button: its margin inside the box
inline constexpr float flyoutGap = 4.0f;         ///< between a control and its flyout
inline constexpr float listboxPadding = 4.0f;    ///< a combo box's listbox padding (v9's spacingHorizontalXS)
inline constexpr float listboxRowGap = 2.0f;     ///< between its rows (v9's spacingHorizontalXXS)
inline constexpr float swatchInset = 6.0f;       ///< a color field's swatch inset from the box's top and bottom
inline constexpr float pickerPadding = 16.0f;    ///< the color flyout's padding
inline constexpr float pickerWidth = 240.0f;     ///< the color picker's width (ColorFieldLook::colorField's)
/// The focus underline's durations, seconds: v9's durationNormal growing in, durationUltraFast shrinking out.
inline constexpr float underlineGrowSeconds = 0.2f, underlineShrinkSeconds = 0.05f;

/// Skin::textField's parameters: a Fluent text box.
TextFieldResult textField(const Look& look, const char* id, std::string& value, const TextFieldOptions& o);
/// The size textField() takes with the same options.
[[nodiscard]] ImVec2 textFieldSize(const Look& look, const TextFieldOptions& o);

/// Skin::spinBox's parameters: a Fluent number box with inline spin buttons. Returns whether the value changed.
bool spinBox(const Look& look, const char* id, double* v, double vmin, double vmax, double step, int decimals,
             std::string_view label, float width, bool outlined, const FieldOptions& field);
/// The size spinBox() takes with the same label, width and field options.
[[nodiscard]] ImVec2 spinBoxSize(const Look& look, std::string_view label, float width, bool outlined,
                                 const FieldOptions& field);

/// Skin::dropdown's parameters: a Fluent combo box. Returns whether `*current` changed.
bool dropdown(const Look& look, const char* id, const std::vector<std::string>& items, int* current,
              const DropdownOptions& o, const std::vector<std::string>& icons);
/// The size dropdown() takes with the same options.
[[nodiscard]] ImVec2 dropdownSize(const Look& look, const DropdownOptions& o);

/// ColorFieldLook::colorField's parameters: a Fluent color drop-down. Returns whether `*c` changed.
bool colorField(const Look& look, const char* id, Color* c, std::string_view label, bool alpha, float width,
                const FieldOptions& field);
/// The size colorField() takes with the same color, label, width and field options.
[[nodiscard]] ImVec2 colorFieldSize(const Look& look, Color c, std::string_view label, float width,
                                    const FieldOptions& field);

/// One row of a combo box's listbox (v9's Option): as wide as the widest row (layout::claimWidth in the flyout's
/// shrink-to-fit box), `height` pixels high (0: flyoutRowHeight()), a controlRadius highlight (neutralBackground1Hover
/// / Pressed), the checkmark slot (a checkmark on the selected row), the icon, the text in neutralForeground1. Returns
/// true when chosen (the popup closes).
bool listboxRow(const Look& look, const char* id, std::string_view label, std::string_view icon, bool selected,
                float height = 0.0f);
/// The height of a listbox row (controlHeight: v9's Option, 6dp + a 20dp line + 6dp at medium).
[[nodiscard]] float flyoutRowHeight(const Look& look);
/// The height of a field's label above its control: 2dp, a body line (at least 20dp), 4dp; 0 without a label.
[[nodiscard]] float headerHeight(const Look& look, std::string_view label);
/// The fraction of a horizontal field's width its label column takes (v9's 33%).
inline constexpr float horizontalLabelFraction = 0.33f;
/// Where a field's parts go, in pixels from its top-left.
struct FieldBox {
    float w = 0;        ///< the whole field
    float labelW = 0;   ///< horizontal: the label column (the control starts there); 0 when vertical
    float headerH = 0;  ///< vertical: the label above the control (headerHeight); 0 when horizontal
    float controlW = 0; ///< the control's (and the hint's) width
};
/// The field box of a field `w` pixels wide with `label` and `field`'s orientation.
[[nodiscard]] FieldBox fieldBox(const Look& look, float w, std::string_view label, const FieldOptions& field);
/// The height of a hint or validation message below a control: 2dp and a caption line (at least 16dp); 0 without one.
[[nodiscard]] float descriptionHeight(std::string_view text);
/// A spin box's button column width in pixels: three quarters of controlHeight (v9's 24dp).
[[nodiscard]] float spinButtonWidth(const Look& look);
/// The focus underline's progress under `id` this frame: towards 1 while `focused` (underlineGrowSeconds,
/// decelerating), else towards 0 (underlineShrinkSeconds). Starts at its target.
float underlineProgress(ImGuiID id, bool focused);
/// The span of a focus underline at `progress` along [x0, x1]: centered, `progress` of the width (v9's scaleX from the
/// middle). Empty at 0, the whole width at 1.
[[nodiscard]] std::pair<float, float> underlineSpan(float x0, float x1, float progress);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

/// A field's width for `width` (resolved by layout::itemWidth) whose control's natural width is `natural`: horizontal,
/// the label column comes on top of the natural width.
[[nodiscard]] float fieldWidth(float width, float natural, const FieldOptions& field);

namespace {

constexpr Color inputsClear{0, 0, 0, 0};
constexpr float bodyLineDp = 20.0f;    ///< v9's lineHeightBase300 (body1)
constexpr float captionLineDp = 16.0f; ///< v9's lineHeightBase200 (caption1)
constexpr float fieldSpacingDp = 2.0f; ///< v9's spacingVerticalXXS around a field's label and hint

/// A text line's box: the style's line, at least v9's line height.
float lineBox(TextStyle style, float cssLineDp) { return std::max(linePixels(style), dp(cssLineDp)); }

/// Fluent's validation message color: the danger status's foreground1 (cranberry).
Color dangerText(const Look& look) { return look.colors.statusDanger.foreground1; }
/// An input's border in error: the danger status's border2.
Color dangerBorder(const Look& look) { return look.colors.statusDanger.border2; }

/// The inner padding before a v9 input's content (contentBefore / After, a dropdown's chevron): paddingX - 2dp
/// (spacingHorizontalMNudge).
float contentInset(const Look& look) { return std::max(0.0f, paddingX(look) - dp(2.0f * look.tokens.density)); }
/// Between an input's icon and its text (v9's root gap and input padding, 2dp each).
float contentGap(const Look& look) { return dp(4.0f * look.tokens.density); }

/// An inner button's side: the control height less the margins above and below.
float innerButtonSide(const Look& look) { return std::max(1.0f, controlHeight(look) - 2.0f * dp(innerButtonMargin)); }

/// What an input box is doing, for its colors.
struct BoxState {
    bool focused = false; ///< editing, open, or keyboard focus: the Pressed strokes and the underline
    bool hovered = false;
    bool pressed = false; ///< the mouse held on it: the underline's Pressed color
    bool disabled = false;
    bool error = false;
};

/// The colors an input box's background is painted with (Fluent UI React v9's Input and Dropdown styles).
ControlColors inputColors(const Look& look, const BoxState& s) {
    const Colors& c = look.colors;
    if (s.disabled)
        return {c.transparentBackground, c.neutralStrokeDisabled, c.neutralStrokeDisabled, c.neutralForegroundDisabled};
    if (s.error && !s.focused)
        return {c.neutralBackground1, dangerBorder(look), dangerBorder(look), c.neutralForeground1};
    Color stroke = c.neutralStroke1, accessible = c.neutralStrokeAccessible;
    if (s.focused) {
        stroke = c.neutralStroke1Pressed;
        accessible = c.neutralStrokeAccessiblePressed;
    } else if (s.hovered) {
        stroke = c.neutralStroke1Hover;
        accessible = c.neutralStrokeAccessibleHover;
    }
    return {c.neutralBackground1, stroke, look.tokens.inputUnderline ? accessible : stroke, c.neutralForeground1};
}

/// Draws an input box's background and border in [a, b] (before its content).
void drawInputBox(ImDrawList* dl, const Look& look, ImVec2 a, ImVec2 b, const BoxState& s) {
    drawControl(dl, a, b, controlRadius(look), inputColors(look, s), strokeWidth(look));
}

/// Draws what marks an input box as focused (after its content): the underline growing from the middle (its progress
/// under the current ID scope's "##underline"), or without tokens.inputUnderline a brand border.
void drawInputState(ImDrawList* dl, const Look& look, ImVec2 a, ImVec2 b, const BoxState& s) {
    const float progress = underlineProgress(ImGui::GetID("##underline"), s.focused && !s.disabled);
    if (s.disabled) return;
    const float radius = controlRadius(look);
    const Color brand = s.pressed ? look.colors.compoundBrandStrokePressed : look.colors.compoundBrandStroke;
    if (!look.tokens.inputUnderline) {
        if (s.focused && strokeWidth(look) > 0) draw::strokeRoundRect(dl, a, b, radius, brand, strokeWidth(look));
        return;
    }
    const auto [x0, x1] = underlineSpan(a.x, b.x, progress);
    if (x1 - x0 < 0.5f) return;
    dl->PushClipRect({x0, a.y}, {x1, b.y}, true);
    drawUnderline(dl, a, b, radius, brand, dp(look.tokens.inputUnderlineWidth));
    dl->PopClipRect();
}

constexpr float horizontalLabelGapDp = 12.0f; ///< v9's horizontal label's marginRight (spacingHorizontalM)
constexpr float requiredGapDp = 4.0f;         ///< v9's Label: the asterisk's paddingLeft (spacingHorizontalXS)

/// Draws a field's label for the field at `p` laid out as `box`: above the control, or in the horizontal label column
/// centered on the control's first line. With `field.required`, v9's asterisk after it. A label wider than its room
/// (the field's width, or the column less its gap) is cut with an ellipsis and the asterisk follows the cut as it
/// follows a whole label; only the asterisk when not even an ellipsis fits before it, nothing when not even that fits.
void drawFieldLabel(ImDrawList* dl, const Look& look, ImVec2 p, const FieldBox& box, std::string_view label,
                    const FieldOptions& field, bool dis) {
    if (label.empty()) return;
    const float line = linePixels(bodyStyle);
    float top = 0, w = box.w;
    if (box.labelW > 0) {
        top = p.y + (controlHeight(look) - line) * 0.5f;
        w = std::max(0.0f, box.labelW - dp(horizontalLabelGapDp));
    } else {
        top = p.y + dp(fieldSpacingDp * look.tokens.density) + (lineBox(bodyStyle, bodyLineDp) - line) * 0.5f;
    }
    if (w <= 0) return;
    const float gap = dp(requiredGapDp), star = field.required ? draw::measure(bodyStyle, "*").x : 0.0f;
    // The label as it is when it fits (no copy, its width measured once); only a cut one is built.
    std::string_view shown = label;
    std::string cut;
    float shownW = draw::measure(bodyStyle, label).x;
    bool asterisk = field.required;
    if (shownW + (field.required ? gap + star : 0.0f) > w) {
        // The asterisk stays after the cut; alone when not even an ellipsis fits before it.
        cut = field.required ? draw::fitText(bodyStyle, label, w - gap - star) : draw::fitText(bodyStyle, label, w);
        shown = cut;
        asterisk = field.required && star <= w;
        shownW = asterisk && !cut.empty() ? draw::measure(bodyStyle, cut).x : 0.0f; // only the asterisk needs it
    }
    const float over = lineOverhang(bodyStyle); // cut at the column's width only, not the letters' ends
    dl->PushClipRect({p.x, top - over}, {p.x + w, top + line + over}, true);
    const Colors& c = look.colors;
    if (!shown.empty())
        draw::drawText(dl, bodyStyle, {p.x, top}, dis ? c.neutralForegroundDisabled : c.neutralForeground1, shown);
    if (asterisk)
        draw::drawText(dl, bodyStyle, {shown.empty() ? p.x : p.x + shownW + gap, top},
                       dis ? c.neutralForegroundDisabled : c.paletteRedForeground3, "*");
    dl->PopClipRect();
}

/// Draws a field's hint (or, in error, its validation message after the error icon) below the control whose
/// bottom-left is `at`.
void drawDescription(ImDrawList* dl, const Look& look, ImVec2 at, float w, std::string_view text, bool error,
                     bool dis) {
    if (text.empty()) return;
    const Colors& c = look.colors;
    const Color color = dis ? c.neutralForegroundDisabled : (error ? dangerText(look) : c.neutralForeground3);
    const float box = lineBox(captionStyle, captionLineDp);
    const float top = at.y + dp(fieldSpacingDp);
    float x = at.x;
    dl->PushClipRect({at.x, top}, {at.x + w, top + box}, true);
    if (error) {
        // v9's validation icon: 12dp, 4dp (spacingHorizontalXS) before the message.
        constexpr float iconDp = 12.0f;
        draw::drawIcon(dl, "error_circle", {x + dp(iconDp) * 0.5f, top + box * 0.5f}, iconDp, color);
        x += dp(iconDp) + dp(4);
    }
    draw::drawText(dl, captionStyle, {x, top + (box - linePixels(captionStyle)) * 0.5f}, color, text);
    dl->PopClipRect();
}

/// Pushes the colors an input's ImGui item is drawn with: no frame (the box is drawn around it), Fluent's text and
/// placeholder colors, the caret, and no ImGui nav rectangle; its font, and the `margin` above and below a single line
/// (widgets::field::inputMargin()). popInputStyle() after.
void pushInputStyle(const Look& look, bool dis, float margin) {
    const Colors& c = look.colors;
    ImGui::PushStyleColor(ImGuiCol_FrameBg, inputsClear.vec4());
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, inputsClear.vec4());
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, inputsClear.vec4());
    ImGui::PushStyleColor(ImGuiCol_NavCursor, inputsClear.vec4());
    ImGui::PushStyleColor(ImGuiCol_Text, (dis ? c.neutralForegroundDisabled : c.neutralForeground1).vec4());
    // The placeholder (hint).
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, (dis ? c.neutralForegroundDisabled : c.neutralForeground4).vec4());
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, c.neutralForeground1.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, margin});
    // The box draws its own border: the editor inside it has none (ImGui's style gives frames the stroke width).
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    // Disabled, the text is neutralForegroundDisabled as it is: ImGui's disabled alpha (BeginDisabled) would dim it a
    // second time, to 1.2:1 on the field. Undone only where ImGui dimmed (not in an inert scope, an exiting element's,
    // where a nested BeginDisabled doesn't), so any fade around it stays.
    const ImGuiStyle& style = ImGui::GetStyle();
    const bool undim = dis && widgets::disabledDimmed() && style.DisabledAlpha > 0.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, undim ? std::min(1.0f, style.Alpha / style.DisabledAlpha) : style.Alpha);
    pushFont(bodyStyle);
}

void popInputStyle() {
    ImGui::PopFont();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(7);
}

// ---- Combo box rows

} // namespace

bool listboxRow(const Look& look, const char* id, std::string_view label, std::string_view icon, bool selected,
                float height) {
    const Colors& col = look.colors;
    const float d = look.tokens.density;
    // v9: 8dp (spacingHorizontalS) in; the 16dp check with -2dp before and 2dp after it; 4dp (column gap) to the text.
    constexpr float checkDp = 16.0f;
    const float padX = gap(look), check = dp(checkDp);
    const float checkX = std::max(0.0f, padX - dp(2.0f * d)), afterCheck = dp(2.0f * d) + dp(4.0f * d);
    Content ct = content(look, label, icon);
    if (ct.gap > 0) {
        ct.width -= ct.gap;
        ct.gap = dp(4.0f * d);
        ct.width += ct.gap;
    }
    const float h = height > 0 ? height : flyoutRowHeight(look);
    const float w = layout::claimWidth(checkX + check + afterCheck + ct.width + padX);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_Header, inputsClear.vec4());
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, inputsClear.vec4());
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, inputsClear.vec4());
    ImGui::PushStyleColor(ImGuiCol_NavCursor, inputsClear.vec4());
    const bool clicked = ImGui::Selectable(id, selected, ImGuiSelectableFlags_None, {w, h});
    ImGui::PopStyleColor(4);
    const ItemState item = itemState();
    const State state = stateOf(item);
    const Color fill = state == State::Hover     ? col.neutralBackground1Hover
                       : state == State::Pressed ? col.neutralBackground1Pressed
                                                 : inputsClear;
    const Color text = state == State::Disabled ? col.neutralForegroundDisabled : col.neutralForeground1;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{p.x + w, p.y + h};
    const float radius = controlRadius(look);
    if (fill.a > 0) draw::fillRoundRect(dl, p, q, radius, fill);
    const float cy = p.y + h * 0.5f;
    if (selected) draw::drawIcon(dl, "checkmark", {p.x + checkX + check * 0.5f, cy}, checkDp, text);
    drawContent(dl, ct, p.x + checkX + check + afterCheck, cy, text);
    // v9's active option: a 2dp strokeFocus2 border 2dp outside the row.
    if (item.focused) {
        const float out = dp(2);
        drawFocusRect(dl, {p.x - out, p.y - out}, {q.x + out, q.y + out}, radius + out, look);
    }
    return clicked;
}

namespace {

/// A spin box's button in [a, b]: transparent, the subtle fills on hover and press (rounded at `corners`), a chevron
/// centered at `iconCy`. Returns true when clicked.
bool spinButton(const Look& look, const char* id, ImVec2 a, ImVec2 b, std::string_view icon, float iconCy,
                ImDrawFlags corners) {
    ImGui::SetCursorScreenPos(a);
    const bool clicked = invisibleButton(id, {std::max(1.0f, b.x - a.x), std::max(1.0f, b.y - a.y)});
    const ItemState item = itemState();
    const Colors& c = look.colors;
    Color fill = inputsClear, glyph = c.neutralForeground3;
    switch (stateOf(item)) {
    case State::Hover:
        fill = c.subtleBackgroundHover;
        glyph = c.neutralForeground3Hover;
        break;
    case State::Pressed:
        fill = c.subtleBackgroundPressed;
        glyph = c.neutralForeground3Pressed;
        break;
    case State::Disabled: glyph = c.neutralForegroundDisabled; break;
    case State::Rest: break;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (fill.a > 0) draw::fillRoundRect(dl, a, b, controlRadius(look), fill, corners);
    draw::drawIcon(dl, icon, {std::round((a.x + b.x) * 0.5f), iconCy}, iconSize(look) * 0.8f, glyph);
    if (item.focused) drawFocusRect(dl, a, b, controlRadius(look), look);
    return clicked;
}

// ---- Text field

struct TextFieldLayout {
    FieldBox box;
    float w = 0; ///< the control's width
    float headerH = 0;
    float boxH = 0;
    float lineH = 0;
    float inputDy = 0;                   ///< the input's top, from the box's
    float inputH = 0;                    ///< multiline: the input's height
    float inputMargin = 0;               ///< one line: the margin above and below it (widgets::field::inputMargin())
    float inputLeft = 0, inputRight = 0; ///< the input's insets from the box's left and right
    float leadX = 0;                     ///< the leading icon's center, from the box's left
    float trailX = 0;                    ///< the trailing icon's center, from the box's right
    float trailSide = 0;                 ///< the trailing button's side
    bool lead = false, trail = false;
    ImVec2 size; ///< header, box (or what of the input overhangs it), description
};

TextFieldLayout textFieldLayout(const Look& look, const TextFieldOptions& o) {
    TextFieldLayout l;
    l.box = fieldBox(look, fieldWidth(o.width, dp(280), o.field), o.label, o.field);
    l.w = l.box.controlW;
    l.headerH = l.box.headerH;
    l.lineH = o.multiline ? lineAdvance(bodyStyle) : linePixels(bodyStyle);
    const float ch = controlHeight(look);
    if (o.multiline) {
        // `height` is the header and the box, like md's container (its label is inside).
        const float total = o.height > 0 ? o.height : dp(120);
        l.boxH = std::max(total - l.headerH, ch);
    } else {
        l.boxH = ch;
    }
    // The first line sits where a single line does; a multiline input fills the box down to the same inset.
    l.inputDy = (ch - l.lineH) * 0.5f;
    if (o.multiline)
        l.inputH = std::max(l.boxH - 2.0f * l.inputDy, l.lineH);
    else
        l.inputMargin = widgets::field::inputMargin(l.boxH, l.inputDy, bodyStyle);
    l.lead = showsIcon(o.leadingIcon);
    l.trail = showsIcon(widgets::textFieldTrailingIcon(o, false, "eye", "eye_off"));
    const float icon = dp(iconSize(look));
    const float inset = contentInset(look);
    l.leadX = inset + icon * 0.5f;
    l.trailX = inset + icon * 0.5f;
    l.trailSide = innerButtonSide(look);
    l.inputLeft = l.lead ? inset + icon + contentGap(look) : paddingX(look);
    l.inputRight = l.trail ? inset + icon + contentGap(look) : paddingX(look);
    const float input = l.inputDy + (o.multiline ? l.inputH : l.lineH);
    l.size = {l.box.w, l.headerH + std::max(l.boxH, input) + descriptionHeight(o.supporting)};
    return l;
}

} // namespace

float flyoutRowHeight(const Look& look) { return controlHeight(look); }

float headerHeight(const Look& look, std::string_view label) {
    return label.empty() ? 0.0f : lineBox(bodyStyle, bodyLineDp) + dp(3.0f * fieldSpacingDp * look.tokens.density);
}

float descriptionHeight(std::string_view text) {
    return text.empty() ? 0.0f : dp(fieldSpacingDp) + lineBox(captionStyle, captionLineDp);
}

FieldBox fieldBox(const Look& look, float w, std::string_view label, const FieldOptions& field) {
    FieldBox b;
    b.w = w;
    if (field.labelPosition == LabelPosition::Side) {
        // v9's grid: the label's column 33%, the control and the hint in the rest (with or without a label).
        b.labelW = std::round(w * horizontalLabelFraction);
        b.controlW = std::max(0.0f, w - b.labelW);
    } else {
        b.headerH = headerHeight(look, label);
        b.controlW = w;
    }
    return b;
}

float fieldWidth(float width, float natural, const FieldOptions& field) {
    // A side label's field keeps the control's natural width: the whole is that over the control's share.
    return layout::itemWidth(width, field.labelPosition == LabelPosition::Side
                                        ? std::round(natural / (1.0f - horizontalLabelFraction))
                                        : natural);
}

float spinButtonWidth(const Look& look) { return controlHeight(look) * 0.75f; }

float underlineProgress(ImGuiID id, bool focused) {
    // v9's Input: in along curveDecelerateMid, out along curveAccelerateMid.
    return imlui::motion::tween(id, focused ? 1.0f : 0.0f, focused ? underlineGrowSeconds : underlineShrinkSeconds,
                                focused ? motion::curveDecelerateMid : motion::curveAccelerateMid);
}

std::pair<float, float> underlineSpan(float x0, float x1, float progress) {
    const float p = std::clamp(progress, 0.0f, 1.0f);
    const float mid = (x0 + x1) * 0.5f, half = (x1 - x0) * 0.5f * p;
    return {mid - half, mid + half};
}

ImVec2 textFieldSize(const Look& look, const TextFieldOptions& o) { return textFieldLayout(look, o).size; }

TextFieldResult textField(const Look& look, const char* id, std::string& value, const TextFieldOptions& o) {
    TextFieldResult res;
    const TextFieldLayout l = textFieldLayout(look, o);
    ImGui::PushID(id);
    widgets::TextFieldState st = widgets::textFieldState();
    const std::string_view trailing = widgets::textFieldTrailingIcon(o, st.reveal, "eye", "eye_off");

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 a{p.x + l.box.labelW, p.y + l.headerH}, b{a.x + l.w, a.y + l.boxH};
    widgets::field::FieldFrame f;
    f.p = a;
    f.w = l.w;
    f.h = l.boxH;
    const float inputX = a.x + l.inputLeft;
    // At least a pixel, also in a field narrower than its insets: ImGui takes a width <= 0 as "the available width
    // minus that", which would stretch the input past the field, over its siblings.
    const float inputW = std::max(1.0f, l.w - l.inputLeft - l.inputRight);

    st.boxMin = a;
    st.boxMax = b;
    ImGui::BeginGroup();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool scopeDis = widgets::field::scopeDisabled();
    const bool hovered = widgets::field::containerHovered(f);
    // The box goes under the input: drawn with the last frame's editing state.
    drawInputBox(dl, look, a, b, {.focused = st.focused, .hovered = hovered, .disabled = scopeDis, .error = o.error});

    ImGui::SetCursorScreenPos({inputX, a.y + l.inputDy - l.inputMargin});
    pushInputStyle(look, scopeDis, l.inputMargin);
    if (o.multiline) st.lineAdvance = l.lineH;
    // The label is above the box, so the placeholder shows whenever the text is empty (v9's).
    widgets::textFieldInput(st, value, o, {inputW, l.inputH}, o.placeholder, res);
    const bool active = st.active, dis = st.disabled;
    const bool keyboardFocus = focusVisible() && !active;
    popInputStyle();

    // Clicking anywhere in the box (but the trailing button) focuses the input, on the next frame.
    const float iconCy = a.y + controlHeight(look) * 0.5f; // on the first line
    const float trailCx = b.x - l.trailX;
    const ImVec2 ta{std::round(trailCx - l.trailSide * 0.5f), std::round(iconCy - l.trailSide * 0.5f)};
    const bool claimContainer =
        o.opener != FieldOpener::Button && widgets::textFieldContainerClick(st, f, l.trail, ta.x);
    const Colors& c = look.colors;
    const Color iconColor = dis ? c.neutralForegroundDisabled : c.neutralForeground3;
    if (l.trail) {
        // v9's contentAfter as a transparent button: no fill, the icon turning brand on hover and press; inside the
        // box, not a tab stop (like md's trailing icon).
        ImGui::SetCursorScreenPos(ta);
        widgets::textFieldTrailingButton(st, o, {l.trailSide, l.trailSide}, res);
        const State ts = stateOf(itemState());
        draw::drawIcon(dl, trailing, {trailCx, iconCy}, iconSize(look),
                       dis ? iconColor : subtleIconColor(look, ts, iconColor));
    }
    if (l.lead) draw::drawIcon(dl, o.leadingIcon, {a.x + l.leadX, iconCy}, iconSize(look), iconColor);
    const bool focused = active || keyboardFocus;
    drawInputState(dl, look, a, b,
                   {.focused = focused,
                    .pressed = focused && hovered && ImGui::IsMouseDown(ImGuiMouseButton_Left),
                    .disabled = dis,
                    .error = o.error});
    drawFieldLabel(dl, look, p, l.box, o.label, o.field, dis);
    drawDescription(dl, look, {a.x, a.y + l.size.y - l.headerH - descriptionHeight(o.supporting)}, l.w, o.supporting,
                    o.error, dis);
    widgets::textFieldClaimHover(claimContainer);

    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(l.size);
    ImGui::EndGroup();
    ImGui::PopID();
    return res;
}

// ---- Spin box

namespace {

struct SpinBoxLayout {
    FieldBox box;
    float w = 0, headerH = 0, boxH = 0, lineH = 0, inputDy = 0; ///< `w`: the box's
    float buttonW = 0;
    ImVec2 size;
};

SpinBoxLayout spinBoxLayout(const Look& look, std::string_view label, float width, const FieldOptions& field) {
    SpinBoxLayout l;
    l.box = fieldBox(look, fieldWidth(width, dp(200), field), label, field);
    l.w = l.box.controlW;
    l.headerH = l.box.headerH;
    l.boxH = controlHeight(look);
    l.lineH = linePixels(bodyStyle);
    l.inputDy = (l.boxH - l.lineH) * 0.5f;
    l.buttonW = spinButtonWidth(look);
    // The box, and the input on its line (taller only with a large font).
    l.size = {l.box.w, l.headerH + std::max(l.boxH, l.inputDy + l.lineH)};
    return l;
}

} // namespace

ImVec2 spinBoxSize(const Look& look, std::string_view label, float width, bool, const FieldOptions& field) {
    return spinBoxLayout(look, label, width, field).size;
}

bool spinBox(const Look& look, const char* id, double* v, double vmin, double vmax, double step, int decimals,
             std::string_view label, float width, bool, const FieldOptions& field) {
    const SpinBoxLayout l = spinBoxLayout(look, label, width, field);
    ImGui::PushID(id);
    ImGui::BeginGroup();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 a{p.x + l.box.labelW, p.y + l.headerH}, b{a.x + l.w, a.y + l.boxH};
    widgets::field::FieldFrame f;
    f.p = a;
    f.w = l.w;
    f.h = l.boxH;
    const float buttonsX = std::round(b.x - l.buttonW);
    const float inputX = a.x + contentInset(look);
    // At least a pixel, also in a box narrower than its insets (see textField). v9: 4dp between the text and the
    // buttons.
    const float inputW = std::max(1.0f, buttonsX - contentGap(look) - inputX);
    const double old = *v;
    int steps = 0;
    // The input's focus from the last frame: the box is drawn before the input, to stay under its text.
    const bool focused = widgets::spinBoxFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool scopeDis = widgets::field::scopeDisabled();
    const bool hovered = widgets::field::containerHovered(f);
    drawInputBox(dl, look, a, b, {.focused = focused, .hovered = hovered, .disabled = scopeDis});

    const float margin = widgets::field::inputMargin(l.boxH, l.inputDy, bodyStyle);
    ImGui::SetCursorScreenPos({inputX, a.y + l.inputDy - margin});
    pushInputStyle(look, scopeDis, margin);
    const widgets::SpinBoxInput in = widgets::spinBoxInput(v, decimals, inputW);
    const bool active = in.active, dis = in.disabled;
    const bool keyboardFocus = focusVisible() && !active;
    popInputStyle();

    // v9's SpinButton: the increment button over the decrement one, each half the box (inside its border), the
    // chevrons nudged towards the box's edges (4dp padding there, 1dp at the middle).
    const float stroke = strokeWidth(look);
    const float midY = std::round((a.y + b.y) * 0.5f);
    const float nudge = dp(1.5f * look.tokens.density);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    // BeginDisabled() only when disabled: BeginDisabled(false) still counts on ImGui's disabled stack, which an
    // exiting element's inert scope reads (widgets::inertOnly) to keep its controls from looking disabled.
    const bool atMax = *v >= vmax, atMin = *v <= vmin;
    if (atMax) ImGui::BeginDisabled();
    if (spinButton(look, "##inc", {buttonsX, a.y + stroke}, {b.x - stroke, midY}, "chevron_up",
                   (a.y + midY) * 0.5f + nudge, ImDrawFlags_RoundTopRight))
        steps = 1;
    if (atMax) ImGui::EndDisabled();
    if (atMin) ImGui::BeginDisabled();
    if (spinButton(look, "##dec", {buttonsX, midY}, {b.x - stroke, b.y - stroke}, "chevron_down",
                   (midY + b.y) * 0.5f - nudge, ImDrawFlags_RoundBottomRight))
        steps = -1;
    if (atMin) ImGui::EndDisabled();
    ImGui::PopStyleVar();
    const bool changed = widgets::spinBoxApply(v, old, steps, step, vmin, vmax);

    drawInputState(dl, look, a, b,
                   {.focused = active || keyboardFocus,
                    .pressed = active && hovered && ImGui::IsMouseDown(ImGuiMouseButton_Left),
                    .disabled = dis});
    drawFieldLabel(dl, look, p, l.box, label, field, dis);

    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(l.size);
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

// ---- Dropdown

namespace {

struct DropdownLayout {
    FieldBox box;
    float w = 0, headerH = 0, boxH = 0; ///< `w`: the box's
    ImVec2 size;
};

DropdownLayout dropdownLayout(const Look& look, const DropdownOptions& o) {
    DropdownLayout l;
    l.box = fieldBox(look, fieldWidth(o.width, dp(240), o.field), o.label, o.field);
    l.w = l.box.controlW;
    l.headerH = l.box.headerH;
    l.boxH = controlHeight(look);
    l.size = {l.box.w, l.headerH + l.boxH + descriptionHeight(o.supporting)};
    return l;
}

/// The left of a drop-down's chevron in [a, b].
float chevronLeft(const Look& look, ImVec2 b) { return b.x - contentInset(look) - dp(iconSize(look)); }

/// Draws a drop-down's chevron at the right of [a, b]: neutralStrokeAccessible (v9's expandIcon), disabled
/// neutralForegroundDisabled.
void drawChevron(ImDrawList* dl, const Look& look, ImVec2 a, ImVec2 b, bool disabled) {
    const float icon = dp(iconSize(look));
    draw::drawIcon(dl, "chevron_down", {chevronLeft(look, b) + icon * 0.5f, (a.y + b.y) * 0.5f}, iconSize(look),
                   disabled ? look.colors.neutralForegroundDisabled : look.colors.neutralStrokeAccessible);
}

/// A drop-down's box state: open or focused shows the Pressed strokes and the underline.
BoxState dropdownState(const ItemState& item, bool open, bool error) {
    return {.focused = !item.disabled && (open || ImGui::IsItemFocused()),
            .hovered = item.hovered,
            .pressed = item.pressed,
            .disabled = item.disabled,
            .error = error};
}

} // namespace

ImVec2 dropdownSize(const Look& look, const DropdownOptions& o) { return dropdownLayout(look, o).size; }

bool dropdown(const Look& look, const char* id, const std::vector<std::string>& items, int* current,
              const DropdownOptions& o, const std::vector<std::string>& icons) {
    const DropdownLayout l = dropdownLayout(look, o);
    ImGui::PushID(id);
    ImGui::BeginGroup();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 a{p.x + l.box.labelW, p.y + l.headerH}, b{a.x + l.w, a.y + l.boxH};
    ImGui::SetCursorScreenPos(a);
    const bool clicked = invisibleButton("##field", {l.w, l.boxH});
    const ItemState item = itemState();
    if (clicked) ImGui::OpenPopup("##menu");
    const bool open = ImGui::IsPopupOpen("##menu");
    const BoxState box = dropdownState(item, open, o.error);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    drawInputBox(dl, look, a, b, box);
    const float icon = dp(iconSize(look));
    const float cy = (a.y + b.y) * 0.5f;
    const Colors& c = look.colors;
    float textX = a.x + paddingX(look);
    if (showsIcon(o.leadingIcon)) {
        const float x = a.x + contentInset(look);
        draw::drawIcon(dl, o.leadingIcon, {x + icon * 0.5f, cy}, iconSize(look),
                       item.disabled ? c.neutralForegroundDisabled : c.neutralForeground3);
        textX = x + icon + contentGap(look);
    }
    const bool has = *current >= 0 && *current < static_cast<int>(items.size());
    if (has) {
        const float textRight = chevronLeft(look, b) - dp(2);
        dl->PushClipRect({textX, a.y}, {std::max(textX, textRight), b.y}, true);
        draw::drawText(dl, bodyStyle, {textX, draw::textTop(bodyStyle, cy)},
                       item.disabled ? c.neutralForegroundDisabled : c.neutralForeground1,
                       items[static_cast<std::size_t>(*current)]);
        dl->PopClipRect();
    }
    drawChevron(dl, look, a, b, item.disabled);
    drawInputState(dl, look, a, b, box);
    drawFieldLabel(dl, look, p, l.box, o.label, o.field, item.disabled);
    drawDescription(dl, look, {a.x, b.y}, l.w, o.supporting, o.error, item.disabled);

    bool changed = false;
    const float rowH = flyoutRowHeight(look);
    const float pad = dp(listboxPadding), rowGap = dp(listboxRowGap);
    const float maxH = rowH * 8 + rowGap * 7 + 2.0f * pad;
    if (beginFlyout(look, "##menu", a, b, l.w, dp(flyoutGap), {pad, pad}, maxH)) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, rowGap});
        // The listbox takes its rows' width, at least the control's less its padding; a row fills the widest, never
        // the current width.
        layout::pushBox(layout::shrinkToFitBox(std::max(0.0f, l.w - 2.0f * pad), draw::hugeExtent));
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            ImGui::PushID(i);
            const auto idx = static_cast<std::size_t>(i);
            const std::string_view ic = idx < icons.size() ? std::string_view{icons[idx]} : std::string_view{};
            if (listboxRow(look, "##it", items[idx], ic, i == *current) && i != *current) {
                *current = i;
                changed = true;
            }
            if (i == *current && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
            ImGui::PopID();
        }
        layout::popBox();
        ImGui::PopStyleVar();
        endFlyout();
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(l.size);
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

// ---- Color field

namespace {

struct ColorFieldLayout {
    FieldBox box;
    float w = 0, headerH = 0, boxH = 0, swatch = 0; ///< `w`: the box's
    ImVec2 size;
};

/// The layout of a color field whose color's toHex() is `hex`.
ColorFieldLayout colorFieldLayout(const Look& look, std::string_view hex, std::string_view label, float width,
                                  const FieldOptions& field) {
    ColorFieldLayout l;
    l.boxH = controlHeight(look);
    l.swatch = std::max(1.0f, l.boxH - 2.0f * dp(swatchInset));
    const float px = paddingX(look), g = gap(look);
    const float box = px + l.swatch + g + draw::measure(bodyStyle, hex).x + g + dp(iconSize(look)) + contentInset(look);
    // Above the box, the label (and its asterisk) widens a field with a short value; in the column, it doesn't.
    float header = 0;
    if (!label.empty() && field.labelPosition != LabelPosition::Side) {
        header = draw::measure(bodyStyle, label).x;
        if (field.required) header += dp(requiredGapDp) + draw::measure(bodyStyle, "*").x;
    }
    l.box = fieldBox(look, fieldWidth(width, std::max(box, header), field), label, field);
    l.w = l.box.controlW;
    l.headerH = l.box.headerH;
    l.size = {l.box.w, l.headerH + l.boxH};
    return l;
}

} // namespace

ImVec2 colorFieldSize(const Look& look, Color c, std::string_view label, float width, const FieldOptions& field) {
    return colorFieldLayout(look, toHex(c), label, width, field).size;
}

bool colorField(const Look& look, const char* id, Color* c, std::string_view label, bool alpha, float width,
                const FieldOptions& field) {
    std::string hex = toHex(*c);
    const ColorFieldLayout l = colorFieldLayout(look, hex, label, width, field);
    ImGui::PushID(id);
    ImGui::BeginGroup();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 a{p.x + l.box.labelW, p.y + l.headerH}, b{a.x + l.w, a.y + l.boxH};
    ImGui::SetCursorScreenPos(a);
    const bool clicked = invisibleButton("##swatch", {l.w, l.boxH});
    const ItemState item = itemState();
    if (clicked) ImGui::OpenPopup("##picker");
    const bool open = ImGui::IsPopupOpen("##picker");
    const BoxState box = dropdownState(item, open, false);
    const Colors& fc = look.colors;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    drawInputBox(dl, look, a, b, box);
    const float px = paddingX(look), g = gap(look);
    // The swatch and the hex value stop short of the chevron, as the dropdown's text does: a field narrower than its
    // content (an explicit width, a narrow column, a side label's column) shrinks the swatch, then cuts the hex. At
    // its own width the layout leaves the hex a gap before the chevron; taking at most half of it keeps the value whole.
    const float right = chevronLeft(look, b) - std::min(dp(2), g * 0.5f);
    const float swatch = std::min(l.swatch, right - (a.x + px));
    const float cy = (a.y + b.y) * 0.5f;
    if (swatch >= 1.0f) {
        const ImVec2 sa{a.x + px, a.y + (l.boxH - swatch) * 0.5f}, sb{sa.x + swatch, sa.y + swatch};
        const float sr = std::min(controlRadius(look) * 0.5f, swatch * 0.5f);
        draw::fillRoundRect(dl, sa, sb, sr, c->withAlpha(1.0f));
        draw::strokeRoundRect(dl, sa, sb, sr, item.disabled ? fc.neutralStrokeDisabled : fc.neutralStrokeAccessible,
                              std::max(1.0f, strokeWidth(look)));
        const float textX = sb.x + g;
        if (const float room = right - textX; room > 0.0f)
            draw::drawTextFit(dl, bodyStyle, {textX, draw::textTop(bodyStyle, cy)}, room,
                              item.disabled ? fc.neutralForegroundDisabled : fc.neutralForeground1, hex);
    }
    drawChevron(dl, look, a, b, item.disabled);
    drawInputState(dl, look, a, b, box);
    drawFieldLabel(dl, look, p, l.box, label, field, item.disabled);

    bool changed = false;
    // The picker and the padding on each side: the width assumed before the first open.
    const float pad = dp(pickerPadding), pw = dp(pickerWidth);
    if (beginFlyout(look, "##picker", a, b, pw + 2.0f * pad, dp(flyoutGap), {pad, pad}, draw::hugeExtent)) {
        changed = widgets::colorPickerBody(c, hex, alpha, pw, [&look](std::string& value, const TextFieldOptions& o) {
            TextFieldOptions fluentOptions = o;
            fluentOptions.leadingIcon = "number_symbol"; // Fluent's for Material's "tag"
            return textField(look, "##hex", value, fluentOptions);
        });
        endFlyout();
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(l.size);
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

} // namespace imlui::fluent
