// Color field: swatch + hex value that opens a color picker popup, and the picker (imlui's, drawn as ImGui's was).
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
import imlui.runtime.context_key;
import imlui.runtime.touch_scroll;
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
/// Where colorPicker()'s parts lie, `width` wide: the saturation/value square at the picker's top left, then the hue
/// bar and, with `alpha`, the alpha bar, each a frame height wide, ItemInnerSpacing.x apart and as tall as the square.
/// Offsets from the picker's top left.
struct ColorPickerLayout {
    float square = 0; ///< the square's side, the bars' height: `width` less the bars and their gaps (a bar at least)
    float bar = 0;    ///< a bar's width
    float hueX = 0;   ///< where the hue bar starts
    float alphaX = 0; ///< where the alpha bar starts (with `alpha`)
};
[[nodiscard]] ColorPickerLayout colorPickerLayout(float width, bool alpha);
/// imlui's color picker, `width` wide (colorPickerLayout()), as ImGui's ColorPicker4 with a hue bar and no inputs drew
/// it: a saturation (left to right) / value (top to bottom) square in the hue's colors, the hue bar (red at the top,
/// round the hues to red again) and, with `alpha`, an alpha bar (opaque at the top), each drawn with vertex colors, the
/// frame's border round them (FrameBorderSize) and the arrows marking a bar's value. A press on a part picks there, and
/// a drag (the mouse or a finger) goes on picking, clamped to the part, until it lifts; the keyboard doesn't reach it.
/// A gray's hue and a black's saturation aren't in its RGB: the picker keeps the last ones picked while the color is
/// still the one they made. Without `alpha` the color is opaque. Returns whether `*c` changed.
bool colorPicker(const char* id, Color* c, bool alpha, float width);
/// A color field's flyout content, shared by the skins: colorPicker() `width` wide and, under it, the hex box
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

// The picker's look, ImGui's ColorPicker4's: its proportions and colors.
constexpr float cursorScale = 0.08f;         ///< the square's side to the cursor's scale (ImGui's wheel thickness)
constexpr float cursorRadius = 0.40f;        ///< the cursor's radius, a fraction of its scale
constexpr float cursorRadiusPicking = 0.55f; ///< ... while it is dragged
constexpr float cursorInset = 2.0f;          ///< px: the cursor's center stays this far inside the square
constexpr float arrowScale = 0.20f;          ///< a bar's arrows' half height, a fraction of the bar's width
constexpr float shadowOffset = 1.0f;         ///< px: the border's shadow, down and right of it
constexpr std::size_t hueSteps = 6;          ///< the hue bar's gradients, red to red: one per pair of hueStops
constexpr std::array<Color, hueSteps + 1> hueStops{
    {{1, 0, 0, 1}, {1, 1, 0, 1}, {0, 1, 0, 1}, {0, 1, 1, 1}, {0, 0, 1, 1}, {1, 0, 1, 1}, {1, 0, 0, 1}}};
constexpr Color white{1, 1, 1, 1};
constexpr Color black{0, 0, 0, 1};
constexpr Color midGray{128.0f / 255.0f, 128.0f / 255.0f, 128.0f / 255.0f, 1}; ///< the cursor's outer ring
constexpr Color checkerDark = midGray;                                         ///< the alpha bar's checkerboard
constexpr Color checkerLight{204.0f / 255.0f, 204.0f / 255.0f, 204.0f / 255.0f, 1};
constexpr int checkersAcross = 2; ///< the alpha bar's checkerboard squares across the bar

/// The hue and saturation last picked, which a gray (no hue) or black (no saturation) loses in RGB: kept while the
/// picker's color is still the one they made (ImGui's ColorEditSavedHue). One picker is dragged at a time.
struct SavedHue {
    std::uint64_t context = 0; ///< contextKey()
    ImGuiID id = 0;
    ImU32 rgb = 0; ///< the color they made, its alpha left out
    float hue = 0, saturation = 0;
};
SavedHue savedHue;

[[nodiscard]] ImU32 rgbKey(const Color& c) { return Color{c.r, c.g, c.b, 0}.u32(); }

[[nodiscard]] const SavedHue* savedHueOf(ImGuiID id, const Color& c) {
    const bool same = savedHue.context == contextKey() && savedHue.id == id && savedHue.rgb == rgbKey(c);
    return same ? &savedHue : nullptr;
}

/// `c` faded by the style's alpha (a popup fading in), packed.
[[nodiscard]] ImU32 styled(const Color& c) { return c.withAlpha(c.a * ImGui::GetStyle().Alpha).u32(); }

/// Where the pointer picks on the last item, a part of the picker held down (`active`). A finger on a part is the
/// picker's (touch::claimPress()): a drag picks in two directions on the square, along the scroll's own on the bars,
/// so the scroll view under the popup doesn't take it and scroll the page instead.
[[nodiscard]] std::optional<ImVec2> pickingPointer(bool active) {
    if (!active || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) return std::nullopt;
    touch::claimPress();
    return ImGui::GetMousePos();
}

/// `offset` along a part `length` long, 0..1 (ImGui's: the last pixel is 1).
[[nodiscard]] float pickedFraction(float offset, float length) {
    return std::clamp(offset / std::max(1.0f, length - 1.0f), 0.0f, 1.0f);
}

/// ImGui's frame border round a part (FrameBorderSize, none when 0) and its shadow.
void frameBorder(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    const float size = ImGui::GetStyle().FrameBorderSize;
    if (size <= 0.0f) return;
    dl->AddRect({a.x + shadowOffset, a.y + shadowOffset}, {b.x + shadowOffset, b.y + shadowOffset},
                ImGui::GetColorU32(ImGuiCol_BorderShadow), 0.0f, size);
    dl->AddRect(a, b, ImGui::GetColorU32(ImGuiCol_Border), 0.0f, size);
}

/// A triangle pointing at `tip` from the right (`fromRight`) or the left, `half` its half size. Wound clockwise on the
/// screen either way, as the anti-aliased fill's fringe needs.
void arrowAt(ImDrawList* dl, ImVec2 tip, ImVec2 half, bool fromRight, ImU32 col) {
    if (fromRight)
        dl->AddTriangleFilled({tip.x + half.x, tip.y - half.y}, {tip.x + half.x, tip.y + half.y}, tip, col);
    else
        dl->AddTriangleFilled({tip.x - half.x, tip.y + half.y}, {tip.x - half.x, tip.y - half.y}, tip, col);
}

/// A bar's value marked at height `y`: a white arrow outlined in black on each side, pointing in (ImGui's).
void barArrows(ImDrawList* dl, float x, float y, float barWidth) {
    const float half = std::trunc(barWidth * arrowScale);
    const ImVec2 inner{half + 1.0f, half}, outline{inner.x + 2.0f, inner.y + 1.0f};
    const float left = x - 1.0f, right = left + barWidth + 2.0f; // a pixel out on each side
    const ImU32 dark = styled(black), light = styled(white);
    arrowAt(dl, {left + inner.x + 1.0f, y}, outline, false, dark);
    arrowAt(dl, {left + inner.x, y}, inner, false, light);
    arrowAt(dl, {right - inner.x - 1.0f, y}, outline, true, dark);
    arrowAt(dl, {right - inner.x, y}, inner, true, light);
}

/// The checkerboard behind the alpha bar, squares `step` wide from its top left, whole pixels.
void checkerboard(ImDrawList* dl, ImVec2 a, ImVec2 b, float step) {
    const ImU32 dark = styled(checkerDark), light = styled(checkerLight);
    int row = 0;
    for (float y = a.y; y < b.y; y += step, ++row) {
        const float y1 = std::clamp(std::trunc(y), a.y, b.y), y2 = std::min(std::trunc(y + step), b.y);
        if (y2 <= y1) continue;
        int column = 0;
        for (float x = a.x; x < b.x; x += step, ++column) {
            const float x1 = std::clamp(std::trunc(x), a.x, b.x), x2 = std::min(std::trunc(x + step), b.x);
            if (x2 > x1) dl->AddRectFilled({x1, y1}, {x2, y2}, (row + column) % 2 != 0 ? light : dark);
        }
    }
}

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

ColorPickerLayout colorPickerLayout(float width, bool alpha) {
    const float bar = ImGui::GetFrameHeight(), gap = ImGui::GetStyle().ItemInnerSpacing.x;
    const float bars = alpha ? 2.0f : 1.0f;
    ColorPickerLayout l;
    l.bar = bar;
    l.square = std::max(bar, width - bars * (bar + gap));
    l.hueX = l.square + gap;
    l.alphaX = l.hueX + bar + gap;
    return l;
}

bool colorPicker(const char* id, Color* c, bool alpha, float width) {
    const Color before = *c;
    const ColorPickerLayout l = colorPickerLayout(width, alpha);
    ImGui::PushID(id);
    const ImGuiID key = ImGui::GetID("sv");
    const ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 0, s = 0, v = 0;
    ImGui::ColorConvertRGBtoHSV(c->r, c->g, c->b, h, s, v);
    const SavedHue* saved = savedHueOf(key, *c);
    if (saved != nullptr) {
        if (s == 0.0f || (h == 0.0f && saved->hue == 1.0f)) h = saved->hue; // a gray's hue; red picked at the bottom
        if (v == 0.0f) s = saved->saturation;                               // a black's saturation
    }

    ImGui::BeginGroup();
    bool pickedSv = false, pickedHue = false, pickedAlpha = false;
    float a = c->a;
    ImGui::InvisibleButton("sv", {l.square, l.square});
    if (const auto m = pickingPointer(ImGui::IsItemActive())) {
        s = pickedFraction(m->x - p.x, l.square);
        v = 1.0f - pickedFraction(m->y - p.y, l.square);
        if (saved != nullptr) h = saved->hue; // the hue as picked, not as the RGB rounds it
        pickedSv = true;
    }
    ImGui::SetCursorScreenPos({p.x + l.hueX, p.y});
    ImGui::InvisibleButton("hue", {l.bar, l.square});
    if (const auto m = pickingPointer(ImGui::IsItemActive())) {
        h = pickedFraction(m->y - p.y, l.square);
        pickedHue = true;
    }
    if (alpha) {
        ImGui::SetCursorScreenPos({p.x + l.alphaX, p.y});
        ImGui::InvisibleButton("alpha", {l.bar, l.square});
        if (const auto m = pickingPointer(ImGui::IsItemActive())) {
            a = 1.0f - pickedFraction(m->y - p.y, l.square);
            pickedAlpha = true;
        }
    }
    if (pickedSv || pickedHue) {
        ImGui::ColorConvertHSVtoRGB(h, s, v, c->r, c->g, c->b);
        savedHue = {.context = contextKey(), .id = key, .rgb = rgbKey(*c), .hue = h, .saturation = s};
    }
    if (pickedSv || pickedHue || pickedAlpha) c->a = alpha ? a : 1.0f;

    // The square: white to the hue left to right, then transparent to black top to bottom.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Color hue = black;
    ImGui::ColorConvertHSVtoRGB(h, 1.0f, 1.0f, hue.r, hue.g, hue.b);
    const ImU32 hueColor = styled(hue), whiteColor = styled(white), blackColor = styled(black);
    const ImU32 none = Color{0, 0, 0, 0}.u32();
    const ImVec2 q{p.x + l.square, p.y + l.square};
    dl->AddRectFilledMultiColor(p, q, whiteColor, hueColor, hueColor, whiteColor);
    dl->AddRectFilledMultiColor(p, q, none, none, blackColor, blackColor);
    frameBorder(dl, p, q);

    // The hue bar, red to red top to bottom.
    const float hx = p.x + l.hueX, step = l.square / static_cast<float>(hueSteps);
    for (std::size_t i = 0; i < hueSteps; ++i) {
        const ImU32 from = styled(hueStops[i]), to = styled(hueStops[i + 1]);
        const float y = p.y + static_cast<float>(i) * step;
        dl->AddRectFilledMultiColor({hx, y}, {hx + l.bar, y + step}, from, from, to, to);
    }
    frameBorder(dl, {hx, p.y}, {hx + l.bar, q.y});
    barArrows(dl, hx, std::floor(p.y + h * l.square + 0.5f), l.bar);

    // The cursor on the square, in the color without its alpha.
    const Color opaque = c->withAlpha(1.0f);
    const float cx =
        std::clamp(std::floor(p.x + std::clamp(s, 0.0f, 1.0f) * l.square + 0.5f), p.x + cursorInset, q.x - cursorInset);
    const float cy = std::clamp(std::floor(p.y + std::clamp(1.0f - v, 0.0f, 1.0f) * l.square + 0.5f), p.y + cursorInset,
                                q.y - cursorInset);
    const float radius = l.square * cursorScale * (pickedSv ? cursorRadiusPicking : cursorRadius);
    const int segments = dl->_CalcCircleAutoSegmentCount(radius); // the same for the rings round it
    dl->AddCircleFilled({cx, cy}, radius, styled(opaque), segments);
    dl->AddCircle({cx, cy}, radius + 1.0f, styled(midGray), segments);
    dl->AddCircle({cx, cy}, radius, whiteColor, segments);

    // The alpha bar: the color, opaque at the top, over a checkerboard.
    if (alpha) {
        const float ax = p.x + l.alphaX;
        const ImVec2 aa{ax, p.y}, ab{ax + l.bar, q.y};
        checkerboard(dl, aa, ab, l.bar / static_cast<float>(checkersAcross));
        const ImU32 top = styled(opaque), bottom = opaque.withAlpha(0.0f).u32();
        dl->AddRectFilledMultiColor(aa, ab, top, top, bottom, bottom);
        frameBorder(dl, aa, ab);
        barArrows(dl, ax, std::floor(p.y + (1.0f - std::clamp(c->a, 0.0f, 1.0f)) * l.square + 0.5f), l.bar);
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return *c != before;
}

bool colorPickerBody(Color* c, std::string& hex, bool alpha, float width, const HexField& hexField, bool focusHex) {
    const Color before = *c;
    // The popup takes its content's width: a fill in it doesn't read the popup's width.
    layout::pushBox(layout::shrinkToFitBox(width, width));
    const bool picked = colorPicker("##pick", c, alpha, width);
    if (picked) hex = toHex(*c);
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
