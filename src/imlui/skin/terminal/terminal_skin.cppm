// "terminal": the skin that measures and draws in character cells (docs/terminal.md, "Cells"). Every size is whole cells,
// and every mark (a border, a check, a track) is text: the renderer takes a fill only as the background of the cells
// whose center it covers. What is drawn is snapped to the cells, so a control the layout put between two rows (a
// container that centers it, a view scrolled by pixels) still draws as whole rows.
//
// The states read the same on every control, a terminal app being used by keyboard first: the bright accent block is
// the keyboard focus and nothing else (at rest the accent only colors text and marks), a pressed control is reversed,
// a hovered one a step lighter.
//
// What it doesn't draw itself is Material's (a split menu row, the modal drawer's and the bottom sheet's frames, the
// refresh indicator).
export module imlui.skin.terminal.terminal_skin;

import std;
import imgui;
import imlui;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.skin.material;

export namespace imlui::terminal {

class TerminalSkin final : public imlui::MaterialSkin {
public:
    [[nodiscard]] std::string_view name() const override { return "terminal"; }
    [[nodiscard]] imlui::Outset drawOutset(imlui::ControlKind kind) const override;
    void focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const override;
    void scrollFocus(ImDrawList* dl, ImVec2 a, ImVec2 b) const override;
    imlui::Color buttonFace(ImDrawList* dl, ImVec2 a, ImVec2 b, const ButtonFace& face) const override;

    bool button(const char* label, imlui::ButtonVariant variant, ImVec2 size, std::string_view iconName) const override;
    [[nodiscard]] ImVec2 buttonSize(const char* label, imlui::ButtonVariant variant, ImVec2 size,
                                    std::string_view iconName) const override;
    bool iconButton(const char* id, std::string_view iconName, imlui::IconButtonVariant variant, bool toggle,
                    bool selected, std::optional<imlui::Color> tint) const override;
    [[nodiscard]] ImVec2 iconButtonSize() const override;

    bool checkbox(const char* label, bool* v, bool mixed) const override;
    [[nodiscard]] ImVec2 checkboxSize(const char* label) const override;
    bool radio(const char* label, bool selected) const override;
    [[nodiscard]] ImVec2 radioSize(const char* label) const override;
    bool switchToggle(const char* label, bool* v, bool withIcons) const override;
    [[nodiscard]] ImVec2 switchSize(const char* label) const override;
    imlui::ChipResult chip(const char* label, bool selected, imlui::ChipVariant variant, std::string_view leadingIcon,
                           bool dismissible) const override;
    [[nodiscard]] ImVec2 chipSize(const char* label, bool selected, imlui::ChipVariant variant,
                                  std::string_view leadingIcon, bool dismissible) const override;
    bool segmented(const char* id, const std::vector<std::string>& items, int* current, float width,
                   const std::vector<std::string>& icons) const override;
    [[nodiscard]] ImVec2 segmentedSize(const std::vector<std::string>& items, float width) const override;

    bool slider(const char* id, double* v, double vmin, double vmax, double step, float width,
                const char* valueFormat) const override;
    [[nodiscard]] ImVec2 sliderSize(float width) const override;
    void progress(float fraction, float width) const override;
    [[nodiscard]] ImVec2 progressSize(float width) const override;
    void circularProgress(float fraction, float diameter, float thickness) const override;
    [[nodiscard]] ImVec2 circularProgressSize(float diameter) const override;

    imlui::TextFieldResult textField(const char* id, std::string& value,
                                     const imlui::TextFieldOptions& o) const override;
    [[nodiscard]] ImVec2 textFieldSize(const imlui::TextFieldOptions& o) const override;
    bool spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals, std::string_view label,
                 float width, bool outlined, const imlui::FieldOptions& field) const override;
    [[nodiscard]] ImVec2 spinBoxSize(std::string_view label, float width, bool outlined,
                                     const imlui::FieldOptions& field) const override;
    bool dropdown(const char* id, const std::vector<std::string>& items, int* current, const imlui::DropdownOptions& o,
                  const std::vector<std::string>& icons) const override;
    [[nodiscard]] ImVec2 dropdownSize(const imlui::DropdownOptions& o) const override;

    bool listItem(const char* id, const imlui::ListItemOptions& o) const override;
    [[nodiscard]] ImVec2 listItemSize(const imlui::ListItemOptions& o) const override;
    bool expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                  float width) const override;
    [[nodiscard]] ImVec2 expanderSize(std::string_view supporting, float width) const override;
    bool menuItem(const char* id, const imlui::MenuItemOptions& o) const override;
    bool beginMenu(const char* label, float minWidth) const override;
    void endMenu() const override;
    bool beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const override;
    void endAnchoredMenu() const override;

    bool tabs(const char* id, const std::vector<imlui::TabInfo>& items, int* current, bool secondary,
              float width) const override;
    [[nodiscard]] ImVec2 tabsSize(const std::vector<imlui::TabInfo>& items, bool secondary, float width) const override;
    bool navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                        std::string_view badge, float width) const override;
    [[nodiscard]] ImVec2 navigationItemSize(float width) const override;
    bool navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                           std::string_view badge, float width) const override;
    [[nodiscard]] ImVec2 navigationBarItemSize(float width) const override;
    [[nodiscard]] ImVec2 navigationBarSize(float width) const override;
    bool navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                            std::string_view badge, float width) const override;
    [[nodiscard]] ImVec2 navigationRailItemSize(float width) const override;
    [[nodiscard]] ImVec2 navigationRailItemSize(float width, std::string_view label) const override;

    bool beginCard(const char* id, imlui::CardVariant variant, float width, float padding, float height,
                   std::optional<imlui::Color> color, float rounding) const override;
    void endCard() const override;
    [[nodiscard]] ImVec2 cardSize(float width, float padding, float height, float contentHeight) const override;
    bool beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) const override;
    void endDialog() const override;
    imlui::SnackbarResult snackbar(const imlui::SnackbarContent& content, float t) const override;
    void tooltip(std::string_view s, imlui::TooltipAppearance appearance) const override;

    void divider(float insetStart, float insetEnd, float width) const override;
    [[nodiscard]] ImVec2 dividerSize(float width) const override;
    void verticalDivider(float insetTop, float insetBottom, float height) const override;
    [[nodiscard]] ImVec2 verticalDividerSize(float height) const override;

    [[nodiscard]] WindowChrome windowChrome() const override;
    [[nodiscard]] float scrollViewRounding() const override { return 0.0f; }
    [[nodiscard]] imlui::Overscroll overscroll() const override { return imlui::Overscroll::None; }
    [[nodiscard]] TopAppBarChrome topAppBarChrome(imlui::TopAppBarVariant variant) const override;
    [[nodiscard]] SnackbarTiming snackbarTiming() const override;
    [[nodiscard]] DialogActionsChrome dialogActionsChrome() const override;
    [[nodiscard]] TitleBarChrome titleBarChrome() const override;
    bool captionButton(const char* id, imlui::CaptionButton kind, ImVec2 size, bool active) const override;
};

/// The design registered as "terminal".
[[nodiscard]] imlui::Design design();

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

using namespace imlui;

namespace {

/// A cell (docs/terminal.md, "Cells": at scale 1, zoom 1).
constexpr float tuiW = 8.0f, tuiH = 16.0f;
constexpr Color tuiNone{0.0f, 0.0f, 0.0f, 0.0f};
/// The text styles of plain and bold text: every style is one size, its weight is what is left of it.
constexpr TextStyle tuiPlain = TextStyle::BodyMedium, tuiBold = TextStyle::TitleSmall;

/// `n` columns in pixels.
constexpr float tuiCols(int n) { return static_cast<float>(n) * tuiW; }
/// The whole columns in `w`.
int tuiCount(float w) { return std::max(0, static_cast<int>(std::floor(w / tuiW + 0.01f))); }
/// `w` cut to whole columns, at least one.
float tuiFit(float w) { return tuiCols(std::max(1, tuiCount(w))); }
/// `h` rounded up to whole rows, at least one.
float tuiRows(float h) { return std::max(1.0f, std::ceil(h / tuiH - 0.01f)) * tuiH; }
/// The cell corner nearest to `p`.
ImVec2 tuiSnap(ImVec2 p) { return {std::floor(p.x / tuiW + 0.5f) * tuiW, std::floor(p.y / tuiH + 0.5f) * tuiH}; }
/// A text's width, whole columns whatever the font (the cell font's is exact already).
float tuiText(std::string_view s, TextStyle style = tuiPlain) {
    return s.empty() ? 0.0f : std::ceil(draw::measure(style, s).x / tuiW - 0.01f) * tuiW;
}
/// A width as an element asks for it (layout::itemWidth()), in whole columns.
float tuiItemWidth(float requested, float natural) { return tuiFit(layout::itemWidth(requested, natural)); }
/// Where something `w` wide starts, centered in `room`, on a column.
float tuiCenter(float room, float w) { return tuiCols(tuiCount(std::max(0.0f, room - w)) / 2); }

std::string tuiRepeat(std::string_view ch, int n) {
    std::string s;
    s.reserve(ch.size() * static_cast<std::size_t>(std::max(0, n)));
    for (int i = 0; i < n; ++i)
        s += ch;
    return s;
}

void tuiFill(ImDrawList* dl, ImVec2 a, ImVec2 b, Color c) {
    if (c.a > 0.0f && b.x > a.x && b.y > a.y) dl->AddRectFilled(a, b, c.u32());
}
void tuiPut(ImDrawList* dl, float x, float y, Color c, std::string_view s, TextStyle style = tuiPlain) {
    if (!s.empty()) draw::drawText(dl, style, {x, y}, c, s);
}
/// `s` cut to `room` with an ellipsis.
void tuiPutFit(ImDrawList* dl, float x, float y, float room, Color c, std::string_view s, TextStyle style = tuiPlain) {
    if (room > 0.0f && !s.empty()) draw::drawTextFit(dl, style, {x, y}, room, c, s);
}
/// An icon in the one cell at (x, y).
void tuiIcon(ImDrawList* dl, float x, float y, Color c, std::string_view icon) {
    draw::drawIcon(dl, icon, {x + tuiW * 0.5f, y + tuiH * 0.5f}, tuiH, c);
}

/// A box-drawing border on the outer cells of [a, b], with `title` in its top line.
void tuiBorder(ImDrawList* dl, ImVec2 a, ImVec2 b, Color c, std::string_view title = {}, Color titleColor = {}) {
    const int cols = tuiCount(b.x - a.x), rows = static_cast<int>(std::lround((b.y - a.y) / tuiH));
    if (cols < 2 || rows < 2) return;
    const std::string line = tuiRepeat("─", cols - 2);
    tuiPut(dl, a.x, a.y, c, "┌" + line + "┐");
    tuiPut(dl, a.x, b.y - tuiH, c, "└" + line + "┘");
    for (int row = 1; row < rows - 1; ++row) {
        const float y = a.y + static_cast<float>(row) * tuiH;
        tuiPut(dl, a.x, y, c, "│");
        tuiPut(dl, b.x - tuiW, y, c, "│");
    }
    if (title.empty() || cols < 8) return;
    const std::string shown = std::format(" {} ", draw::fitText(tuiBold, title, tuiCols(cols - 6)));
    // A space draws nothing: the fill takes the line's characters under the title.
    const float x = a.x + tuiCols(2);
    tuiFill(dl, {x, a.y}, {x + tuiText(shown, tuiBold), a.y + tuiH}, widgets::surfaceColor());
    tuiPut(dl, x, a.y, titleColor, shown, tuiBold);
}

struct TuiState {
    bool hovered = false, pressed = false, disabled = false, focused = false;
};
TuiState tuiItemState() {
    return {ImGui::IsItemHovered(), ImGui::IsItemActive(), widgets::itemDisabled(), widgets::focusVisible()};
}

/// What a control is drawn in: its cells' background (none: what is under it), its text, its marks and what is quiet
/// in it (a track, a second line).
struct TuiInk {
    Color bg, fg, mark, quiet;
};
Color tuiDim() {
    if (const auto& contrast = theme().contrast) return contrast->disabledText;
    return mix(widgets::surfaceColor(), widgets::scheme().onSurface, 0.38f);
}
/// `rest` in state `st`: the one place that decides what focus, hover, a press and disabled look like.
TuiInk tuiInk(const TuiState& st, TuiInk rest) {
    const Scheme& s = widgets::scheme();
    if (st.disabled) {
        const Color dim = tuiDim();
        return {rest.bg.a > 0.0f ? mix(widgets::surfaceColor(), rest.bg, 0.5f) : tuiNone, dim, dim, dim};
    }
    if (st.pressed) return {s.onSurface, s.surface, s.surface, s.outline};
    if (st.focused) return {s.primary, s.onPrimary, s.onPrimary, mix(s.primary, s.onPrimary, 0.65f)};
    if (st.hovered) rest.bg = rest.bg.a > 0.0f ? overlay(rest.bg, s.onSurface, 0.16f) : s.surfaceContainerHighest;
    return rest;
}
TuiInk tuiPlainInk() {
    const Scheme& s = widgets::scheme();
    return {tuiNone, s.onSurface, s.primary, s.onSurfaceVariant};
}
/// The picked one of several (a chip, a segment).
TuiInk tuiPickedInk() {
    const Scheme& s = widgets::scheme();
    return {s.primaryContainer, s.onPrimaryContainer, s.onPrimaryContainer, s.onSurfaceVariant};
}

TuiInk tuiButtonInk(ButtonVariant variant) {
    const Scheme& s = widgets::scheme();
    switch (variant) {
    case ButtonVariant::Filled:
    case ButtonVariant::Fab: return tuiPickedInk();
    case ButtonVariant::Tonal:
    case ButtonVariant::Elevated:
        return {s.secondaryContainer, s.onSecondaryContainer, s.onSecondaryContainer, s.onSurfaceVariant};
    case ButtonVariant::Outlined:
    case ButtonVariant::Text: break;
    }
    return {tuiNone, s.primary, s.primary, s.outline};
}

/// "[x] Label": a mark of `markCols` columns, a space and the label.
ImVec2 tuiMarkSize(const char* label, int markCols) {
    const std::string_view text = widgets::visibleLabel(label);
    return {tuiCols(markCols) + (text.empty() ? 0.0f : tuiW + tuiText(text)), tuiH};
}

/// A row of a list, a menu or a navigation: "▌★ Label      trailing", and a second line under the label.
struct TuiRow {
    std::string_view icon{}, label{}, supporting{}, trailing{}, trailingIcon{};
    bool iconSlot = false, selected = false, bold = false;
};
void tuiDrawRow(ImDrawList* dl, ImVec2 a, ImVec2 size, const TuiState& st, const TuiRow& r) {
    const Scheme& s = widgets::scheme();
    TuiInk rest = tuiPlainInk();
    if (r.selected) rest = {s.secondaryContainer, s.onSecondaryContainer, s.primary, s.onSurfaceVariant};
    const TuiInk ink = tuiInk(st, rest);
    const float rows = r.supporting.empty() ? tuiH : 2.0f * tuiH;
    tuiFill(dl, a, {a.x + size.x, a.y + rows}, ink.bg);
    if (r.selected && !st.focused) {
        tuiPut(dl, a.x, a.y, ink.mark, "▌");
        if (!r.supporting.empty()) tuiPut(dl, a.x, a.y + tuiH, ink.mark, "▌");
    }
    float x = a.x + tuiW, right = a.x + size.x - tuiW;
    if (showsIcon(r.icon)) tuiIcon(dl, x, a.y, ink.mark, r.icon);
    if (showsIcon(r.icon) || r.iconSlot) x += tuiCols(2);
    if (showsIcon(r.trailingIcon)) {
        tuiIcon(dl, right - tuiW, a.y, ink.quiet, r.trailingIcon);
        right -= tuiCols(2);
    }
    const TextStyle style = r.bold ? tuiBold : tuiPlain;
    const float textW = std::max(tuiText(r.label, style), tuiText(r.supporting));
    const text::RowTextFit fit = text::fitRowText(right - x, textW, tuiText(r.trailing), tuiCols(2));
    if (fit.trailing > 0.0f) {
        const std::string t = draw::fitText(tuiPlain, r.trailing, fit.trailing);
        tuiPut(dl, right - tuiText(t), a.y, ink.quiet, t);
    }
    tuiPutFit(dl, x, a.y, fit.text, ink.fg, r.label, style);
    tuiPutFit(dl, x, a.y + tuiH, fit.text, ink.quiet, r.supporting);
}

// ---------------------------------------------------------------- fields

/// A field: its label's row, its box (one row, more when multiline) on a fill, the supporting text's row.
struct TuiField {
    float w = 0, labelH = 0, boxH = 0, h = 0;
};
TuiField tuiField(float width, float natural, std::string_view label, std::string_view supporting, float boxH = tuiH) {
    TuiField f;
    f.w = tuiItemWidth(width, natural);
    f.labelH = label.empty() ? 0.0f : tuiH;
    f.boxH = boxH;
    f.h = f.labelH + f.boxH + (supporting.empty() ? 0.0f : tuiH);
    return f;
}
TuiField tuiTextField(const TextFieldOptions& o) {
    const float box = o.multiline ? std::max(2.0f * tuiH, o.height > 0.0f ? tuiRows(o.height) : 5.0f * tuiH) : tuiH;
    return tuiField(o.width, tuiCols(30), o.label, o.supporting, box);
}

/// What the keyboard does in a field: nothing, its box is the focused control, or it is being edited (or open).
enum class TuiFieldFocus { None, Focused, Editing };

/// The box's fill and its left edge ("▌"), accented while it is edited.
TuiInk tuiDrawFieldBox(ImDrawList* dl, ImVec2 a, ImVec2 b, TuiFieldFocus focus, bool hovered, bool error,
                       bool disabled) {
    const Scheme& s = widgets::scheme();
    TuiInk ink{s.surfaceContainerHigh, s.onSurface, s.outline, s.onSurfaceVariant};
    if (hovered) ink.bg = s.surfaceContainerHighest;
    if (focus == TuiFieldFocus::Editing)
        ink = {s.primaryContainer, s.onPrimaryContainer, s.primary,
               mix(s.primaryContainer, s.onPrimaryContainer, 0.6f)};
    if (focus == TuiFieldFocus::Focused) ink = tuiInk({.focused = true}, ink);
    if (error && focus != TuiFieldFocus::Focused) ink.mark = s.error;
    if (disabled) ink = tuiInk({.disabled = true}, ink);
    tuiFill(dl, a, b, ink.bg);
    // Not on the focused accent: the edge would look like a piece cut from it.
    for (float y = a.y; focus != TuiFieldFocus::Focused && y < b.y - 1.0f; y += tuiH)
        tuiPut(dl, a.x, y, ink.mark, "▌");
    return ink;
}

/// The label above the box and the supporting text under it.
void tuiDrawFieldTexts(ImDrawList* dl, ImVec2 p, const TuiField& f, std::string_view label, bool required,
                       std::string_view supporting, TuiFieldFocus focus, bool error, bool disabled) {
    const Scheme& s = widgets::scheme();
    const bool on = focus != TuiFieldFocus::None;
    if (!label.empty()) {
        const std::string shown = required ? std::format("{} *", label) : std::string{label};
        const Color c = disabled ? tuiDim() : error ? s.error : on ? s.primary : s.onSurfaceVariant;
        tuiPutFit(dl, p.x, p.y, f.w, c, shown, on ? tuiBold : tuiPlain);
    }
    tuiPutFit(dl, p.x, p.y + f.labelH + f.boxH, f.w,
              disabled ? tuiDim()
              : error  ? s.error
                       : s.onSurfaceVariant,
              supporting);
}

/// ImGui's input style for a field: the cells' own background, the text in `ink`.
class TuiInputStyle {
public:
    TuiInputStyle(const TuiInk& ink, bool multiline);
    ~TuiInputStyle();
    TuiInputStyle(const TuiInputStyle&) = delete;
    TuiInputStyle& operator=(const TuiInputStyle&) = delete;
};
TuiInputStyle::TuiInputStyle(const TuiInk& ink, bool multiline) {
    const ImGuiStyle& style = ImGui::GetStyle();
    // The disabled colors are explicit, so ImGui's dimming comes off.
    const bool undim = widgets::field::scopeDisabled() && widgets::disabledDimmed() && style.DisabledAlpha > 0.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, undim ? std::min(1.0f, style.Alpha / style.DisabledAlpha) : style.Alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    for (const ImGuiCol c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_NavCursor})
        ImGui::PushStyleColor(c, tuiNone.vec4());
    ImGui::PushStyleColor(ImGuiCol_Text, ink.fg.vec4());
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ink.quiet.vec4());
    if (multiline)
        pushMultilineFont(tuiPlain);
    else
        pushFont(tuiPlain);
}
TuiInputStyle::~TuiInputStyle() {
    ImGui::PopFont();
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(3);
}

/// A one-line input's width in `room`: ImGui scrolls a longer text by a quarter of it, whole columns when it is a
/// multiple of four of them.
float tuiInputWidth(float room) { return std::max(tuiW, room >= tuiCols(12) ? tuiCols(tuiCount(room) / 4 * 4) : room); }

// ---------------------------------------------------------------- overlays

/// Puts the window just begun on whole cells (the core centers it on the pixel), before anything is drawn in it.
/// Returns its rect, on cells.
std::pair<ImVec2, ImVec2> tuiSnapWindow() {
    ImGuiWindow& window = *ImGui::GetCurrentWindow();
    const ImVec2 at = tuiSnap(window.Pos), size = window.Size;
    // What ImGui's SetWindowPos() does (the imgui module doesn't export it).
    const ImVec2 by{at.x - window.Pos.x, at.y - window.Pos.y};
    window.Pos = at;
    for (ImVec2* p : {&window.DC.CursorPos, &window.DC.CursorStartPos, &window.DC.CursorMaxPos, &window.DC.IdealMaxPos})
        *p = {p->x + by.x, p->y + by.y};
    return {at, {at.x + tuiFit(size.x), at.y + tuiRows(size.y)}};
}

/// The style of a menu's popup: a block of rows, no padding.
void tuiPushMenuStyle() {
    ImGui::PushStyleColor(ImGuiCol_PopupBg, widgets::scheme().surfaceContainerHigh.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
}
void tuiPopMenuStyle() {
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}
/// Inside a menu that opened: its rows touch, in the core's menu box.
void tuiBeginMenuRows(float minWidth) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    widgets::pushSurface(widgets::scheme().surfaceContainerHigh);
    widgets::pushMenuBox(tuiFit(minWidth));
}
void tuiEndMenuRows() {
    widgets::popMenuBox();
    widgets::popSurface();
    ImGui::PopStyleVar();
}

/// The rows the tabs header draws: the labels and the line under them.
constexpr float tuiTabsDrawn = 2.0f * tuiH;
/// The header's item: the TabBar element puts an item spacing, 8dp and another spacing between it and the tab
/// (src/imlui/ui/elements/tab_bar.cppm), so it is as much shorter than what it draws as it takes for the tab to start
/// on a row, one item spacing below the line.
float tuiTabsHeight() { return std::max(1.0f, tuiTabsDrawn - dp(8.0f) - ImGui::GetStyle().ItemSpacing.y); }
float tuiTabWidth(const TabInfo& t) {
    return tuiText(t.label, tuiBold) + (showsIcon(t.icon) ? tuiCols(2) : 0.0f) + tuiCols(4);
}

/// A card's padding (dp) in whole rows, its border inside it: at least one.
float tuiCardPadding(float padding) { return std::max(1.0f, std::floor(padding / tuiH + 0.5f)) * tuiH; }

} // namespace

// ---------------------------------------------------------------- focus and faces

Outset TerminalSkin::drawOutset(ControlKind kind) const {
    if (kind == ControlKind::Tabs) return {.bottom = tuiTabsDrawn - tuiTabsHeight()};
    return {};
}

void TerminalSkin::focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float) const {
    // Over an element's own content: the accent through it.
    tuiFill(dl, tuiSnap(a), tuiSnap(b), widgets::scheme().primary.withAlpha(0.45f));
}

void TerminalSkin::scrollFocus(ImDrawList* dl, ImVec2 a, ImVec2 b) const {
    // A bar down each side, in the columns next to the view where there are any: what it shows is drawn over this.
    const ImVec2 from = tuiSnap(a), to = tuiSnap(b);
    const float left = from.x - tuiW >= dl->GetClipRectMin().x ? from.x - tuiW : from.x;
    const float right = to.x + tuiW <= dl->GetClipRectMax().x ? to.x : to.x - tuiW;
    for (float y = from.y; y < to.y; y += tuiH) {
        tuiPut(dl, left, y, widgets::scheme().primary, "▌");
        tuiPut(dl, right, y, widgets::scheme().primary, "▐");
    }
}

Color TerminalSkin::buttonFace(ImDrawList* dl, ImVec2 a, ImVec2 b, const ButtonFace& face) const {
    const TuiInk ink =
        tuiInk({.hovered = face.hovered, .pressed = face.pressed, .disabled = face.disabled, .focused = face.focused},
               tuiButtonInk(face.variant));
    tuiFill(dl, tuiSnap(a), tuiSnap(b), ink.bg);
    return ink.fg;
}

// ---------------------------------------------------------------- buttons

ImVec2 TerminalSkin::buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                std::string_view iconName) const {
    const std::string_view text = widgets::visibleLabel(label);
    const float iconW = !showsIcon(iconName) ? 0.0f : text.empty() ? tuiW : tuiCols(2);
    const float pad = variant == ButtonVariant::Text || text.empty() ? tuiCols(2) : tuiCols(4);
    return {tuiItemWidth(size.x, tuiText(text, tuiBold) + iconW + pad), size.y > 0.0f ? tuiRows(size.y) : tuiH};
}

bool TerminalSkin::button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const {
    const ImVec2 sz = buttonSize(label, variant, size, iconName);
    const ImVec2 a = tuiSnap(ImGui::GetCursorScreenPos()), b{a.x + sz.x, a.y + sz.y};
    const bool clicked = widgets::navButton(label, sz);
    const TuiInk ink = tuiInk(tuiItemState(), tuiButtonInk(variant));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tuiFill(dl, a, b, ink.bg);
    const std::string_view text = widgets::visibleLabel(label);
    const float iconW = !showsIcon(iconName) ? 0.0f : text.empty() ? tuiW : tuiCols(2);
    const float y = a.y + std::floor((sz.y / tuiH - 1.0f) * 0.5f) * tuiH;
    if (variant == ButtonVariant::Outlined) { // "[ Label ]"
        tuiPut(dl, a.x, y, ink.mark, "[");
        tuiPut(dl, b.x - tuiW, y, ink.mark, "]");
    }
    const std::string shown = draw::fitText(tuiBold, text, sz.x - tuiCols(2) - iconW);
    const float x = a.x + tuiCenter(sz.x, iconW + tuiText(shown, tuiBold));
    if (iconW > 0.0f) tuiIcon(dl, x, y, ink.mark, iconName);
    tuiPut(dl, x + iconW, y, ink.fg, shown, tuiBold);
    return clicked;
}

ImVec2 TerminalSkin::iconButtonSize() const { return {tuiCols(3), tuiH}; }

bool TerminalSkin::iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                              bool selected, std::optional<Color> tint) const {
    const ImVec2 sz = iconButtonSize(), a = tuiSnap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(id, sz);
    const Scheme& s = widgets::scheme();
    TuiInk rest = tuiPlainInk();
    if (variant == IconButtonVariant::Filled) rest = tuiButtonInk(ButtonVariant::Filled);
    if (variant == IconButtonVariant::Tonal) rest = tuiButtonInk(ButtonVariant::Tonal);
    if (variant == IconButtonVariant::Standard) rest.mark = s.onSurfaceVariant;
    if (toggle && selected) rest = {s.secondaryContainer, s.primary, s.primary, s.primary};
    if (tint) rest.mark = *tint;
    const TuiInk ink = tuiInk(tuiItemState(), rest);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tuiFill(dl, a, {a.x + sz.x, a.y + sz.y}, ink.bg);
    if (variant == IconButtonVariant::Outlined) {
        tuiPut(dl, a.x, a.y, ink.quiet, "[");
        tuiPut(dl, a.x + tuiCols(2), a.y, ink.quiet, "]");
    }
    tuiIcon(dl, a.x + tuiW, a.y, ink.mark, iconName);
    return clicked;
}

// ---------------------------------------------------------------- selection controls

ImVec2 TerminalSkin::checkboxSize(const char* label) const { return tuiMarkSize(label, 3); }

bool TerminalSkin::checkbox(const char* label, bool* v, bool mixed) const {
    const ImVec2 sz = checkboxSize(label), a = tuiSnap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(label, sz);
    if (clicked) {
        *v = !*v;
        mixed = false;
    }
    const TuiInk ink = tuiInk(tuiItemState(), tuiPlainInk());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tuiFill(dl, a, {a.x + sz.x, a.y + sz.y}, ink.bg);
    if (*v || mixed)
        tuiPut(dl, a.x, a.y, ink.mark, mixed ? "[-]" : "[x]", tuiBold);
    else
        tuiPut(dl, a.x, a.y, ink.quiet, "[ ]");
    tuiPut(dl, a.x + tuiCols(4), a.y, ink.fg, widgets::visibleLabel(label));
    return clicked;
}

ImVec2 TerminalSkin::radioSize(const char* label) const { return tuiMarkSize(label, 3); }

bool TerminalSkin::radio(const char* label, bool selected) const {
    const ImVec2 sz = radioSize(label), a = tuiSnap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(label, sz);
    const TuiInk ink = tuiInk(tuiItemState(), tuiPlainInk());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tuiFill(dl, a, {a.x + sz.x, a.y + sz.y}, ink.bg);
    tuiPut(dl, a.x, a.y, selected ? ink.mark : ink.quiet, selected ? "(•)" : "( )");
    tuiPut(dl, a.x + tuiCols(4), a.y, ink.fg, widgets::visibleLabel(label));
    return clicked;
}

ImVec2 TerminalSkin::switchSize(const char* label) const { return tuiMarkSize(label, 4); }

bool TerminalSkin::switchToggle(const char* label, bool* v, bool) const {
    const ImVec2 sz = switchSize(label), a = tuiSnap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(label, sz);
    if (clicked) *v = !*v;
    const TuiInk ink = tuiInk(tuiItemState(), tuiPlainInk());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tuiFill(dl, a, {a.x + sz.x, a.y + sz.y}, ink.bg);
    tuiPut(dl, a.x, a.y, *v ? ink.mark : ink.quiet, *v ? "━━━●" : "●───");
    tuiPut(dl, a.x + tuiCols(5), a.y, ink.fg, widgets::visibleLabel(label));
    return clicked;
}

ImVec2 TerminalSkin::chipSize(const char* label, bool, ChipVariant variant, std::string_view leadingIcon,
                              bool dismissible) const {
    // A filter chip keeps its check's room, so it doesn't change its width when it is picked.
    const bool lead = variant == ChipVariant::Filter || showsIcon(leadingIcon);
    return {tuiCols(2) + tuiText(widgets::visibleLabel(label)) + (lead ? tuiCols(2) : 0.0f) +
                (dismissible ? tuiCols(2) : 0.0f),
            tuiH};
}

ChipResult TerminalSkin::chip(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                              bool dismissible) const {
    const Scheme& s = widgets::scheme();
    const ImVec2 sz = chipSize(label, selected, variant, leadingIcon, dismissible);
    const ImVec2 p = ImGui::GetCursorScreenPos(), a = tuiSnap(p);
    const float dismissW = dismissible ? tuiCols(3) : 0.0f, mainW = sz.x - dismissW;
    ChipResult res;
    if (dismissible) ImGui::BeginGroup();
    res.clicked = widgets::navButton(label, {mainW, sz.y});
    const TuiInk rest = selected && variant != ChipVariant::Assist
                            ? tuiPickedInk()
                            : TuiInk{s.surfaceContainerHigh, s.onSurface, s.onSurfaceVariant, s.onSurfaceVariant};
    const TuiInk ink = tuiInk(tuiItemState(), rest);
    if (dismissible && widgets::dismissKeyPressed()) res.dismissed = true;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tuiFill(dl, a, {a.x + mainW, a.y + sz.y}, ink.bg);
    const float x = a.x + tuiW;
    if (variant == ChipVariant::Filter && selected)
        tuiPut(dl, x, a.y, ink.mark, "✓");
    else if (showsIcon(leadingIcon))
        tuiIcon(dl, x, a.y, ink.mark, leadingIcon);
    const bool lead = variant == ChipVariant::Filter || showsIcon(leadingIcon);
    tuiPut(dl, lead ? x + tuiCols(2) : x, a.y, ink.fg, widgets::visibleLabel(label));
    if (dismissible) {
        ImGui::SetCursorScreenPos({p.x + mainW, p.y});
        ImGui::PushID(label);
        if (widgets::navButton("##dismiss", {dismissW, sz.y})) res.dismissed = true;
        ImGui::PopID();
        const TuiInk cross = tuiInk(tuiItemState(), rest);
        tuiFill(dl, {a.x + mainW, a.y}, {a.x + sz.x, a.y + sz.y}, cross.bg);
        tuiPut(dl, a.x + mainW + tuiW, a.y, cross.fg, "×");
        ImGui::EndGroup();
    }
    return res;
}

ImVec2 TerminalSkin::segmentedSize(const std::vector<std::string>& items, float width) const {
    if (items.empty()) return {0.0f, 0.0f};
    float widest = 0.0f;
    for (const std::string& i : items)
        widest = std::max(widest, tuiText(i, tuiBold));
    return {tuiItemWidth(width, (widest + tuiCols(4)) * static_cast<float>(items.size())), tuiH};
}

bool TerminalSkin::segmented(const char* id, const std::vector<std::string>& items, int* current, float width,
                             const std::vector<std::string>& icons) const {
    if (items.empty()) return false;
    const Scheme& s = widgets::scheme();
    const ImVec2 sz = segmentedSize(items, width), p = ImGui::GetCursorScreenPos(), a = tuiSnap(p);
    const int cols = tuiCount(sz.x), n = static_cast<int>(items.size());
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool changed = false;
    for (int i = 0; i < n; ++i) {
        const float x0 = tuiCols(cols * i / n), x1 = tuiCols(cols * (i + 1) / n);
        if (x1 <= x0) continue;
        ImGui::SetCursorScreenPos({p.x + x0, p.y});
        ImGui::PushID(i);
        if (widgets::navButton("##segment", {x1 - x0, sz.y}) && *current != i) {
            *current = i;
            changed = true;
        }
        ImGui::PopID();
        const bool on = *current == i;
        const TuiInk rest =
            on ? tuiPickedInk() : TuiInk{s.surfaceContainerHigh, s.onSurfaceVariant, s.onSurfaceVariant, s.outline};
        const TuiInk ink = tuiInk(tuiItemState(), rest);
        tuiFill(dl, {a.x + x0, a.y}, {a.x + x1, a.y + sz.y}, ink.bg);
        const auto at = static_cast<std::size_t>(i);
        const bool icon = at < icons.size() && showsIcon(icons[at]);
        const float iconW = icon ? tuiCols(2) : 0.0f;
        const TextStyle style = on ? tuiBold : tuiPlain;
        const std::string shown = draw::fitText(style, items[at], x1 - x0 - iconW);
        const float x = a.x + x0 + tuiCenter(x1 - x0, iconW + tuiText(shown, style));
        if (icon) tuiIcon(dl, x, a.y, ink.mark, icons[at]);
        tuiPut(dl, x + iconW, a.y, ink.fg, shown, style);
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(sz);
    return changed;
}

// ---------------------------------------------------------------- ranges

ImVec2 TerminalSkin::sliderSize(float width) const { return {tuiItemWidth(width, tuiCols(24)), tuiH}; }

bool TerminalSkin::slider(const char* id, double* v, double vmin, double vmax, double step, float width,
                          const char*) const {
    const ImVec2 sz = sliderSize(width), a = tuiSnap(ImGui::GetCursorScreenPos());
    widgets::navButton(id, sz);
    TuiState st = tuiItemState();
    const std::optional<float> pointerX = widgets::sliderPointerX(st.pressed);
    const widgets::SliderRange range = widgets::sliderRange(vmin, vmax, step);
    const bool keyed = widgets::sliderKeys(v, range);
    // The thumb is a cell: it goes from the first one's center to the last one's.
    const float x0 = a.x + tuiW * 0.5f, x1 = a.x + sz.x - tuiW * 0.5f;
    const bool changed = (pointerX && widgets::sliderDragTo(v, range, *pointerX, x0, x1)) || keyed;
    // Held, it is being dragged: a step lighter, as hovered, and not reversed.
    st.hovered = st.hovered || st.pressed;
    st.pressed = false;
    const TuiInk ink = tuiInk(st, tuiPlainInk());
    const int cols = tuiCount(sz.x);
    const int thumb = static_cast<int>(std::lround(widgets::sliderFraction(*v, range) * static_cast<float>(cols - 1)));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tuiFill(dl, a, {a.x + sz.x, a.y + sz.y}, ink.bg);
    tuiPut(dl, a.x, a.y, ink.mark, tuiRepeat("━", thumb) + "●");
    tuiPut(dl, a.x + tuiCols(thumb + 1), a.y, ink.quiet, tuiRepeat("─", cols - thumb - 1));
    return changed;
}

ImVec2 TerminalSkin::progressSize(float width) const { return {tuiItemWidth(width, tuiCols(24)), tuiH}; }

void TerminalSkin::progress(float fraction, float width) const {
    const Scheme& s = widgets::scheme();
    const ImVec2 sz = progressSize(width), a = tuiSnap(ImGui::GetCursorScreenPos());
    ImGui::Dummy(sz);
    const int cols = tuiCount(sz.x);
    const Color fill = widgets::itemDisabled() ? tuiDim() : s.primary;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tuiFill(dl, a, {a.x + sz.x, a.y + sz.y}, s.surfaceContainerHighest);
    if (fraction < 0.0f) { // indeterminate: a run of cells going across
        requestFrame();
        const int run = std::max(3, cols / 5);
        const double t = std::fmod(ImGui::GetTime() * 0.5, 1.0);
        const int at = static_cast<int>(t * static_cast<double>(cols + run)) - run;
        const int from = std::max(0, at), to = std::min(cols, at + run);
        tuiPut(dl, a.x + tuiCols(from), a.y, fill, tuiRepeat("█", to - from));
        return;
    }
    constexpr std::array<std::string_view, 8> part{"", "▏", "▎", "▍", "▌", "▋", "▊", "▉"};
    const int eighths = static_cast<int>(std::lround(std::clamp(fraction, 0.0f, 1.0f) * static_cast<float>(cols * 8)));
    tuiPut(dl, a.x, a.y, fill, tuiRepeat("█", eighths / 8) + std::string{part[static_cast<std::size_t>(eighths % 8)]});
}

ImVec2 TerminalSkin::circularProgressSize(float) const { return {tuiW, tuiH}; }

void TerminalSkin::circularProgress(float fraction, float diameter, float) const {
    const ImVec2 a = tuiSnap(ImGui::GetCursorScreenPos());
    ImGui::Dummy(circularProgressSize(diameter));
    const Color c = widgets::itemDisabled() ? tuiDim() : widgets::scheme().primary;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (fraction < 0.0f) {
        constexpr std::array<std::string_view, 10> spin{"⠋", "⠙", "⠹", "⠸", "⠼", "⠴", "⠦", "⠧", "⠇", "⠏"};
        requestFrameAfter(0.08);
        const auto i = static_cast<std::size_t>(std::fmod(ImGui::GetTime() * 12.0, 10.0));
        tuiPut(dl, a.x, a.y, c, spin[std::min(i, spin.size() - 1)]);
        return;
    }
    constexpr std::array<std::string_view, 5> pie{"○", "◔", "◑", "◕", "●"};
    tuiPut(dl, a.x, a.y, c, pie[static_cast<std::size_t>(std::lround(std::clamp(fraction, 0.0f, 1.0f) * 4.0f))]);
}

// ---------------------------------------------------------------- fields

ImVec2 TerminalSkin::textFieldSize(const TextFieldOptions& o) const {
    const TuiField f = tuiTextField(o);
    return {f.w, f.h};
}

TextFieldResult TerminalSkin::textField(const char* id, std::string& value, const TextFieldOptions& o) const {
    const TuiField f = tuiTextField(o);
    TextFieldResult res;
    ImGui::PushID(id);
    widgets::TextFieldState st = widgets::textFieldState();
    const std::string_view trailing = widgets::textFieldTrailingIcon(o, st.reveal);
    const bool lead = showsIcon(o.leadingIcon), trail = showsIcon(trailing);
    const ImVec2 p = ImGui::GetCursorScreenPos(), at = tuiSnap(p);
    const ImVec2 a{at.x, at.y + f.labelH}, b{a.x + f.w, a.y + f.boxH};
    widgets::field::FieldFrame frame;
    frame.p = a;
    frame.w = f.w;
    frame.h = f.boxH;
    st.boxMin = a;
    st.boxMax = b;

    ImGui::BeginGroup();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool disabled = widgets::field::scopeDisabled();
    // The box is drawn before the input, in what the input was last frame.
    const TuiInk ink = tuiDrawFieldBox(dl, a, b, st.focused ? TuiFieldFocus::Editing : TuiFieldFocus::None,
                                       widgets::field::containerHovered(frame) && !disabled, o.error, disabled);
    const float inputX = a.x + tuiCols(lead ? 3 : 1);
    const float trailX = b.x - tuiCols(3);
    const float room = std::max(tuiW, (trail ? trailX : b.x - tuiW) - inputX);
    if (lead) tuiIcon(dl, a.x + tuiW, a.y, ink.quiet, o.leadingIcon);
    ImGui::SetCursorScreenPos({inputX, a.y});
    {
        const TuiInputStyle style{ink, o.multiline};
        widgets::textFieldInput(st, value, o, {o.multiline ? room : tuiInputWidth(room), f.boxH}, o.placeholder, res);
    }
    TuiFieldFocus focus = st.active ? TuiFieldFocus::Editing : TuiFieldFocus::None;
    if (!st.active && widgets::focusVisible()) {
        // The arrows reached it, and it isn't typed in yet: as any element's focus, over its text.
        focus = TuiFieldFocus::Focused;
        focusRing(dl, a, b, 0.0f);
    }
    const bool claim = o.opener != FieldOpener::Button && widgets::textFieldContainerClick(st, frame, trail, trailX);
    if (trail) {
        ImGui::SetCursorScreenPos({trailX, a.y});
        widgets::textFieldTrailingButton(st, o, {tuiCols(3), tuiH}, res);
        if (ImGui::IsItemHovered() && !st.disabled)
            tuiFill(dl, {trailX, a.y}, {b.x, a.y + tuiH}, overlay(ink.bg, ink.fg, 0.16f));
        tuiIcon(dl, trailX + tuiW, a.y, ink.quiet, trailing);
    }
    tuiDrawFieldTexts(dl, at, f, o.label, o.field.required, o.supporting, focus, o.error, st.disabled);
    widgets::textFieldClaimHover(claim);
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({f.w, f.h});
    ImGui::EndGroup();
    ImGui::PopID();
    return res;
}

ImVec2 TerminalSkin::spinBoxSize(std::string_view label, float width, bool, const FieldOptions&) const {
    const TuiField f = tuiField(width, tuiCols(20), label, {});
    return {f.w, f.h};
}

bool TerminalSkin::spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals,
                           std::string_view label, float width, bool, const FieldOptions& field) const {
    const TuiField f = tuiField(width, tuiCols(20), label, {});
    const ImVec2 p = ImGui::GetCursorScreenPos(), at = tuiSnap(p);
    const ImVec2 a{at.x, at.y + f.labelH}, b{a.x + f.w, a.y + f.boxH};
    // The items stay where the layout put them, the cells they are drawn in may be half a cell away.
    const ImVec2 off{p.x - at.x, p.y - at.y};
    widgets::field::FieldFrame frame;
    frame.p = a;
    frame.w = f.w;
    frame.h = f.boxH;
    ImGui::PushID(id);
    ImGui::BeginGroup();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool disabled = widgets::field::scopeDisabled();
    const TuiInk ink =
        tuiDrawFieldBox(dl, a, b, widgets::spinBoxFocused() ? TuiFieldFocus::Editing : TuiFieldFocus::None,
                        widgets::field::containerHovered(frame) && !disabled, false, disabled);
    const float buttonsX = b.x - tuiCols(6);
    const double old = *v;
    ImGui::SetCursorScreenPos({a.x + tuiW + off.x, a.y + off.y});
    widgets::SpinBoxInput in;
    {
        const TuiInputStyle style{ink, false};
        in = widgets::spinBoxInput(v, decimals, std::max(tuiW, buttonsX - a.x - tuiCols(2)));
    }
    TuiFieldFocus focus = in.active ? TuiFieldFocus::Editing : TuiFieldFocus::None;
    if (!in.active && widgets::focusVisible()) {
        focus = TuiFieldFocus::Focused;
        focusRing(dl, a, {buttonsX, b.y}, 0.0f);
    }
    int steps = 0;
    const auto stepper = [&](const char* name, std::string_view sign, float x, bool atEnd, int by) {
        // Not BeginDisabled(false), which counts on ImGui's disabled stack (widgets::inertOnly()).
        if (atEnd) ImGui::BeginDisabled();
        ImGui::SetCursorScreenPos({x + off.x, a.y + off.y});
        if (widgets::navButton(name, {tuiCols(3), tuiH})) steps = by;
        const TuiInk face = tuiInk(tuiItemState(), tuiButtonInk(ButtonVariant::Tonal));
        tuiFill(dl, {x, a.y}, {x + tuiCols(3), b.y}, face.bg);
        tuiPut(dl, x + tuiW, a.y, face.fg, sign, tuiBold);
        if (atEnd) ImGui::EndDisabled();
    };
    const bool atMin = *v <= vmin, atMax = *v >= vmax;
    stepper("##dec", "-", buttonsX, atMin, -1);
    stepper("##inc", "+", buttonsX + tuiCols(3), atMax, 1);
    const bool changed = widgets::spinBoxApply(v, old, steps, step, vmin, vmax);
    tuiDrawFieldTexts(dl, at, f, label, field.required, {}, focus, false, in.disabled);
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({f.w, f.h});
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

ImVec2 TerminalSkin::dropdownSize(const DropdownOptions& o) const {
    const TuiField f = tuiField(o.width, tuiCols(30), o.label, o.supporting);
    return {f.w, f.h};
}

bool TerminalSkin::dropdown(const char* id, const std::vector<std::string>& items, int* current,
                            const DropdownOptions& o, const std::vector<std::string>& icons) const {
    const TuiField f = tuiField(o.width, tuiCols(30), o.label, o.supporting);
    const ImVec2 p = ImGui::GetCursorScreenPos(), at = tuiSnap(p);
    const ImVec2 a{at.x, at.y + f.labelH}, b{a.x + f.w, a.y + f.boxH};
    ImGui::PushID(id);
    ImGui::BeginGroup();
    ImGui::SetCursorScreenPos(a);
    if (widgets::navButton("##field", {f.w, f.boxH})) ImGui::OpenPopup("##menu");
    const TuiState st = tuiItemState();
    const bool open = ImGui::IsPopupOpen("##menu");
    const TuiFieldFocus focus = open         ? TuiFieldFocus::Editing
                                : st.focused ? TuiFieldFocus::Focused
                                             : TuiFieldFocus::None;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const TuiInk ink = tuiDrawFieldBox(dl, a, b, focus, st.hovered, o.error, st.disabled);
    float x = a.x + tuiW;
    if (showsIcon(o.leadingIcon)) {
        tuiIcon(dl, x, a.y, ink.quiet, o.leadingIcon);
        x += tuiCols(2);
    }
    if (*current >= 0 && *current < static_cast<int>(items.size()))
        tuiPutFit(dl, x, a.y, b.x - tuiCols(3) - x, ink.fg, items[static_cast<std::size_t>(*current)]);
    tuiPut(dl, b.x - tuiCols(2), a.y, ink.quiet, open ? "▴" : "▾");
    tuiDrawFieldTexts(dl, at, f, o.label, o.field.required, o.supporting, focus, o.error, st.disabled);
    bool changed = false;
    if (beginAnchoredMenu("##menu", a, b, f.w)) {
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            const auto idx = static_cast<std::size_t>(i);
            ImGui::PushID(i);
            MenuItemOptions row;
            row.label = items[idx];
            if (idx < icons.size()) row.icon = icons[idx];
            row.selected = i == *current;
            if (menuItem("##it", row) && i != *current) {
                *current = i;
                changed = true;
            }
            if (i == *current && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
            ImGui::PopID();
        }
        endAnchoredMenu();
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({f.w, f.h});
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

// ---------------------------------------------------------------- lists and menus

ImVec2 TerminalSkin::listItemSize(const ListItemOptions& o) const {
    return {tuiItemWidth(o.width, tuiCols(40)), o.supporting.empty() ? tuiH : 2.0f * tuiH};
}

bool TerminalSkin::listItem(const char* id, const ListItemOptions& o) const {
    const ImVec2 sz = listItemSize(o), a = tuiSnap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(id, sz);
    tuiDrawRow(ImGui::GetWindowDrawList(), a, sz, tuiItemState(),
               {.icon = o.leadingIcon,
                .label = o.headline,
                .supporting = o.supporting,
                .trailing = o.trailingText,
                .trailingIcon = o.trailingIcon,
                .selected = o.selected});
    return clicked;
}

ImVec2 TerminalSkin::expanderSize(std::string_view supporting, float width) const {
    return {tuiItemWidth(width, tuiCols(40)), supporting.empty() ? tuiH : 2.0f * tuiH};
}

bool TerminalSkin::expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                            float width) const {
    const ImVec2 sz = expanderSize(supporting, width), a = tuiSnap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(id, sz);
    if (clicked) *open = !*open;
    const TuiState st = tuiItemState();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tuiDrawRow(dl, a, sz, st, {.label = title, .supporting = supporting, .iconSlot = true, .bold = true});
    tuiPut(dl, a.x + tuiW, a.y, tuiInk(st, tuiPlainInk()).mark, *open ? "▾" : "▸");
    return clicked;
}

bool TerminalSkin::menuItem(const char* id, const MenuItemOptions& o) const {
    if (o.checkable) widgets::noteMenuCheck();
    const bool lead = showsIcon(o.icon) || o.reserveIcon || o.checkable || widgets::menuHasChecks();
    const float textW = std::max(tuiText(o.label), tuiText(o.subText));
    const float natural = tuiCols(2) + (lead ? tuiCols(2) : 0.0f) + textW +
                          (o.shortcut.empty() ? 0.0f : tuiCols(2) + tuiText(o.shortcut));
    const ImVec2 a = tuiSnap(ImGui::GetCursorScreenPos());
    const ImVec2 sz{tuiFit(layout::claimWidth(natural)), o.subText.empty() ? tuiH : 2.0f * tuiH};
    // ImGui's Selectable closes the menu; its own drawing is hidden.
    for (const ImGuiCol c : {ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_NavCursor})
        ImGui::PushStyleColor(c, tuiNone.vec4());
    const bool clicked = ImGui::Selectable(
        id, o.selected, o.closeOnClick ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_NoAutoClosePopups, sz);
    ImGui::PopStyleColor(4);
    const TuiState st = tuiItemState();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool check = o.checkable && o.checked;
    tuiDrawRow(dl, a, sz, st,
               {.icon = check ? std::string_view{} : o.icon,
                .label = o.label,
                .supporting = o.subText,
                .trailing = o.shortcut,
                .iconSlot = lead,
                .selected = o.selected});
    if (check) tuiPut(dl, a.x + tuiW, a.y, tuiInk(st, tuiPlainInk()).mark, "✓");
    return clicked;
}

bool TerminalSkin::beginMenu(const char* label, float minWidth) const {
    ImGuiWindow* parent = ImGui::GetCurrentWindow();
    if (parent->DC.MenuBarAppending) { // a title in a menu bar, as ImGui draws it
        tuiPushMenuStyle();
        const bool open = ImGui::BeginMenu(widgets::imguiLabel(label).c_str());
        if (open) windows::note(); // the menu's window, the element's
        tuiPopMenuStyle();
        if (open) tuiBeginMenuRows(minWidth);
        return open;
    }
    // A submenu's row, drawn here over ImGui's item: that one has no indent, and a triangle for an arrow.
    const std::string_view text = widgets::visibleLabel(label);
    const bool lead = widgets::menuHasChecks();
    const ImVec2 at = ImGui::GetCursorScreenPos(), a = tuiSnap(at);
    const float w = tuiFit(layout::claimWidth(tuiCols(5) + (lead ? tuiCols(2) : 0.0f) + tuiText(text)));
    const float maxX = std::max(parent->DC.CursorMaxPos.x, at.x + w);
    tuiPushMenuStyle();
    constexpr std::array hidden{ImGuiCol_Text, ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive,
                                ImGuiCol_NavCursor};
    for (const ImGuiCol c : hidden)
        ImGui::PushStyleColor(c, tuiNone.vec4());
    const bool open = ImGui::BeginMenu(widgets::imguiLabel(label).c_str());
    ImGui::PopStyleColor(static_cast<int>(hidden.size()));
    tuiPopMenuStyle();
    if (open) windows::note(); // the submenu's window, the element's
    const TuiState st = open ? TuiState{.hovered = true} : tuiItemState();
    tuiDrawRow(parent->DrawList, a, {w, tuiH}, st, {.label = text, .trailing = "▸", .iconSlot = lead});
    parent->DC.CursorPos.y = at.y + tuiH;
    parent->DC.CursorMaxPos.x = maxX; // not as wide as ImGui's hidden row
    if (open) tuiBeginMenuRows(minWidth);
    return open;
}
void TerminalSkin::endMenu() const {
    tuiEndMenuRows();
    ImGui::EndMenu();
}

bool TerminalSkin::beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const {
    const float width = tuiFit(minWidth);
    const widgets::AnchoredPopup popup =
        widgets::placeAnchoredPopup(popupId, tuiSnap(a), tuiSnap(b), width, 0.0f, widgets::noPopupShadow);
    ImGui::SetNextWindowSizeConstraints({width, 0.0f}, {draw::hugeExtent, 10.0f * tuiH});
    tuiPushMenuStyle();
    const bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the menu's window, the element's
    tuiPopMenuStyle();
    widgets::trackAnchoredPopup(popup, open);
    if (open) tuiBeginMenuRows(width);
    return open;
}

void TerminalSkin::endAnchoredMenu() const {
    tuiEndMenuRows();
    ImGui::EndPopup();
}

// ---------------------------------------------------------------- navigation

ImVec2 TerminalSkin::tabsSize(const std::vector<TabInfo>& items, bool, float width) const {
    if (items.empty()) return {0.0f, 0.0f};
    float natural = 0.0f;
    for (const TabInfo& t : items)
        natural += tuiTabWidth(t);
    return {tuiItemWidth(width, natural), tuiTabsHeight()};
}

bool TerminalSkin::tabs(const char* id, const std::vector<TabInfo>& items, int* current, bool secondary,
                        float width) const {
    if (items.empty()) return false;
    const Scheme& s = widgets::scheme();
    const ImVec2 size = tabsSize(items, secondary, width), p = ImGui::GetCursorScreenPos(), a = tuiSnap(p);
    const float end = a.x + size.x;
    float natural = 0.0f;
    for (const TabInfo& t : items)
        natural += tuiTabWidth(t);
    // Their own widths, at the start; the same share each when they don't fit.
    const float share = natural > size.x ? tuiFit(size.x / static_cast<float>(items.size())) : 0.0f;
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tuiPut(dl, a.x, a.y + tuiH, s.outlineVariant, tuiRepeat("─", tuiCount(size.x)));
    bool changed = false;
    float x = a.x;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const TabInfo& t = items[static_cast<std::size_t>(i)];
        const float w = std::min(share > 0.0f ? share : tuiTabWidth(t), end - x);
        if (w < tuiW) break;
        ImGui::SetCursorScreenPos({x - a.x + p.x, p.y});
        ImGui::PushID(i);
        if (widgets::navButton("##tab", {w, tuiH}) && *current != i) {
            *current = i;
            changed = true;
        }
        const TuiState st = tuiItemState();
        ImGui::PopID();
        const bool on = i == *current;
        const TuiInk ink = tuiInk(st, on ? TuiInk{tuiNone, s.primary, s.primary, s.primary}
                                         : TuiInk{tuiNone, s.onSurfaceVariant, s.onSurfaceVariant, s.outline});
        tuiFill(dl, {x, a.y}, {x + w, a.y + tuiH}, ink.bg);
        const float iconW = showsIcon(t.icon) ? tuiCols(2) : 0.0f;
        const TextStyle style = on ? tuiBold : tuiPlain;
        const std::string shown = draw::fitText(style, t.label, std::max(0.0f, w - iconW - tuiW));
        const float at = x + tuiCenter(w, iconW + tuiText(shown, style));
        if (iconW > 0.0f) tuiIcon(dl, at, a.y, ink.mark, t.icon);
        tuiPut(dl, at + iconW, a.y, ink.fg, shown, style);
        if (on) tuiPut(dl, x, a.y + tuiH, st.disabled ? tuiDim() : s.primary, tuiRepeat("━", tuiCount(w)));
        x += w;
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(size);
    return changed;
}

ImVec2 TerminalSkin::navigationItemSize(float width) const { return {tuiItemWidth(width, tuiCols(30)), tuiH}; }

bool TerminalSkin::navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                  std::string_view badge, float width) const {
    const ImVec2 sz = navigationItemSize(width), a = tuiSnap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(id, sz);
    tuiDrawRow(ImGui::GetWindowDrawList(), a, sz, tuiItemState(),
               {.icon = iconName, .label = label, .trailing = badge, .selected = selected});
    return clicked;
}

// A bar's and a rail's destinations are given their width: the same row.
bool TerminalSkin::navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                     std::string_view badge, float width) const {
    return navigationItem(id, iconName, label, selected, badge, std::max(tuiW, width));
}
ImVec2 TerminalSkin::navigationBarItemSize(float width) const { return {tuiFit(width), tuiH}; }
ImVec2 TerminalSkin::navigationBarSize(float width) const { return {tuiFit(width), tuiH}; }
bool TerminalSkin::navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                      std::string_view badge, float width) const {
    return navigationItem(id, iconName, label, selected, badge, std::max(tuiW, width));
}
ImVec2 TerminalSkin::navigationRailItemSize(float width) const { return {tuiFit(width), tuiH}; }
ImVec2 TerminalSkin::navigationRailItemSize(float width, std::string_view) const { return {tuiFit(width), tuiH}; }

// ---------------------------------------------------------------- containers and messages

ImVec2 TerminalSkin::cardSize(float width, float padding, float height, float contentHeight) const {
    return widgets::cardSize(tuiItemWidth(width, tuiCols(40)), tuiCardPadding(padding),
                             height > 0.0f ? tuiRows(height) : 0.0f, contentHeight);
}

bool TerminalSkin::beginCard(const char* id, CardVariant variant, float width, float padding, float height,
                             std::optional<Color> color, float) const {
    const Scheme& s = widgets::scheme();
    const Color fill = color.value_or(variant == CardVariant::Filled     ? s.surfaceContainerHigh
                                      : variant == CardVariant::Elevated ? s.surfaceContainerLow
                                                                         : widgets::surfaceColor());
    const bool shown = widgets::beginCard(
        id, {.fill = tuiNone, .rounding = 0.0f, .border = tuiNone, .borderSize = 0.0f},
        tuiItemWidth(width, tuiCols(40)), tuiCardPadding(padding), height > 0.0f ? tuiRows(height) : 0.0f);
    // Its fill is drawn here, on cells; what is inside still stands on it.
    widgets::popSurface();
    widgets::pushSurface(fill);
    if (!shown) return false;
    const ImVec2 a = tuiSnap(ImGui::GetWindowPos()), size = ImGui::GetWindowSize();
    const ImVec2 b{a.x + tuiFit(size.x), a.y + tuiRows(size.y)};
    // In the card's own window, past what ImGui clips its content to, but no further than its parent shows. Not its
    // outer rect: one that starts within a cell (a Row's odd share) is drawn half a cell further.
    const ImRect clip = ImGui::GetCurrentWindow()->ParentWindow->ClipRect;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(clip.Min, clip.Max, false);
    tuiFill(dl, a, b, fill);
    // A filled one is a block of its color, the others a box.
    if (variant != CardVariant::Filled) tuiBorder(dl, a, b, s.outline);
    dl->PopClipRect();
    return true;
}

void TerminalSkin::endCard() const { widgets::endCard(); }

bool TerminalSkin::beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) const {
    const Scheme& s = widgets::scheme();
    // The border, a blank row (two columns) and the content.
    const ImVec2 pad{tuiCols(3), 2.0f * tuiH};
    ImGui::PushStyleColor(ImGuiCol_PopupBg, tuiNone.vec4()); // drawn below, on cells
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, s.scrim.withAlpha(0.5f).vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    const float most = tuiFit(ImGui::GetMainViewport()->WorkSize.x - tuiCols(4));
    const float minW = std::min(most, width > 0.0f ? tuiFit(width) : tuiCols(36));
    const float maxW = std::min(most, width > 0.0f ? tuiFit(width) : tuiCols(70));
    const bool shown = widgets::beginModal(title, open, minW, maxW);
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
    if (!shown || widgets::closeModalOnRequest(open)) return false;

    const auto [a, b] = tuiSnapWindow();
    // The title is in the border, so the shared header draws none; the dialog is still as wide as it needs.
    widgets::beginDialogContent("", {},
                                {.surface = s.surfaceContainer,
                                 .minW = minW,
                                 .maxW = maxW,
                                 .padding = pad.x,
                                 .titleColor = s.primary,
                                 .heroColor = s.primary});
    const bool icon = showsIcon(heroIcon);
    std::string text{widgets::visibleLabel(title)};
    if (icon) text.insert(0, "  ");
    if (!text.empty()) layout::claimWidth(tuiText(text, tuiBold));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(a, b, false);
    tuiFill(dl, a, b, s.surfaceContainer);
    tuiBorder(dl, a, b, s.primary, text, s.primary);
    if (icon) tuiIcon(dl, a.x + tuiCols(3), a.y, s.primary, heroIcon);
    dl->PopClipRect();
    return true;
}

void TerminalSkin::endDialog() const { widgets::endDialog(); }

SnackbarResult TerminalSkin::snackbar(const SnackbarContent& content, float t) const {
    SnackbarResult result;
    if (t <= 0.001f) return result;
    const Scheme& s = widgets::scheme();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    // "▌ message    Action  ×": a status line across the window, as a narrow one leaves ends of the row under it.
    const float actionW = content.action.empty() ? 0.0f : tuiText(content.action, tuiBold) + tuiCols(2);
    const float right = actionW + tuiW + (content.closeIcon ? iconButtonSize().x : 0.0f);
    const float width = std::max(tuiCols(24), tuiFit(vp->WorkSize.x - tuiCols(4)));
    const float room = std::max(tuiCols(4), width - right - tuiCols(4));
    std::vector<std::string_view> lines = widgets::snackbarLines(content.message, room, tuiPlain);
    if (!content.body.empty())
        std::ranges::copy(widgets::snackbarLines(content.body, room, tuiPlain), std::back_inserter(lines));
    const float h = static_cast<float>(lines.size()) * tuiH;
    // Over the last row but one, where an app has its key hints.
    const ImVec2 a = tuiSnap({vp->WorkPos.x + tuiCenter(vp->WorkSize.x, width), layout::overlayBottom() - h - tuiH});
    ImGui::SetNextWindowPos(a, ImGuiCond_Always);
    ImGui::SetNextWindowSize({width, h});
    const Color accent = content.intent == ToastIntent::Error ? s.error : s.primary;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, s.surfaceContainerHighest.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const auto windowName = widgets::scopedWindowId("snackbar");
    ImGui::Begin(windowName.data(), nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking);
    windows::note(); // the snackbar's window, the element's
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
    widgets::pushSurface(s.surfaceContainerHighest);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    result.bar = {a.x, a.y, width, h};
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const float y = a.y + static_cast<float>(i) * tuiH;
        tuiPut(dl, a.x, y, accent, "▌");
        tuiPut(dl, a.x + tuiCols(2), y, s.onSurface, lines[i]);
    }
    float x = a.x + width - right;
    if (!content.action.empty()) {
        ImGui::SetCursorScreenPos({x, a.y});
        result.acted = widgets::navButton("###snack_action", {actionW, tuiH});
        result.action = {x, a.y, actionW, tuiH};
        const TuiInk ink = tuiInk(tuiItemState(), tuiButtonInk(ButtonVariant::Filled));
        tuiFill(dl, {x, a.y}, {x + actionW, a.y + tuiH}, ink.bg);
        tuiPut(dl, x + tuiW, a.y, ink.fg, content.action, tuiBold);
    }
    if (content.closeIcon) {
        x += actionW;
        ImGui::SetCursorScreenPos({x, a.y});
        result.closed = iconButton("##snack_close", "close", IconButtonVariant::Standard, false, false, {});
        result.close = {x, a.y, iconButtonSize().x, tuiH};
    }
    widgets::popSurface();
    ImGui::End();
    return result;
}

void TerminalSkin::tooltip(std::string_view s, TooltipAppearance) const {
    // As Material's: not inside an inert scope, and the frames until the delay has passed are asked for.
    if (widgets::inertDepth() != 0 || s.empty()) return;
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) requestFrameAfter(0.1);
        return;
    }
    const Scheme& c = widgets::scheme();
    const ImVec2 text = text::textBlockSize(s, tuiPlain);
    const ImVec2 size{text.x + tuiCols(2), tuiRows(text.y)};
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const ImGuiViewport* vp = ImGui::GetWindowViewport();
    const float left = vp->WorkPos.x, right = vp->WorkPos.x + vp->WorkSize.x;
    // Under its element; over it on the last rows.
    const bool under = max.y + size.y <= vp->WorkPos.y + vp->WorkSize.y;
    const float x = std::clamp((min.x + max.x - size.x) * 0.5f, left, std::max(left, right - size.x));
    ImGui::SetNextWindowPos(tuiSnap({x, under ? max.y : min.y - size.y}), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, c.inverseSurface.vec4());
    ImGui::PushStyleColor(ImGuiCol_Text, c.inverseOnSurface.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {tuiW, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    ImGui::BeginTooltip();
    text::textBlock(s, tuiPlain);
    ImGui::EndTooltip();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

// ---------------------------------------------------------------- dividers

ImVec2 TerminalSkin::dividerSize(float width) const { return {width, tuiH}; }

void TerminalSkin::divider(float insetStart, float insetEnd, float width) const {
    const ImVec2 a = tuiSnap(ImGui::GetCursorScreenPos());
    const float w = width > 0.0f ? width : layout::itemWidth(-1.0f, 0.0f);
    ImGui::Dummy(dividerSize(w));
    const int from = tuiCount(dp(insetStart)), to = tuiCount(w - dp(insetEnd));
    tuiPut(ImGui::GetWindowDrawList(), a.x + tuiCols(from), a.y, widgets::scheme().outlineVariant,
           tuiRepeat("─", to - from));
}

ImVec2 TerminalSkin::verticalDividerSize(float height) const { return {tuiW, tuiRows(height)}; }

void TerminalSkin::verticalDivider(float insetTop, float insetBottom, float height) const {
    const ImVec2 sz = verticalDividerSize(height), a = tuiSnap(ImGui::GetCursorScreenPos());
    ImGui::Dummy(sz);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (float y = std::round(dp(insetTop) / tuiH) * tuiH; y < sz.y - dp(insetBottom) - 1.0f; y += tuiH)
        tuiPut(dl, a.x, a.y + y, widgets::scheme().outlineVariant, "│");
}

// ---------------------------------------------------------------- chrome

TerminalSkin::WindowChrome TerminalSkin::windowChrome() const {
    const Scheme& s = widgets::scheme();
    return {.background = s.surfaceContainerLow,
            .titleBar = s.surfaceContainerHigh,
            .titleBarActive = s.primaryContainer,
            .border = s.outline,
            .borderSize = 0.0f};
}

TerminalSkin::TopAppBarChrome TerminalSkin::topAppBarChrome(TopAppBarVariant) const {
    const Scheme& s = widgets::scheme();
    return {.rowHeight = tuiH,
            .height = tuiH,
            .background = s.surfaceContainerHigh,
            .scrolledBackground = s.surfaceContainerHigh,
            .title = s.onSurface};
}

TerminalSkin::SnackbarTiming TerminalSkin::snackbarTiming() const {
    return {.enterSeconds = 0.01, .exitSeconds = 0.01}; // there is no part of a row to slide by
}

TerminalSkin::DialogActionsChrome TerminalSkin::dialogActionsChrome() const {
    return {.gap = tuiH, .spacing = tuiCols(2), .divider = tuiNone, .dividerSize = 0.0f};
}

TerminalSkin::TitleBarChrome TerminalSkin::titleBarChrome() const {
    return {.height = tuiH, .padding = tuiW, .button = iconButtonSize(), .buttonGap = 0.0f, .buttonInset = 0.0f};
}

bool TerminalSkin::captionButton(const char* id, CaptionButton kind, ImVec2, bool active) const {
    const std::string_view icon = kind == CaptionButton::Minimize   ? "remove"
                                  : kind == CaptionButton::Maximize ? "crop_square"
                                  : kind == CaptionButton::Restore  ? "filter_none"
                                                                    : "close";
    return iconButton(id, icon, IconButtonVariant::Standard, false, false,
                      active ? std::nullopt : std::optional<Color>{tuiDim()});
}

// ---------------------------------------------------------------- the design

Design design() {
    Design d = material::design();
    d.label = "Terminal";
    d.mode = DesignMode::Dark;
    d.both.seed = "#7AA2F7";
    d.dark.roles = {
        {"surface", "#16181E"},
        {"surfaceDim", "#101217"},
        {"surfaceBright", "#333946"},
        {"surfaceContainerLowest", "#101217"},
        {"surfaceContainerLow", "#1A1D24"},
        {"surfaceContainer", "#1F232B"},
        {"surfaceContainerHigh", "#272C36"},
        {"surfaceContainerHighest", "#323845"},
        {"onSurface", "#D5DAE5"},
        {"onSurfaceVariant", "#97A0B2"},
        {"outline", "#69738A"},
        {"outlineVariant", "#434B5C"},
        {"primary", "#7AA2F7"},
        {"onPrimary", "#10131A"},
        {"primaryContainer", "#2C3E6B"},
        {"onPrimaryContainer", "#DCE6FF"},
        {"secondaryContainer", "#2B3342"},
        {"onSecondaryContainer", "#D5DAE5"},
        {"error", "#F7768E"},
        {"onError", "#1B0D11"},
        {"inverseSurface", "#D5DAE5"},
        {"inverseOnSurface", "#16181E"},
        {"scrim", "#000000"},
    };
    d.light.roles = {
        {"surface", "#F4F5F8"},
        {"surfaceDim", "#DDE0E7"},
        {"surfaceBright", "#FFFFFF"},
        {"surfaceContainerLowest", "#FFFFFF"},
        {"surfaceContainerLow", "#ECEEF3"},
        {"surfaceContainer", "#E6E9F0"},
        {"surfaceContainerHigh", "#DDE1EA"},
        {"surfaceContainerHighest", "#CFD5E1"},
        {"onSurface", "#232734"},
        {"onSurfaceVariant", "#565E70"},
        {"outline", "#7C8599"},
        {"outlineVariant", "#B4BBCA"},
        {"primary", "#2B58B8"},
        {"onPrimary", "#FFFFFF"},
        {"primaryContainer", "#BDCFF8"},
        {"onPrimaryContainer", "#152348"},
        {"secondaryContainer", "#D3DBEB"},
        {"onSecondaryContainer", "#232734"},
        {"error", "#B32046"},
        {"onError", "#FFFFFF"},
        {"inverseSurface", "#2E3444"},
        {"inverseOnSurface", "#F4F5F8"},
        {"scrim", "#000000"},
    };
    // A press that spreads would be cells changing one after the other.
    d.both.tokens = {{.name = "ripple", .value = false}};
    d.shape = Theme::Shape{.extraSmall = 0, .small = 0, .medium = 0, .large = 0, .extraLarge = 0};
    d.spacing = 16.0f;
    d.tokens = [](const Theme& t) {
        SkinTokens k = material::tokens();
        k.controlHeight = k.compactHeight = k.iconSize = tuiH;
        k.paddingX = k.gap = tuiW;
        k.controlRadius = k.overlayRadius = 0.0f;
        k.strokeWidth = k.focusStrokeWidth = k.focusOffset = 0.0f;
        k.inputUnderline = false;
        k.inputUnderlineWidth = 0.0f;
        return schemeTokenColors(k, t.scheme);
    };
    for (TextStyleInfo& s : d.typeScale) {
        const bool heading =
            s.name.starts_with("title") || s.name.starts_with("headline") || s.name.starts_with("display");
        s.size = s.lineHeight = tuiH;
        s.weight = heading ? Weight::Medium : Weight::Regular;
    }
    d.imguiStyle = [](const Theme& t, ImGuiStyle& st) {
        material::applyImGuiStyle(t, st);
        st.WindowPadding = {tuiCols(2), tuiH};
        st.FramePadding = {tuiW, 0.0f};
        st.ItemSpacing = {tuiCols(2), tuiH};
        st.ItemInnerSpacing = {tuiW, 0.0f};
        st.CellPadding = {tuiW, 0.0f};
        st.IndentSpacing = tuiCols(2);
        st.SeparatorTextPadding = {tuiCols(2), 0.0f};
        st.ScrollbarSize = tuiW;
        st.ScrollbarPadding = 0.0f;
        st.GrabMinSize = tuiH;
        // ImGui's smallest window is 32 x 32: two rows. Its size of an overlay is one row at least.
        st.WindowMinSize = {tuiCols(4), tuiH};
        st.DisplaySafeAreaPadding = {0.0f, 0.0f};
        st.WindowRounding = st.ChildRounding = st.FrameRounding = st.PopupRounding = 0.0f;
        st.ScrollbarRounding = st.GrabRounding = st.TabRounding = 0.0f;
        st.WindowBorderSize = st.ChildBorderSize = st.PopupBorderSize = st.FrameBorderSize = 0.0f;
        st.TabBorderSize = st.TabBarBorderSize = 0.0f;
        // Whole shapes: no translucent fringe beside the cells they cover.
        st.AntiAliasedFill = st.AntiAliasedLines = false;
        st.Colors[ImGuiCol_ScrollbarBg] = t.scheme.surfaceContainer.vec4();
        st.Colors[ImGuiCol_InputTextCursor] = t.scheme.onSurface.vec4();
    };
    return d;
}

} // namespace imlui::terminal
