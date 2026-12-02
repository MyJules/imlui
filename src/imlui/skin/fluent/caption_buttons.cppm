// Fluent caption buttons: a TitleBar's minimize, maximize / restore and close buttons as Windows 11 draws them in its
// own title bars (and WinUI's TitleBar): 46dp wide, the bar's full height, no corner radius; transparent at rest,
// subtleBackgroundHover / subtleBackgroundPressed under the pointer; the close button turns Windows' red (#C42B1C,
// 90% of it pressed) with a white glyph. The glyphs are Windows 11's caption glyphs (Segoe Fluent Icons' Chrome*),
// drawn as lines: 10dp, a 1dp stroke on whole pixels (a line, a square with 1dp corners, two overlapped squares, an X),
// in neutralForeground1, neutralForegroundDisabled while the window is inactive (full again under the pointer). Fluent
// UI System Icons (the bundled subset) has no maximize or restore square, so they are drawn for all four.
export module imlui.skin.fluent.caption_buttons;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.base;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.fluent_colors;

export namespace imlui::fluent {

/// A 32dp bar (Windows 11's caption height), 16dp of padding, 46dp x bar-high buttons at the right end, no gaps.
[[nodiscard]] Skin::TitleBarChrome titleBarChrome(const Look& look);
/// A caption button `size` big at the cursor (Skin::captionButton's parameters); returns whether it was clicked.
bool captionButton(const Look& look, const char* id, CaptionButton kind, ImVec2 size, bool active);

/// Windows 11's caption button width and glyph size, dp.
inline constexpr float captionButtonWidth = 46.0f;
inline constexpr float captionGlyph = 10.0f;
/// The close button's hover fill (Windows' caption close red, #C42B1C).
inline constexpr Color captionCloseRed{196.0f / 255.0f, 43.0f / 255.0f, 28.0f / 255.0f, 1.0f};

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

/// A 1px-aligned filled rect from (x0, y0) to (x1, y1).
void bar(ImDrawList* dl, float x0, float y0, float x1, float y1, ImU32 col) {
    dl->AddRectFilled({x0, y0}, {x1, y1}, col);
}

/// The glyph of `kind` in the square `g` (side) at top-left `o` (whole pixels), stroke `t` pixels.
void drawGlyph(ImDrawList* dl, CaptionButton kind, ImVec2 o, float g, float t, ImU32 col) {
    switch (kind) {
    case CaptionButton::Minimize: {
        const float y = std::round(o.y + (g - t) * 0.5f);
        bar(dl, o.x, y, o.x + g, y + t, col);
        break;
    }
    case CaptionButton::Maximize:
        // A square outline: ImGui's AddRect strokes inside the rect, on the whole pixels [o, o + t) along each side.
        // Its rounding is the outer radius.
        dl->AddRect(o, {o.x + g, o.y + g}, col, 1.5f * t, t);
        break;
    case CaptionButton::Restore: {
        // The front square at the bottom-left, the back one's top and right edges showing above and to its right.
        const float back = std::round(g * 0.2f), side = g - back;
        dl->AddRect({o.x, o.y + back}, {o.x + side, o.y + g}, col, 1.5f * t, t);
        bar(dl, o.x + back, o.y, o.x + g - t, o.y + t, col);           // the back square's top
        bar(dl, o.x + g - t, o.y, o.x + g, o.y + side, col);           // its right side
        bar(dl, o.x + back, o.y, o.x + back + t, o.y + back, col);     // its left side, down to the front square
        bar(dl, o.x + side, o.y + side - t, o.x + g, o.y + side, col); // its bottom, out from the front square
        break;
    }
    case CaptionButton::Close: {
        // Anti-aliased diagonals between the centers of the square's corner pixels (AddLine's points are the
        // stroke's center line), with anti-aliased ends: a hard end through a pixel center covers that pixel or not
        // by the rasterizer's fill rule, so the left ends would show and the right ones not.
        const float a = t * 0.5f, b = g - t * 0.5f;
        dl->AddLine({o.x + a, o.y + a}, {o.x + b, o.y + b}, col, t, ImDrawFlags_AALineEnds);
        dl->AddLine({o.x + b, o.y + a}, {o.x + a, o.y + b}, col, t, ImDrawFlags_AALineEnds);
        break;
    }
    }
}

} // namespace

Skin::TitleBarChrome titleBarChrome(const Look& /*look*/) {
    return {.height = dp(32),
            .padding = dp(16),
            .button = {dp(captionButtonWidth), 0.0f},
            .buttonGap = 0,
            .buttonInset = 0};
}

bool captionButton(const Look& look, const char* id, CaptionButton kind, ImVec2 size, bool active) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = invisibleButton(id, size);
    const ItemState item = itemState();
    const State state = stateOf(item);
    const Colors& c = look.colors;
    const bool close = kind == CaptionButton::Close;
    const Color clear{0, 0, 0, 0};
    const Color glyphRest = active ? c.neutralForeground1 : c.neutralForegroundDisabled;
    const auto colorsOf = [&](State s) -> ControlColors {
        switch (s) {
        case State::Rest: return {clear, clear, clear, glyphRest};
        case State::Hover:
            return close ? ControlColors{captionCloseRed, clear, clear, c.neutralForegroundOnBrand}
                         : ControlColors{c.subtleBackgroundHover, clear, clear, c.neutralForeground1};
        case State::Pressed:
            return close ? ControlColors{captionCloseRed.withAlpha(0.9f), clear, clear, c.neutralForegroundOnBrand}
                         : ControlColors{c.subtleBackgroundPressed, clear, clear, c.neutralForeground1};
        case State::Disabled: return {clear, clear, clear, c.neutralForegroundDisabled};
        }
        return {clear, clear, clear, glyphRest};
    };
    const ControlColors col = fadedColors(item.id, state, colorsOf);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{p.x + size.x, p.y + size.y};
    // On whole pixels: ImGui anti-aliases a filled rect's fractional edges (a fractional dp scale).
    if (col.fill.a > 0.0f)
        dl->AddRectFilled({std::round(p.x), std::round(p.y)}, {std::round(q.x), std::round(q.y)}, col.fill.u32());
    const float g = std::round(dp(captionGlyph));
    const float t = std::max(1.0f, std::round(dp(1)));
    const ImVec2 o{std::round(p.x + (size.x - g) * 0.5f), std::round(p.y + (size.y - g) * 0.5f)};
    drawGlyph(dl, kind, o, g, t, col.text.u32());
    if (item.focused) drawFocusRect(dl, p, q, 0.0f, look);
    return clicked;
}

} // namespace imlui::fluent
