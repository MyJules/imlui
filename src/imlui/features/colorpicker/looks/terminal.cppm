// The terminal's color field look (imlui_feature_look(colorpicker terminal)): linked into a program that has both the
// color picker and the terminal skin, or a skin built on it (BASE terminal). A field as every other, with a swatch of
// four cells before the hex value. It opens a block with a track for the hue, the saturation and the value (and the
// opacity with `alpha`), each cell of one in the color it stands for, moved with the keys of a slider, and the shared
// hex box under them: a square of colors to point into (the other skins' picker) needs a mouse and more cells.
export module imlui.features.colorpicker.looks.terminal;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.colorpicker.look;
import imlui.features.linked;
import imlui.runtime.owned_windows;
import imlui.skin;
import imlui.skin.terminal.tui;
import imlui.widgets.anchored_popup;
import imlui.widgets.calendar_view;
import imlui.widgets.color_field;
import imlui.widgets.common;
import imlui.widgets.slider;
import imlui.widgets.surface;

export namespace imlui::colorpicker {

/// A color field in character cells (see above).
class TerminalColorFieldLook : public ColorFieldLook {
public:
    bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                    const FieldOptions& field) const override;
    [[nodiscard]] ImVec2 colorFieldSize(Color c, std::string_view label, float width,
                                        const FieldOptions& field) const override;
};

} // namespace imlui::colorpicker

export namespace imlui::colorpicker::looks::terminal {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "colorpicker", .skin = "terminal", .make = &make};

} // namespace imlui::colorpicker::looks::terminal

module :private;

namespace imlui::colorpicker {

namespace {

/// The popup's content, in columns: "H ", the track, " 360".
constexpr int tuiPickerCols = 34;

/// Hue 0..360, saturation, value and opacity 0..100: whole numbers, as they are shown.
using TuiHsva = std::array<double, 4>;

Color tuiColorOf(const TuiHsva& v) {
    Color c;
    ImGui::ColorConvertHSVtoRGB(static_cast<float>(v[0] / 360.0), static_cast<float>(v[1] / 100.0),
                                static_cast<float>(v[2] / 100.0), c.r, c.g, c.b);
    c.a = static_cast<float>(v[3] / 100.0);
    return c;
}

/// The color being picked as the tracks have it. A color alone doesn't tell: a gray has no hue, and black no
/// saturation, which would jump to 0 when another track passes there. One popup at a time is open.
struct TuiPicked {
    ImGuiID id = 0;
    Color color;
    TuiHsva hsva{};
};
TuiPicked tuiPicked;

TuiHsva tuiHsvaOf(ImGuiID id, Color c) {
    if (tuiPicked.id == id && tuiPicked.color == c) return tuiPicked.hsva;
    float h = 0, s = 0, v = 0;
    ImGui::ColorConvertRGBtoHSV(c.r, c.g, c.b, h, s, v);
    const auto whole = [](float x) { return static_cast<double>(std::round(x)); };
    tuiPicked = {
        .id = id, .color = c, .hsva = {whole(h * 360.0f), whole(s * 100.0f), whole(v * 100.0f), whole(c.a * 100.0f)}};
    return tuiPicked.hsva;
}

/// Black or white, whichever reads on `c`.
Color tuiReadableOn(Color c) {
    const float light = 0.299f * c.r + 0.587f * c.g + 0.114f * c.b;
    return light > 0.55f ? Color{0, 0, 0, 1} : Color{1, 1, 1, 1};
}

/// The track of channel `channel` at the cursor; whether it moved.
bool tuiChannel(std::size_t channel, TuiHsva& v) {
    constexpr std::array<std::string_view, 4> names{"H", "S", "V", "A"};
    const ImVec2 a = tui::snap(ImGui::GetCursorScreenPos());
    ImGui::PushID(static_cast<int>(channel));
    widgets::navButton("##track", {tui::cols(tuiPickerCols), tui::cellH});
    if (channel == 0 && ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
    tui::State st = tui::itemState();
    const std::optional<float> pointerX = widgets::sliderPointerX(st.pressed);
    const widgets::SliderRange range = widgets::sliderRange(0.0, channel == 0 ? 360.0 : 100.0, 1.0);
    const bool keyed = widgets::sliderKeys(&v[channel], range);
    const int cells = tuiPickerCols - 6;
    const float track = a.x + tui::cols(2);
    const bool changed = (pointerX && widgets::sliderDragTo(&v[channel], range, *pointerX, track + tui::cellW * 0.5f,
                                                            track + tui::cols(cells) - tui::cellW * 0.5f)) ||
                         keyed;
    ImGui::PopID();

    // Held, it is being dragged: as hovered, and not reversed.
    st.hovered = st.hovered || st.pressed;
    st.pressed = false;
    const tui::Ink ink = tui::inkIn(st, tui::plainInk());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, {a.x + tui::cols(tuiPickerCols), a.y + tui::cellH}, ink.bg);
    tui::put(dl, a.x, a.y, ink.fg, names[channel], st.focused ? tui::bold : tui::plain);
    const std::string number = std::format("{:3}", static_cast<int>(std::lround(v[channel])));
    tui::put(dl, a.x + tui::cols(tuiPickerCols - 3), a.y, ink.fg, number);

    const Color under = ink.bg.a > 0.0f ? ink.bg : widgets::surfaceColor();
    const int thumb =
        static_cast<int>(std::lround(widgets::sliderFraction(v[channel], range) * static_cast<float>(cells - 1)));
    for (int i = 0; i < cells; ++i) {
        TuiHsva at = v;
        at[channel] = range.vmax * static_cast<double>(i) / static_cast<double>(cells - 1);
        if (channel == 0) at[1] = at[2] = 100.0; // the hues, whatever the color is now
        if (channel != 3) at[3] = 100.0;
        const Color shown = tuiColorOf(at);
        const Color c = mix(under, shown.withAlpha(1.0f), shown.a);
        const float x = track + tui::cols(i);
        tui::fill(dl, {x, a.y}, {x + tui::cellW, a.y + tui::cellH}, c);
        if (i == thumb) tui::put(dl, x, a.y, tuiReadableOn(c), "●");
    }
    return changed;
}

} // namespace

ImVec2 TerminalColorFieldLook::colorFieldSize(Color, std::string_view label, float width, const FieldOptions&) const {
    const tui::Field f = tui::fieldOf(width, tui::cols(30), label, {});
    return {f.w, f.h};
}

bool TerminalColorFieldLook::colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                                        const FieldOptions& field) const {
    const tui::Field f = tui::fieldOf(width, tui::cols(30), label, {});
    const ImVec2 p = ImGui::GetCursorScreenPos(), at = tui::snap(p);
    const ImVec2 a{at.x, at.y + f.labelH}, b{a.x + f.w, a.y + f.boxH};
    ImGui::PushID(id);
    ImGui::BeginGroup();
    ImGui::SetCursorScreenPos(a);
    if (widgets::navButton("##field", {f.w, f.boxH})) ImGui::OpenPopup("##picker");
    const tui::State st = tui::itemState();
    const bool shown = ImGui::IsPopupOpen("##picker");
    const tui::FieldFocus focus = shown        ? tui::FieldFocus::Editing
                                  : st.focused ? tui::FieldFocus::Focused
                                               : tui::FieldFocus::None;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const tui::Ink ink = tui::drawFieldBox(dl, a, b, focus, st.hovered, false, st.disabled);
    const float swatch = a.x + tui::cellW, text = swatch + tui::cols(5);
    tui::fill(dl, {swatch, a.y}, {std::min(swatch + tui::cols(4), b.x), b.y},
              st.disabled ? tui::dim() : c->withAlpha(1.0f));
    tui::putFit(dl, text, a.y, b.x - tui::cols(3) - text, ink.fg, toHex(*c));
    tui::put(dl, b.x - tui::cols(2), a.y, ink.quiet, shown ? "▴" : "▾");
    tui::drawFieldTexts(dl, at, f, label, field.required, {}, focus, false, st.disabled);

    bool changed = false;
    const float popupW = tui::cols(tuiPickerCols + 2); // a column free at each side
    const auto [from, to] = widgets::popupAnchor(a, b, popupW, 0.0f);
    const widgets::AnchoredPopup popup =
        widgets::placeAnchoredPopup("##picker", from, to, popupW, 0.0f, widgets::noPopupShadow);
    tui::pushMenuStyle();
    const bool open = ImGui::BeginPopup("##picker", ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the picker's window, the element's
    tui::popMenuStyle();
    widgets::trackAnchoredPopup(popup, open);
    if (open) {
        tui::beginMenuRows(popupW);
        const ImVec2 q = ImGui::GetCursorScreenPos();
        const std::size_t channels = alpha ? 4 : 3;
        const ImGuiID picker = ImGui::GetID("##pick");
        TuiHsva v = tuiHsvaOf(picker, *c);
        for (std::size_t i = 0; i < channels; ++i) {
            ImGui::SetCursorScreenPos({q.x + tui::cellW, q.y + tui::cellH * static_cast<float>(i)});
            changed = tuiChannel(i, v) || changed;
        }
        if (changed) {
            *c = tuiColorOf(v);
            if (!alpha) c->a = 1.0f;
            tuiPicked = {.id = picker, .color = *c, .hsva = v};
        }
        ImGui::SetCursorScreenPos({q.x + tui::cellW, q.y + tui::cellH * static_cast<float>(channels)});
        std::string hex = toHex(*c);
        changed = widgets::colorHexBox(
                      c, hex, alpha, tui::cols(tuiPickerCols),
                      [](std::string& value, const TextFieldOptions& h) {
                          TextFieldOptions plain = h;
                          plain.leadingIcon = {};
                          return skin().textField("##hex", value, plain);
                      },
                      changed) ||
                  changed;
        ImGui::SetCursorScreenPos(q);
        ImGui::Dummy({popupW, tui::cellH * static_cast<float>(channels + 2)}); // the box and its label
        tui::endMenuRows();
        ImGui::EndPopup();
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({f.w, f.h});
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

} // namespace imlui::colorpicker

namespace imlui::colorpicker::looks::terminal {

std::unique_ptr<FeatureLook> make() { return std::make_unique<TerminalColorFieldLook>(); }

} // namespace imlui::colorpicker::looks::terminal
