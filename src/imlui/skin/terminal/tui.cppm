// What the terminal skin's controls share (namespace tui), for what else draws in its style: its feature looks
// (src/imlui/features/*/looks/terminal.cppm) and an app's own. Sizes in whole cells, characters as marks and borders,
// and the one place that decides how a focused, hovered, pressed and disabled control looks (inkIn()).
export module imlui.skin.terminal.tui;

import std;
import imgui;
import imlui;
import imlui.runtime.layout_box;

export namespace imlui::tui {

/// A cell (docs/terminal.md, "Cells": at scale 1, zoom 1).
inline constexpr float cellW = 8.0f, cellH = 16.0f;
inline constexpr Color none{0.0f, 0.0f, 0.0f, 0.0f};
/// The text styles of plain and bold text: every style is one size, its weight is what is left of it.
inline constexpr TextStyle plain = TextStyle::BodyMedium, bold = TextStyle::TitleSmall;

// ---------------------------------------------------------------- cells

/// `n` columns in pixels.
[[nodiscard]] constexpr float cols(int n) { return static_cast<float>(n) * cellW; }
/// The whole columns in `w`.
[[nodiscard]] int count(float w);
/// `w` cut to whole columns, at least one.
[[nodiscard]] float fit(float w);
/// `h` rounded up to whole rows, at least one.
[[nodiscard]] float rows(float h);
/// The cell corner nearest to `p`.
[[nodiscard]] ImVec2 snap(ImVec2 p);
/// A text's width, whole columns whatever the font (the cell font's is exact already).
[[nodiscard]] float textWidth(std::string_view s, TextStyle style = plain);
/// `s`, or the end of it that is at most `w` wide, after an ellipsis.
[[nodiscard]] std::string fitEnd(std::string_view s, float w);
/// A width as an element asks for it (layout::itemWidth()), in whole columns.
[[nodiscard]] float itemWidth(float requested, float natural);
/// Where something `w` wide starts, centered in `room`, on a column.
[[nodiscard]] float center(float room, float w);

// ---------------------------------------------------------------- characters

[[nodiscard]] std::string repeat(std::string_view ch, int n);
void fill(ImDrawList* dl, ImVec2 a, ImVec2 b, Color c);
void put(ImDrawList* dl, float x, float y, Color c, std::string_view s, TextStyle style = plain);
/// `s` cut to `room` with an ellipsis.
void putFit(ImDrawList* dl, float x, float y, float room, Color c, std::string_view s, TextStyle style = plain);
/// An icon in the one cell at (x, y).
void putIcon(ImDrawList* dl, float x, float y, Color c, std::string_view icon);
/// A box-drawing border on the outer cells of [a, b], with `title` in its top line.
void border(ImDrawList* dl, ImVec2 a, ImVec2 b, Color c, std::string_view title = {}, Color titleColor = {});

// ---------------------------------------------------------------- states

struct State {
    bool hovered = false, pressed = false, disabled = false, focused = false;
};
/// The last item's.
[[nodiscard]] State itemState();

/// What a control is drawn in: its cells' background (none: what is under it), its text, its marks and what is quiet
/// in it (a track, a second line).
struct Ink {
    Color bg, fg, mark, quiet;
};
/// What is disabled.
[[nodiscard]] Color dim();
/// `rest` in state `st`: the one place that decides what focus, hover, a press and disabled look like.
[[nodiscard]] Ink inkIn(const State& st, Ink rest);
[[nodiscard]] Ink plainInk();
/// The picked one of several (a chip, a segment, a day).
[[nodiscard]] Ink pickedInk();
[[nodiscard]] Ink buttonInk(ButtonVariant variant);

// ---------------------------------------------------------------- rows

/// "[x] Label": a mark of `markCols` columns, a space and the label.
[[nodiscard]] ImVec2 markSize(const char* label, int markCols);

/// A row of a list, a menu or a navigation: "▌★ Label      trailing", and a second line under the label. The label
/// and the second line in parts (ListItemOptions::headlineSpans) where given.
struct Row {
    std::string_view icon{}, label{}, supporting{}, trailing{}, trailingIcon{};
    const StyledLine* labelSpans = nullptr;
    const StyledLine* supportingSpans = nullptr;
    const State* trailingState = nullptr; ///< the trailing icon is a button of its own, `trailingCols` wide
    bool iconSlot = false, selected = false, bold = false;
};
/// A row's trailing icon as a button: the icon and a column on each side.
inline constexpr int trailingCols = 3;
void drawRow(ImDrawList* dl, ImVec2 a, ImVec2 size, const State& st, const Row& r);

// ---------------------------------------------------------------- fields

/// A field: its label's row, its box (one row, more when multiline) on a fill, the supporting text's row.
struct Field {
    float w = 0, labelH = 0, boxH = 0, h = 0;
};
[[nodiscard]] Field fieldOf(float width, float natural, std::string_view label, std::string_view supporting,
                            float boxH = cellH);
[[nodiscard]] Field textFieldOf(const TextFieldOptions& o);

/// What the keyboard does in a field: nothing, its box is the focused control, or it is being edited (or open).
enum class FieldFocus { None, Focused, Editing };

/// The box's fill and its left edge ("▌"), accented while it is edited.
Ink drawFieldBox(ImDrawList* dl, ImVec2 a, ImVec2 b, FieldFocus focus, bool hovered, bool error, bool disabled);
/// The label above the box and the supporting text under it.
void drawFieldTexts(ImDrawList* dl, ImVec2 p, const Field& f, std::string_view label, bool required,
                    std::string_view supporting, FieldFocus focus, bool error, bool disabled);

/// ImGui's input style for a field: the cells' own background, the text in `ink`.
class InputStyle {
public:
    explicit InputStyle(const Ink& ink);
    ~InputStyle();
    InputStyle(const InputStyle&) = delete;
    InputStyle& operator=(const InputStyle&) = delete;
};
/// A one-line input's width in `room`: ImGui scrolls a longer text by a quarter of it, whole columns when it is a
/// multiple of four of them.
[[nodiscard]] float inputWidth(float room);

// ---------------------------------------------------------------- overlays

/// Puts the window just begun on whole cells (the core centers it on the pixel), before anything is drawn in it.
/// Returns its rect, on cells.
std::pair<ImVec2, ImVec2> snapWindow();

/// The style of a menu's popup: a block of rows, no padding.
void pushMenuStyle();
void popMenuStyle();
/// Inside a menu that opened: its rows touch, in the core's menu box.
void beginMenuRows(float minWidth);
void endMenuRows();

} // namespace imlui::tui

module :private;

namespace imlui::tui {

int count(float w) { return std::max(0, static_cast<int>(std::floor(w / cellW + 0.01f))); }
float fit(float w) { return cols(std::max(1, count(w))); }
float rows(float h) { return std::max(1.0f, std::ceil(h / cellH - 0.01f)) * cellH; }
ImVec2 snap(ImVec2 p) { return {std::floor(p.x / cellW + 0.5f) * cellW, std::floor(p.y / cellH + 0.5f) * cellH}; }
float textWidth(std::string_view s, TextStyle style) {
    return s.empty() ? 0.0f : std::ceil(draw::measure(style, s).x / cellW - 0.01f) * cellW;
}
std::string fitEnd(std::string_view s, float w) {
    if (textWidth(s) <= w) return std::string{s};
    while (!s.empty() && textWidth(s) > w - cellW) {
        std::size_t next = 1; // a whole character goes
        while (next < s.size() && (static_cast<unsigned char>(s[next]) & 0xC0) == 0x80)
            ++next;
        s.remove_prefix(next);
    }
    return "…" + std::string{s};
}
float itemWidth(float requested, float natural) { return fit(layout::itemWidth(requested, natural)); }
float center(float room, float w) { return cols(count(std::max(0.0f, room - w)) / 2); }

std::string repeat(std::string_view ch, int n) {
    std::string s;
    s.reserve(ch.size() * static_cast<std::size_t>(std::max(0, n)));
    for (int i = 0; i < n; ++i)
        s += ch;
    return s;
}

void fill(ImDrawList* dl, ImVec2 a, ImVec2 b, Color c) {
    if (c.a > 0.0f && b.x > a.x && b.y > a.y) dl->AddRectFilled(a, b, c.u32());
}
void put(ImDrawList* dl, float x, float y, Color c, std::string_view s, TextStyle style) {
    if (!s.empty()) draw::drawText(dl, style, {x, y}, c, s);
}
void putFit(ImDrawList* dl, float x, float y, float room, Color c, std::string_view s, TextStyle style) {
    if (room > 0.0f && !s.empty()) draw::drawTextFit(dl, style, {x, y}, room, c, s);
}
void putIcon(ImDrawList* dl, float x, float y, Color c, std::string_view icon) {
    draw::drawIcon(dl, icon, {x + cellW * 0.5f, y + cellH * 0.5f}, cellH, c);
}

void border(ImDrawList* dl, ImVec2 a, ImVec2 b, Color c, std::string_view title, Color titleColor) {
    const int cols = count(b.x - a.x), rows = static_cast<int>(std::lround((b.y - a.y) / cellH));
    if (cols < 2 || rows < 2) return;
    const std::string line = repeat("─", cols - 2);
    put(dl, a.x, a.y, c, "┌" + line + "┐");
    put(dl, a.x, b.y - cellH, c, "└" + line + "┘");
    for (int row = 1; row < rows - 1; ++row) {
        const float y = a.y + static_cast<float>(row) * cellH;
        put(dl, a.x, y, c, "│");
        put(dl, b.x - cellW, y, c, "│");
    }
    if (title.empty() || cols < 8) return;
    const std::string shown = std::format(" {} ", draw::fitText(bold, title, tui::cols(cols - 6)));
    // A space draws nothing: the fill takes the line's characters under the title.
    const float x = a.x + tui::cols(2);
    fill(dl, {x, a.y}, {x + textWidth(shown, bold), a.y + cellH}, widgets::surfaceColor());
    put(dl, x, a.y, titleColor, shown, bold);
}

State itemState() {
    return {ImGui::IsItemHovered(), ImGui::IsItemActive(), widgets::itemDisabled(), widgets::focusVisible()};
}

Color dim() {
    if (const auto& contrast = theme().contrast) return contrast->disabledText;
    return mix(widgets::surfaceColor(), widgets::scheme().onSurface, 0.38f);
}
Ink inkIn(const State& st, Ink rest) {
    const Scheme& s = widgets::scheme();
    if (st.disabled) {
        const Color dim = tui::dim();
        return {rest.bg.a > 0.0f ? mix(widgets::surfaceColor(), rest.bg, 0.5f) : none, dim, dim, dim};
    }
    if (st.pressed) return {s.onSurface, s.surface, s.surface, s.outline};
    if (st.focused) return {s.primary, s.onPrimary, s.onPrimary, mix(s.primary, s.onPrimary, 0.65f)};
    if (st.hovered) rest.bg = rest.bg.a > 0.0f ? overlay(rest.bg, s.onSurface, 0.16f) : s.surfaceContainerHighest;
    return rest;
}
Ink plainInk() {
    const Scheme& s = widgets::scheme();
    return {none, s.onSurface, s.primary, s.onSurfaceVariant};
}
Ink pickedInk() {
    const Scheme& s = widgets::scheme();
    return {s.primaryContainer, s.onPrimaryContainer, s.onPrimaryContainer, s.onSurfaceVariant};
}

Ink buttonInk(ButtonVariant variant) {
    const Scheme& s = widgets::scheme();
    switch (variant) {
    case ButtonVariant::Filled:
    case ButtonVariant::Fab: return pickedInk();
    case ButtonVariant::Tonal:
    case ButtonVariant::Elevated:
        return {s.secondaryContainer, s.onSecondaryContainer, s.onSecondaryContainer, s.onSurfaceVariant};
    case ButtonVariant::Outlined:
    case ButtonVariant::Text: break;
    }
    return {none, s.primary, s.primary, s.outline};
}

ImVec2 markSize(const char* label, int markCols) {
    const std::string_view text = widgets::visibleLabel(label);
    return {cols(markCols) + (text.empty() ? 0.0f : cellW + textWidth(text)), cellH};
}

void drawRow(ImDrawList* dl, ImVec2 a, ImVec2 size, const State& st, const Row& r) {
    const Scheme& s = widgets::scheme();
    Ink rest = plainInk();
    if (r.selected) rest = {s.secondaryContainer, s.onSecondaryContainer, s.primary, s.onSurfaceVariant};
    const Ink ink = inkIn(st, rest);
    const float rows = r.supporting.empty() ? cellH : 2.0f * cellH;
    fill(dl, a, {a.x + size.x, a.y + rows}, ink.bg);
    if (r.selected && !st.focused) {
        put(dl, a.x, a.y, ink.mark, "▌");
        if (!r.supporting.empty()) put(dl, a.x, a.y + cellH, ink.mark, "▌");
    }
    float x = a.x + cellW, right = a.x + size.x - cellW;
    if (showsIcon(r.icon)) putIcon(dl, x, a.y, ink.mark, r.icon);
    if (showsIcon(r.icon) || r.iconSlot) x += cols(2);
    if (showsIcon(r.trailingIcon)) {
        Color color = ink.quiet;
        if (const State* t = r.trailingState; t && (t->hovered || t->pressed || t->focused) && !t->disabled) {
            const Ink button = inkIn(*t, rest);
            const float x0 = a.x + size.x - cols(trailingCols);
            fill(dl, {x0, a.y}, {a.x + size.x, a.y + cellH}, button.bg);
            color = button.fg;
        }
        putIcon(dl, right - cellW, a.y, color, r.trailingIcon);
        right -= cols(2);
    }
    const TextStyle style = r.bold ? bold : plain;
    // Whole columns, as textWidth()'s.
    const auto lineWidth = [](std::string_view s, const StyledLine* spans, TextStyle in) {
        return spans ? std::ceil(spans->width(in) / cellW - 0.01f) * cellW : textWidth(s, in);
    };
    const float textW =
        std::max(lineWidth(r.label, r.labelSpans, style), lineWidth(r.supporting, r.supportingSpans, plain));
    const text::RowTextFit fit = text::fitRowText(right - x, textW, textWidth(r.trailing), cols(2));
    if (fit.trailing > 0.0f) {
        const std::string t = draw::fitText(plain, r.trailing, fit.trailing);
        put(dl, right - textWidth(t), a.y, ink.quiet, t);
    }
    if (fit.text > 0.0f) {
        text::drawRowLine(dl, style, {x, a.y}, fit.text, ink.fg, r.label, r.labelSpans);
        if (!r.supporting.empty())
            text::drawRowLine(dl, plain, {x, a.y + cellH}, fit.text, ink.quiet, r.supporting, r.supportingSpans);
    }
}

// ---------------------------------------------------------------- fields

Field fieldOf(float width, float natural, std::string_view label, std::string_view supporting, float boxH) {
    Field f;
    f.w = itemWidth(width, natural);
    f.labelH = label.empty() ? 0.0f : cellH;
    f.boxH = boxH;
    f.h = f.labelH + f.boxH + (supporting.empty() ? 0.0f : cellH);
    return f;
}
Field textFieldOf(const TextFieldOptions& o) {
    const float box = o.multiline ? std::max(2.0f * cellH, o.height > 0.0f ? rows(o.height) : 5.0f * cellH) : cellH;
    return fieldOf(o.width, cols(30), o.label, o.supporting, box);
}

Ink drawFieldBox(ImDrawList* dl, ImVec2 a, ImVec2 b, FieldFocus focus, bool hovered, bool error, bool disabled) {
    const Scheme& s = widgets::scheme();
    Ink ink{s.surfaceContainerHigh, s.onSurface, s.outline, s.onSurfaceVariant};
    if (hovered) ink.bg = s.surfaceContainerHighest;
    if (focus == FieldFocus::Editing)
        ink = {s.primaryContainer, s.onPrimaryContainer, s.primary,
               mix(s.primaryContainer, s.onPrimaryContainer, 0.6f)};
    if (focus == FieldFocus::Focused) ink = inkIn({.focused = true}, ink);
    if (error && focus != FieldFocus::Focused) ink.mark = s.error;
    if (disabled) ink = inkIn({.disabled = true}, ink);
    fill(dl, a, b, ink.bg);
    // Not on the focused accent: the edge would look like a piece cut from it.
    for (float y = a.y; focus != FieldFocus::Focused && y < b.y - 1.0f; y += cellH)
        put(dl, a.x, y, ink.mark, "▌");
    return ink;
}

void drawFieldTexts(ImDrawList* dl, ImVec2 p, const Field& f, std::string_view label, bool required,
                    std::string_view supporting, FieldFocus focus, bool error, bool disabled) {
    const Scheme& s = widgets::scheme();
    const bool on = focus != FieldFocus::None;
    if (!label.empty()) {
        const TextStyle style = on ? bold : plain;
        std::string shown = required ? std::format("{} *", label) : std::string{label};
        // A cut label keeps its " *" after the ellipsis; the "*" alone when not even an ellipsis fits before it.
        if (required && draw::measure(style, shown).x > f.w) {
            shown = draw::fitText(style, label, f.w - draw::measure(style, " *").x);
            shown = shown.empty() ? (draw::measure(style, "*").x <= f.w ? "*" : "") : shown + " *";
        }
        const Color c = disabled ? dim() : error ? s.error : on ? s.primary : s.onSurfaceVariant;
        putFit(dl, p.x, p.y, f.w, c, shown, style);
    }
    putFit(dl, p.x, p.y + f.labelH + f.boxH, f.w, disabled ? dim() : error ? s.error : s.onSurfaceVariant, supporting);
}

InputStyle::InputStyle(const Ink& ink) {
    const ImGuiStyle& style = ImGui::GetStyle();
    // The disabled colors are explicit, so ImGui's dimming comes off.
    const bool undim = widgets::field::scopeDisabled() && widgets::disabledDimmed() && style.DisabledAlpha > 0.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, undim ? std::min(1.0f, style.Alpha / style.DisabledAlpha) : style.Alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    for (const ImGuiCol c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_NavCursor})
        ImGui::PushStyleColor(c, none.vec4());
    ImGui::PushStyleColor(ImGuiCol_Text, ink.fg.vec4());
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ink.quiet.vec4());
    pushFont(plain);
}
InputStyle::~InputStyle() {
    ImGui::PopFont();
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(3);
}

float inputWidth(float room) { return std::max(cellW, room >= cols(12) ? cols(count(room) / 4 * 4) : room); }

// ---------------------------------------------------------------- overlays

std::pair<ImVec2, ImVec2> snapWindow() {
    ImGuiWindow& window = *ImGui::GetCurrentWindow();
    const ImVec2 at = snap(window.Pos), size = window.Size;
    // What ImGui's SetWindowPos() does (the imgui module doesn't export it).
    const ImVec2 by{at.x - window.Pos.x, at.y - window.Pos.y};
    window.Pos = at;
    for (ImVec2* p : {&window.DC.CursorPos, &window.DC.CursorStartPos, &window.DC.CursorMaxPos, &window.DC.IdealMaxPos})
        *p = {p->x + by.x, p->y + by.y};
    return {at, {at.x + fit(size.x), at.y + rows(size.y)}};
}

void pushMenuStyle() {
    ImGui::PushStyleColor(ImGuiCol_PopupBg, widgets::scheme().surfaceContainerHigh.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
}
void popMenuStyle() {
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}
void beginMenuRows(float minWidth) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    widgets::pushSurface(widgets::scheme().surfaceContainerHigh);
    widgets::pushMenuBox(fit(minWidth));
}
void endMenuRows() {
    widgets::popMenuBox();
    widgets::popSurface();
    ImGui::PopStyleVar();
}

} // namespace imlui::tui
