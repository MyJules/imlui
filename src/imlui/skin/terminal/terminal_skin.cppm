// "terminal": the skin that measures and draws in character cells (docs/terminal.md, "Cells"). Every size is whole
// cells, and every mark (a border, a check, a track) is text: the renderer takes a fill only as the background of the
// cells whose center it covers. What is drawn is snapped to the cells, so a control the layout put between two rows (a
// container that centers it, a view scrolled by pixels) still draws as whole rows.
//
// The states read the same on every control, a terminal app being used by keyboard first: the bright accent block is
// the keyboard focus and nothing else (at rest the accent only colors text and marks), a pressed control is reversed,
// a hovered one a step lighter.
//
// What it doesn't draw itself is Material's (the modal drawer's and the bottom sheet's frames, the refresh indicator).
export module imlui.skin.terminal.terminal_skin;

import std;
import imgui;
import imlui;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.skin.material;
import imlui.skin.terminal.tui;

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
                const ValueFormat& valueFormat) const override;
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

    ListItemResult listItem(const char* id, const imlui::ListItemOptions& o) const override;
    [[nodiscard]] ImVec2 listItemSize(const imlui::ListItemOptions& o) const override;
    bool expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                  float width) const override;
    [[nodiscard]] ImVec2 expanderSize(std::string_view supporting, float width) const override;
    bool menuItem(const char* id, const imlui::MenuItemOptions& o) const override;
    bool beginMenu(const char* label, float minWidth) const override;
    imlui::SplitMenuResult beginSplitMenu(const char* label, float minWidth) const override;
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

    bool beginCard(const char* id, imlui::CardVariant variant, float width, const imlui::Insets& padding, float height,
                   std::optional<imlui::Color> color, float rounding) const override;
    void endCard() const override;
    [[nodiscard]] ImVec2 cardSize(float width, const imlui::Insets& padding, float height,
                                  float contentHeight) const override;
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

/// The rows the tabs header draws: the labels and the line under them.
constexpr float tuiTabsDrawn = 2.0f * tui::cellH;
/// The header's item: the TabBar element puts an item spacing, 8dp and another spacing between it and the tab
/// (src/imlui/ui/elements/tab_bar.cppm), so it is as much shorter than what it draws as it takes for the tab to start
/// on a row, one item spacing below the line.
float tuiTabsHeight() { return std::max(1.0f, tuiTabsDrawn - dp(8.0f) - ImGui::GetStyle().ItemSpacing.y); }
float tuiTabWidth(const TabInfo& t) {
    return tui::textWidth(t.label, tui::bold) + (showsIcon(t.icon) ? tui::cols(2) : 0.0f) + tui::cols(4);
}

/// A card's padding (dp) in whole rows on each side, its border inside it: at least one.
Insets tuiCardPadding(const Insets& padding) {
    const auto side = [](float p) { return std::max(1.0f, std::floor(p / tui::cellH + 0.5f)) * tui::cellH; };
    return {side(padding.left), side(padding.top), side(padding.right), side(padding.bottom)};
}

} // namespace

// ---------------------------------------------------------------- focus and faces

Outset TerminalSkin::drawOutset(ControlKind kind) const {
    if (kind == ControlKind::Tabs) return {.bottom = tuiTabsDrawn - tuiTabsHeight()};
    return {};
}

void TerminalSkin::focusRing(ImDrawList* dl, ImVec2 a, ImVec2 b, float) const {
    // Over an element's own content: the accent through it.
    tui::fill(dl, tui::snap(a), tui::snap(b), widgets::scheme().primary.withAlpha(0.45f));
}

void TerminalSkin::scrollFocus(ImDrawList* dl, ImVec2 a, ImVec2 b) const {
    // A bar down each side, in the columns next to the view where there are any: what it shows is drawn over this.
    const ImVec2 from = tui::snap(a), to = tui::snap(b);
    const float left = from.x - tui::cellW >= dl->GetClipRectMin().x ? from.x - tui::cellW : from.x;
    const float right = to.x + tui::cellW <= dl->GetClipRectMax().x ? to.x : to.x - tui::cellW;
    for (float y = from.y; y < to.y; y += tui::cellH) {
        tui::put(dl, left, y, widgets::scheme().primary, "▌");
        tui::put(dl, right, y, widgets::scheme().primary, "▐");
    }
}

Color TerminalSkin::buttonFace(ImDrawList* dl, ImVec2 a, ImVec2 b, const ButtonFace& face) const {
    const tui::Ink ink = tui::inkIn(
        {.hovered = face.hovered, .pressed = face.pressed, .disabled = face.disabled, .focused = face.focused},
        tui::buttonInk(face.variant));
    tui::fill(dl, tui::snap(a), tui::snap(b), ink.bg);
    return ink.fg;
}

// ---------------------------------------------------------------- buttons

ImVec2 TerminalSkin::buttonSize(const char* label, ButtonVariant variant, ImVec2 size,
                                std::string_view iconName) const {
    const std::string_view text = widgets::visibleLabel(label);
    const float iconW = !showsIcon(iconName) ? 0.0f : text.empty() ? tui::cellW : tui::cols(2);
    const float pad = variant == ButtonVariant::Text || text.empty() ? tui::cols(2) : tui::cols(4);
    return {tui::itemWidth(size.x, tui::textWidth(text, tui::bold) + iconW + pad),
            size.y > 0.0f ? tui::rows(size.y) : tui::cellH};
}

bool TerminalSkin::button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const {
    const ImVec2 sz = buttonSize(label, variant, size, iconName);
    const ImVec2 a = tui::snap(ImGui::GetCursorScreenPos()), b{a.x + sz.x, a.y + sz.y};
    const bool clicked = widgets::navButton(label, sz);
    const tui::Ink ink = tui::inkIn(tui::itemState(), tui::buttonInk(variant));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, b, ink.bg);
    const std::string_view text = widgets::visibleLabel(label);
    const float iconW = !showsIcon(iconName) ? 0.0f : text.empty() ? tui::cellW : tui::cols(2);
    const float y = a.y + std::floor((sz.y / tui::cellH - 1.0f) * 0.5f) * tui::cellH;
    if (variant == ButtonVariant::Outlined) { // "[ Label ]"
        tui::put(dl, a.x, y, ink.mark, "[");
        tui::put(dl, b.x - tui::cellW, y, ink.mark, "]");
    }
    const std::string shown = draw::fitText(tui::bold, text, sz.x - tui::cols(2) - iconW);
    const float x = a.x + tui::center(sz.x, iconW + tui::textWidth(shown, tui::bold));
    if (iconW > 0.0f) tui::putIcon(dl, x, y, ink.mark, iconName);
    tui::put(dl, x + iconW, y, ink.fg, shown, tui::bold);
    return clicked;
}

ImVec2 TerminalSkin::iconButtonSize() const { return {tui::cols(3), tui::cellH}; }

bool TerminalSkin::iconButton(const char* id, std::string_view iconName, IconButtonVariant variant, bool toggle,
                              bool selected, std::optional<Color> tint) const {
    const ImVec2 sz = iconButtonSize(), a = tui::snap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(id, sz);
    const Scheme& s = widgets::scheme();
    tui::Ink rest = tui::plainInk();
    if (variant == IconButtonVariant::Filled) rest = tui::buttonInk(ButtonVariant::Filled);
    if (variant == IconButtonVariant::Tonal) rest = tui::buttonInk(ButtonVariant::Tonal);
    if (variant == IconButtonVariant::Standard) rest.mark = s.onSurfaceVariant;
    if (toggle && selected) rest = {s.secondaryContainer, s.primary, s.primary, s.primary};
    if (tint) rest.mark = *tint;
    const tui::Ink ink = tui::inkIn(tui::itemState(), rest);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, {a.x + sz.x, a.y + sz.y}, ink.bg);
    if (variant == IconButtonVariant::Outlined) {
        tui::put(dl, a.x, a.y, ink.quiet, "[");
        tui::put(dl, a.x + tui::cols(2), a.y, ink.quiet, "]");
    }
    tui::putIcon(dl, a.x + tui::cellW, a.y, ink.mark, iconName);
    return clicked;
}

// ---------------------------------------------------------------- selection controls

ImVec2 TerminalSkin::checkboxSize(const char* label) const { return tui::markSize(label, 3); }

bool TerminalSkin::checkbox(const char* label, bool* v, bool mixed) const {
    const ImVec2 sz = checkboxSize(label), a = tui::snap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(label, sz);
    if (clicked) {
        *v = !*v;
        mixed = false;
    }
    const tui::Ink ink = tui::inkIn(tui::itemState(), tui::plainInk());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, {a.x + sz.x, a.y + sz.y}, ink.bg);
    if (*v || mixed)
        tui::put(dl, a.x, a.y, ink.mark, mixed ? "[-]" : "[x]", tui::bold);
    else
        tui::put(dl, a.x, a.y, ink.quiet, "[ ]");
    tui::put(dl, a.x + tui::cols(4), a.y, ink.fg, widgets::visibleLabel(label));
    return clicked;
}

ImVec2 TerminalSkin::radioSize(const char* label) const { return tui::markSize(label, 3); }

bool TerminalSkin::radio(const char* label, bool selected) const {
    const ImVec2 sz = radioSize(label), a = tui::snap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(label, sz);
    const tui::Ink ink = tui::inkIn(tui::itemState(), tui::plainInk());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, {a.x + sz.x, a.y + sz.y}, ink.bg);
    tui::put(dl, a.x, a.y, selected ? ink.mark : ink.quiet, selected ? "(•)" : "( )");
    tui::put(dl, a.x + tui::cols(4), a.y, ink.fg, widgets::visibleLabel(label));
    return clicked;
}

ImVec2 TerminalSkin::switchSize(const char* label) const { return tui::markSize(label, 4); }

bool TerminalSkin::switchToggle(const char* label, bool* v, bool) const {
    const ImVec2 sz = switchSize(label), a = tui::snap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(label, sz);
    if (clicked) *v = !*v;
    const tui::Ink ink = tui::inkIn(tui::itemState(), tui::plainInk());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, {a.x + sz.x, a.y + sz.y}, ink.bg);
    tui::put(dl, a.x, a.y, *v ? ink.mark : ink.quiet, *v ? "━━━●" : "●───");
    tui::put(dl, a.x + tui::cols(5), a.y, ink.fg, widgets::visibleLabel(label));
    return clicked;
}

ImVec2 TerminalSkin::chipSize(const char* label, bool, ChipVariant variant, std::string_view leadingIcon,
                              bool dismissible) const {
    // A filter chip keeps its check's room, so it doesn't change its width when it is picked.
    const bool lead = variant == ChipVariant::Filter || showsIcon(leadingIcon);
    return {tui::cols(2) + tui::textWidth(widgets::visibleLabel(label)) + (lead ? tui::cols(2) : 0.0f) +
                (dismissible ? tui::cols(2) : 0.0f),
            tui::cellH};
}

ChipResult TerminalSkin::chip(const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon,
                              bool dismissible) const {
    const Scheme& s = widgets::scheme();
    const ImVec2 sz = chipSize(label, selected, variant, leadingIcon, dismissible);
    const ImVec2 p = ImGui::GetCursorScreenPos(), a = tui::snap(p);
    const float dismissW = dismissible ? tui::cols(3) : 0.0f, mainW = sz.x - dismissW;
    ChipResult res;
    if (dismissible) ImGui::BeginGroup();
    res.clicked = widgets::navButton(label, {mainW, sz.y});
    const tui::Ink rest = selected && variant != ChipVariant::Assist
                              ? tui::pickedInk()
                              : tui::Ink{s.surfaceContainerHigh, s.onSurface, s.onSurfaceVariant, s.onSurfaceVariant};
    const tui::Ink ink = tui::inkIn(tui::itemState(), rest);
    if (dismissible && widgets::dismissKeyPressed()) res.dismissed = true;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, {a.x + mainW, a.y + sz.y}, ink.bg);
    const float x = a.x + tui::cellW;
    if (variant == ChipVariant::Filter && selected)
        tui::put(dl, x, a.y, ink.mark, "✓");
    else if (showsIcon(leadingIcon))
        tui::putIcon(dl, x, a.y, ink.mark, leadingIcon);
    const bool lead = variant == ChipVariant::Filter || showsIcon(leadingIcon);
    tui::put(dl, lead ? x + tui::cols(2) : x, a.y, ink.fg, widgets::visibleLabel(label));
    if (dismissible) {
        ImGui::SetCursorScreenPos({p.x + mainW, p.y});
        ImGui::PushID(label);
        if (widgets::navButton("##dismiss", {dismissW, sz.y})) res.dismissed = true;
        ImGui::PopID();
        const tui::Ink cross = tui::inkIn(tui::itemState(), rest);
        tui::fill(dl, {a.x + mainW, a.y}, {a.x + sz.x, a.y + sz.y}, cross.bg);
        tui::put(dl, a.x + mainW + tui::cellW, a.y, cross.fg, "×");
        ImGui::EndGroup();
    }
    return res;
}

ImVec2 TerminalSkin::segmentedSize(const std::vector<std::string>& items, float width) const {
    if (items.empty()) return {0.0f, 0.0f};
    float widest = 0.0f;
    for (const std::string& i : items)
        widest = std::max(widest, tui::textWidth(i, tui::bold));
    return {tui::itemWidth(width, (widest + tui::cols(4)) * static_cast<float>(items.size())), tui::cellH};
}

bool TerminalSkin::segmented(const char* id, const std::vector<std::string>& items, int* current, float width,
                             const std::vector<std::string>& icons) const {
    if (items.empty()) return false;
    const Scheme& s = widgets::scheme();
    const ImVec2 sz = segmentedSize(items, width), p = ImGui::GetCursorScreenPos(), a = tui::snap(p);
    const int cols = tui::count(sz.x), n = static_cast<int>(items.size());
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool changed = false;
    for (int i = 0; i < n; ++i) {
        const float x0 = tui::cols(cols * i / n), x1 = tui::cols(cols * (i + 1) / n);
        if (x1 <= x0) continue;
        ImGui::SetCursorScreenPos({p.x + x0, p.y});
        ImGui::PushID(i);
        if (widgets::navButton("##segment", {x1 - x0, sz.y}) && *current != i) {
            *current = i;
            changed = true;
        }
        ImGui::PopID();
        const bool on = *current == i;
        const tui::Ink rest =
            on ? tui::pickedInk() : tui::Ink{s.surfaceContainerHigh, s.onSurfaceVariant, s.onSurfaceVariant, s.outline};
        const tui::Ink ink = tui::inkIn(tui::itemState(), rest);
        tui::fill(dl, {a.x + x0, a.y}, {a.x + x1, a.y + sz.y}, ink.bg);
        const auto at = static_cast<std::size_t>(i);
        const bool icon = at < icons.size() && showsIcon(icons[at]);
        const float iconW = icon ? tui::cols(2) : 0.0f;
        const TextStyle style = on ? tui::bold : tui::plain;
        const std::string shown = draw::fitText(style, items[at], x1 - x0 - iconW);
        const float x = a.x + x0 + tui::center(x1 - x0, iconW + tui::textWidth(shown, style));
        if (icon) tui::putIcon(dl, x, a.y, ink.mark, icons[at]);
        tui::put(dl, x + iconW, a.y, ink.fg, shown, style);
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(sz);
    return changed;
}

// ---------------------------------------------------------------- ranges

ImVec2 TerminalSkin::sliderSize(float width) const { return {tui::itemWidth(width, tui::cols(24)), tui::cellH}; }

bool TerminalSkin::slider(const char* id, double* v, double vmin, double vmax, double step, float width,
                          const ValueFormat& format) const {
    const ImVec2 sz = sliderSize(width), a = tui::snap(ImGui::GetCursorScreenPos());
    widgets::navButton(id, sz);
    tui::State st = tui::itemState();
    const std::optional<float> pointerX = widgets::sliderPointerX(st.pressed);
    const widgets::SliderRange range = widgets::sliderRange(vmin, vmax, step);
    const bool keyed = widgets::sliderKeys(v, range);
    // The thumb is a cell: it goes from the first one's center to the last one's.
    const float x0 = a.x + tui::cellW * 0.5f, x1 = a.x + sz.x - tui::cellW * 0.5f;
    const bool changed = (pointerX && widgets::sliderDragTo(v, range, *pointerX, x0, x1)) || keyed;
    const bool showsValue = st.pressed || st.focused;
    // Held, it is being dragged: a step lighter, as hovered, and not reversed.
    st.hovered = st.hovered || st.pressed;
    st.pressed = false;
    const tui::Ink ink = tui::inkIn(st, tui::plainInk());
    const int cols = tui::count(sz.x);
    const int thumb = static_cast<int>(std::lround(widgets::sliderFraction(*v, range) * static_cast<float>(cols - 1)));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, {a.x + sz.x, a.y + sz.y}, ink.bg);
    // The value, while the keyboard or the pointer is on it, in the track's longer side: above, it would cover the
    // label.
    std::string value;
    if (showsValue) value = " " + widgets::sliderLabel(format, *v);
    int left = thumb, right = cols - thumb - 1;
    const int wide = tui::count(tui::textWidth(value));
    const bool atEnd = right >= left;
    int& side = atEnd ? right : left;
    if (wide < side)
        side -= wide;
    else
        value.clear();
    const float x0Track = a.x + tui::cols(thumb - left);
    tui::put(dl, x0Track, a.y, ink.mark, tui::repeat("━", left) + "●");
    tui::put(dl, a.x + tui::cols(thumb + 1), a.y, ink.quiet, tui::repeat("─", right));
    if (!value.empty() && atEnd)
        tui::put(dl, a.x + tui::cols(thumb + 1 + right), a.y, ink.fg, value);
    else if (!value.empty())
        tui::put(dl, a.x, a.y, ink.fg, value.substr(1) + " ");
    return changed;
}

ImVec2 TerminalSkin::progressSize(float width) const { return {tui::itemWidth(width, tui::cols(24)), tui::cellH}; }

void TerminalSkin::progress(float fraction, float width) const {
    const Scheme& s = widgets::scheme();
    const ImVec2 sz = progressSize(width), a = tui::snap(ImGui::GetCursorScreenPos());
    ImGui::Dummy(sz);
    const int cols = tui::count(sz.x);
    const Color fill = widgets::itemDisabled() ? tui::dim() : s.primary;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, {a.x + sz.x, a.y + sz.y}, s.surfaceContainerHighest);
    if (fraction < 0.0f) { // indeterminate: a run of cells going across
        requestFrame();
        const int run = std::max(3, cols / 5);
        const double t = std::fmod(ImGui::GetTime() * 0.5, 1.0);
        const int at = static_cast<int>(t * static_cast<double>(cols + run)) - run;
        const int from = std::max(0, at), to = std::min(cols, at + run);
        tui::put(dl, a.x + tui::cols(from), a.y, fill, tui::repeat("█", to - from));
        return;
    }
    constexpr std::array<std::string_view, 8> part{"", "▏", "▎", "▍", "▌", "▋", "▊", "▉"};
    const int eighths = static_cast<int>(std::lround(std::clamp(fraction, 0.0f, 1.0f) * static_cast<float>(cols * 8)));
    tui::put(dl, a.x, a.y, fill,
             tui::repeat("█", eighths / 8) + std::string{part[static_cast<std::size_t>(eighths % 8)]});
}

ImVec2 TerminalSkin::circularProgressSize(float) const { return {tui::cellW, tui::cellH}; }

void TerminalSkin::circularProgress(float fraction, float diameter, float) const {
    const ImVec2 a = tui::snap(ImGui::GetCursorScreenPos());
    ImGui::Dummy(circularProgressSize(diameter));
    const Color c = widgets::itemDisabled() ? tui::dim() : widgets::scheme().primary;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (fraction < 0.0f) {
        constexpr std::array<std::string_view, 10> spin{"⠋", "⠙", "⠹", "⠸", "⠼", "⠴", "⠦", "⠧", "⠇", "⠏"};
        requestFrameAfter(0.08);
        const auto i = static_cast<std::size_t>(std::fmod(ImGui::GetTime() * 12.0, 10.0));
        tui::put(dl, a.x, a.y, c, spin[std::min(i, spin.size() - 1)]);
        return;
    }
    constexpr std::array<std::string_view, 5> pie{"○", "◔", "◑", "◕", "●"};
    tui::put(dl, a.x, a.y, c, pie[static_cast<std::size_t>(std::lround(std::clamp(fraction, 0.0f, 1.0f) * 4.0f))]);
}

// ---------------------------------------------------------------- fields

ImVec2 TerminalSkin::textFieldSize(const TextFieldOptions& o) const {
    const tui::Field f = tui::textFieldOf(o);
    return {f.w, f.h};
}

TextFieldResult TerminalSkin::textField(const char* id, std::string& value, const TextFieldOptions& o) const {
    const tui::Field f = tui::textFieldOf(o);
    TextFieldResult res;
    ImGui::PushID(id);
    widgets::TextFieldState st = widgets::textFieldState();
    const std::string_view trailing = widgets::textFieldTrailingIcon(o, st.reveal);
    const bool lead = showsIcon(o.leadingIcon), trail = showsIcon(trailing);
    const ImVec2 p = ImGui::GetCursorScreenPos(), at = tui::snap(p);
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
    const tui::Ink ink = tui::drawFieldBox(dl, a, b, st.focused ? tui::FieldFocus::Editing : tui::FieldFocus::None,
                                           widgets::field::containerHovered(frame) && !disabled, o.error, disabled);
    const float inputX = a.x + tui::cols(lead ? 3 : 1);
    const float trailX = b.x - tui::cols(3);
    const float room = std::max(tui::cellW, (trail ? trailX : b.x - tui::cellW) - inputX);
    if (lead) tui::putIcon(dl, a.x + tui::cellW, a.y, ink.quiet, o.leadingIcon);
    ImGui::SetCursorScreenPos({inputX, a.y});
    {
        const tui::InputStyle style{ink};
        if (o.multiline) st.lineAdvance = tui::cellH; // a row a line
        widgets::textFieldInput(st, value, o, {o.multiline ? room : tui::inputWidth(room), f.boxH}, o.placeholder, res);
    }
    if (o.showEnd && !st.active && tui::textWidth(value) > room) {
        tui::fill(dl, {inputX, a.y}, {inputX + room, b.y}, ink.bg);
        tui::put(dl, inputX, a.y, ink.fg, tui::fitEnd(value, room));
    }
    tui::FieldFocus focus = st.active ? tui::FieldFocus::Editing : tui::FieldFocus::None;
    if (!st.active && widgets::focusVisible()) {
        // The arrows reached it, and it isn't typed in yet: as any element's focus, over its text.
        focus = tui::FieldFocus::Focused;
        focusRing(dl, a, b, 0.0f);
    }
    const bool claim = o.opener != FieldOpener::Button && widgets::textFieldContainerClick(st, frame, trail, trailX);
    if (trail) {
        ImGui::SetCursorScreenPos({trailX, a.y});
        widgets::textFieldTrailingButton(st, o, {tui::cols(3), tui::cellH}, res);
        if (ImGui::IsItemHovered() && !st.disabled)
            tui::fill(dl, {trailX, a.y}, {b.x, a.y + tui::cellH}, overlay(ink.bg, ink.fg, 0.16f));
        tui::putIcon(dl, trailX + tui::cellW, a.y, ink.quiet, trailing);
    }
    tui::drawFieldTexts(dl, at, f, o.label, o.field.required, o.supporting, focus, o.error, st.disabled);
    widgets::textFieldClaimHover(claim);
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({f.w, f.h});
    ImGui::EndGroup();
    ImGui::PopID();
    return res;
}

ImVec2 TerminalSkin::spinBoxSize(std::string_view label, float width, bool, const FieldOptions&) const {
    const tui::Field f = tui::fieldOf(width, tui::cols(20), label, {});
    return {f.w, f.h};
}

bool TerminalSkin::spinBox(const char* id, double* v, double vmin, double vmax, double step, int decimals,
                           std::string_view label, float width, bool, const FieldOptions& field) const {
    const tui::Field f = tui::fieldOf(width, tui::cols(20), label, {});
    const ImVec2 p = ImGui::GetCursorScreenPos(), at = tui::snap(p);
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
    const tui::Ink ink =
        tui::drawFieldBox(dl, a, b, widgets::spinBoxFocused() ? tui::FieldFocus::Editing : tui::FieldFocus::None,
                          widgets::field::containerHovered(frame) && !disabled, false, disabled);
    const float buttonsX = b.x - tui::cols(6);
    const double old = *v;
    ImGui::SetCursorScreenPos({a.x + tui::cellW + off.x, a.y + off.y});
    widgets::SpinBoxInput in;
    {
        const tui::InputStyle style{ink};
        in = widgets::spinBoxInput(v, decimals, std::max(tui::cellW, buttonsX - a.x - tui::cols(2)));
    }
    tui::FieldFocus focus = in.active ? tui::FieldFocus::Editing : tui::FieldFocus::None;
    if (!in.active && widgets::focusVisible()) {
        focus = tui::FieldFocus::Focused;
        focusRing(dl, a, {buttonsX, b.y}, 0.0f);
    }
    int steps = 0;
    const auto stepper = [&](const char* name, std::string_view sign, float x, bool atEnd, int by) {
        // Not BeginDisabled(false), which counts on ImGui's disabled stack (widgets::inertOnly()).
        if (atEnd) ImGui::BeginDisabled();
        ImGui::SetCursorScreenPos({x + off.x, a.y + off.y});
        if (widgets::navButton(name, {tui::cols(3), tui::cellH})) steps = by;
        const tui::Ink face = tui::inkIn(tui::itemState(), tui::buttonInk(ButtonVariant::Tonal));
        tui::fill(dl, {x, a.y}, {x + tui::cols(3), b.y}, face.bg);
        tui::put(dl, x + tui::cellW, a.y, face.fg, sign, tui::bold);
        if (atEnd) ImGui::EndDisabled();
    };
    const bool atMin = *v <= vmin, atMax = *v >= vmax;
    stepper("##dec", "-", buttonsX, atMin, -1);
    stepper("##inc", "+", buttonsX + tui::cols(3), atMax, 1);
    const bool changed = widgets::spinBoxApply(v, old, steps, step, vmin, vmax);
    tui::drawFieldTexts(dl, at, f, label, field.required, {}, focus, false, in.disabled);
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({f.w, f.h});
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

ImVec2 TerminalSkin::dropdownSize(const DropdownOptions& o) const {
    const tui::Field f = tui::fieldOf(o.width, tui::cols(30), o.label, o.supporting);
    return {f.w, f.h};
}

bool TerminalSkin::dropdown(const char* id, const std::vector<std::string>& items, int* current,
                            const DropdownOptions& o, const std::vector<std::string>& icons) const {
    const tui::Field f = tui::fieldOf(o.width, tui::cols(30), o.label, o.supporting);
    const ImVec2 p = ImGui::GetCursorScreenPos(), at = tui::snap(p);
    const ImVec2 a{at.x, at.y + f.labelH}, b{a.x + f.w, a.y + f.boxH};
    ImGui::PushID(id);
    ImGui::BeginGroup();
    ImGui::SetCursorScreenPos(a);
    if (widgets::navButton("##field", {f.w, f.boxH})) ImGui::OpenPopup("##menu");
    const tui::State st = tui::itemState();
    const bool open = ImGui::IsPopupOpen("##menu");
    const tui::FieldFocus focus = open         ? tui::FieldFocus::Editing
                                  : st.focused ? tui::FieldFocus::Focused
                                               : tui::FieldFocus::None;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const tui::Ink ink = tui::drawFieldBox(dl, a, b, focus, st.hovered, o.error, st.disabled);
    float x = a.x + tui::cellW;
    if (showsIcon(o.leadingIcon)) {
        tui::putIcon(dl, x, a.y, ink.quiet, o.leadingIcon);
        x += tui::cols(2);
    }
    if (*current >= 0 && *current < static_cast<int>(items.size()))
        tui::putFit(dl, x, a.y, b.x - tui::cols(3) - x, ink.fg, items[static_cast<std::size_t>(*current)]);
    tui::put(dl, b.x - tui::cols(2), a.y, ink.quiet, open ? "▴" : "▾");
    tui::drawFieldTexts(dl, at, f, o.label, o.field.required, o.supporting, focus, o.error, st.disabled);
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
            if (i == *current && ImGui::IsWindowAppearing()) {
                ImGui::SetItemDefaultFocus(); // the arrows go on from it
                ImGui::SetScrollHereY();
            }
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
    return {tui::itemWidth(o.width, tui::cols(40)), o.supporting.empty() ? tui::cellH : 2.0f * tui::cellH};
}

ListItemResult TerminalSkin::listItem(const char* id, const ListItemOptions& o) const {
    const ImVec2 sz = listItemSize(o), p = ImGui::GetCursorScreenPos(), a = tui::snap(p);
    const bool button = o.trailingButton && showsIcon(o.trailingIcon);
    const float buttonW = button ? std::min(tui::cols(tui::trailingCols), sz.x * 0.5f) : 0.0f;
    ListItemResult res;
    if (button) ImGui::BeginGroup();
    res.clicked = widgets::navButton(id, {sz.x - buttonW, sz.y});
    tui::State st = tui::itemState();
    tui::State trailing;
    if (button) {
        const widgets::TrailingButton t = widgets::trailingButton({p.x + sz.x - buttonW, p.y}, {buttonW, sz.y});
        ImGui::EndGroup();
        res.trailingClicked = t.clicked;
        res.trailing = t.rect;
        trailing = {t.hovered, t.pressed, st.disabled, t.focused};
        st.hovered = st.hovered || t.hovered;
    }
    tui::drawRow(ImGui::GetWindowDrawList(), a, sz, st,
                 {.icon = o.leadingIcon,
                  .label = o.headline,
                  .supporting = o.supporting,
                  .trailing = o.trailingText,
                  .trailingIcon = o.trailingIcon,
                  .labelSpans = o.headlineSpans,
                  .supportingSpans = o.supportingSpans,
                  .trailingState = button ? &trailing : nullptr,
                  .selected = o.selected});
    return res;
}

ImVec2 TerminalSkin::expanderSize(std::string_view supporting, float width) const {
    return {tui::itemWidth(width, tui::cols(40)), supporting.empty() ? tui::cellH : 2.0f * tui::cellH};
}

bool TerminalSkin::expander(const char* id, std::string_view title, std::string_view supporting, bool* open,
                            float width) const {
    const ImVec2 sz = expanderSize(supporting, width), a = tui::snap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(id, sz);
    if (clicked) *open = !*open;
    const tui::State st = tui::itemState();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::drawRow(dl, a, sz, st, {.label = title, .supporting = supporting, .iconSlot = true, .bold = true});
    tui::put(dl, a.x + tui::cellW, a.y, tui::inkIn(st, tui::plainInk()).mark, *open ? "▾" : "▸");
    return clicked;
}

bool TerminalSkin::menuItem(const char* id, const MenuItemOptions& o) const {
    if (o.checkable) widgets::noteMenuCheck();
    const bool lead = showsIcon(o.icon) || o.reserveIcon || o.checkable || widgets::menuHasChecks();
    const float textW = std::max(tui::textWidth(o.label), tui::textWidth(o.supporting));
    const float natural = tui::cols(2) + (lead ? tui::cols(2) : 0.0f) + textW +
                          (o.keys.empty() ? 0.0f : tui::cols(2) + tui::textWidth(o.keys));
    const ImVec2 a = tui::snap(ImGui::GetCursorScreenPos());
    const ImVec2 sz{tui::fit(layout::claimWidth(natural)), o.supporting.empty() ? tui::cellH : 2.0f * tui::cellH};
    // ImGui's Selectable closes the menu; its own drawing is hidden.
    for (const ImGuiCol c : {ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_NavCursor})
        ImGui::PushStyleColor(c, tui::none.vec4());
    const bool clicked = ImGui::Selectable(
        id, o.selected, o.closeOnClick ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_NoAutoClosePopups, sz);
    ImGui::PopStyleColor(4);
    const tui::State st = tui::itemState();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool check = o.checkable && o.checked;
    tui::drawRow(dl, a, sz, st,
                 {.icon = check ? std::string_view{} : o.icon,
                  .label = o.label,
                  .supporting = o.supporting,
                  .trailing = o.keys,
                  .iconSlot = lead,
                  .selected = o.selected});
    if (check) tui::put(dl, a.x + tui::cellW, a.y, tui::inkIn(st, tui::plainInk()).mark, "✓");
    return clicked;
}

namespace {

/// ImGui's BeginMenu of the submenu `label` in the menu's style, its invisible item `x0` from the row at `at`, up to
/// `w`. A split row's arrow part has an `x0`.
bool beginSubmenuAt(const char* label, ImVec2 at, float x0, float w, float submenuGap) {
    // The gap in whole columns: what is less than one is none.
    const float gap = tui::cellW * std::floor(submenuGap / tui::cellW);
    tui::pushMenuStyle();
    const bool open =
        widgets::beginSubmenuOver(label, {at.x + x0, at.y}, {at.x + w, at.y + tui::cellH}, at.y, gap, x0 > 0.0f);
    tui::popMenuStyle();
    if (open) windows::note(); // the submenu's window, the element's
    return open;
}

} // namespace

bool TerminalSkin::beginMenu(const char* label, float minWidth) const {
    ImGuiWindow* parent = ImGui::GetCurrentWindow();
    if (parent->DC.MenuBarAppending) { // a title in a menu bar, as ImGui draws it
        tui::pushMenuStyle();
        const bool open = widgets::beginBarMenu(label);
        if (open) windows::note(); // the menu's window, the element's
        tui::popMenuStyle();
        if (open) tui::beginMenuRows(minWidth);
        return open;
    }
    // A submenu's row, drawn here over ImGui's item: that one has no indent, and a triangle for an arrow.
    const std::string_view text = widgets::visibleLabel(label);
    const bool lead = widgets::menuHasChecks();
    const ImVec2 at = ImGui::GetCursorScreenPos(), a = tui::snap(at);
    const float w = tui::fit(layout::claimWidth(tui::cols(5) + (lead ? tui::cols(2) : 0.0f) + tui::textWidth(text)));
    const bool open = beginSubmenuAt(label, at, 0.0f, w, tokens().submenuGap);
    const tui::State st = open ? tui::State{.hovered = true} : tui::itemState();
    tui::drawRow(parent->DrawList, a, {w, tui::cellH}, st, {.label = text, .trailing = "▸", .iconSlot = lead});
    if (open) tui::beginMenuRows(minWidth);
    return open;
}

// " Label   │ ▸ ": the arrow where a plain submenu's row has it, with a column on each side as a list row's trailing
// button, and a line before it. Each part has its own states.
SplitMenuResult TerminalSkin::beginSplitMenu(const char* label, float minWidth) const {
    ImGuiWindow* parent = ImGui::GetCurrentWindow();
    if (parent->DC.MenuBarAppending) return {beginMenu(label, minWidth), false};
    const std::string_view text = widgets::visibleLabel(label);
    const bool lead = widgets::menuHasChecks();
    constexpr float arrowW = tui::cols(tui::trailingCols);
    const float natural = tui::cols(3) + (lead ? tui::cols(2) : 0.0f) + tui::textWidth(text) + arrowW;
    const ImVec2 at = ImGui::GetCursorScreenPos(), a = tui::snap(at);
    const float w = tui::fit(layout::claimWidth(natural)), arrowX = w - arrowW;
    // The line is the label part's for the mouse, so no column of the row is nobody's.
    for (const ImGuiCol c : {ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_NavCursor})
        ImGui::PushStyleColor(c, tui::none.vec4());
    const bool clicked = widgets::splitLabel(label, {arrowX, tui::cellH});
    ImGui::PopStyleColor(4);
    const tui::State main = tui::itemState();
    const bool open = beginSubmenuAt(label, at, arrowX, w, tokens().submenuGap);
    const tui::State arrow = open ? tui::State{.hovered = true} : tui::itemState();

    ImDrawList* dl = parent->DrawList;
    const float lineX = a.x + arrowX - tui::cellW;
    tui::drawRow(dl, a, {lineX - a.x, tui::cellH}, main, {.label = text, .iconSlot = lead});
    tui::put(dl, lineX, a.y, main.disabled ? tui::dim() : widgets::scheme().outlineVariant, "│");
    const tui::Ink ink = tui::inkIn(arrow, tui::plainInk());
    tui::fill(dl, {a.x + arrowX, a.y}, {a.x + w, a.y + tui::cellH}, ink.bg);
    tui::put(dl, a.x + arrowX + tui::cellW, a.y, ink.quiet, "▸");
    if (open) tui::beginMenuRows(minWidth);
    return {open, clicked};
}

void TerminalSkin::endMenu() const {
    tui::endMenuRows();
    ImGui::EndMenu();
}

bool TerminalSkin::beginAnchoredMenu(const char* popupId, ImVec2 a, ImVec2 b, float minWidth) const {
    const float width = tui::fit(minWidth);
    const widgets::AnchoredPopup popup =
        widgets::placeAnchoredPopup(popupId, tui::snap(a), tui::snap(b), width, 0.0f, widgets::noPopupShadow);
    ImGui::SetNextWindowSizeConstraints({width, 0.0f}, {draw::hugeExtent, 10.0f * tui::cellH});
    tui::pushMenuStyle();
    const bool open = ImGui::BeginPopup(popupId, ImGuiWindowFlags_NoMove);
    if (open) windows::note(); // the menu's window, the element's
    tui::popMenuStyle();
    widgets::trackAnchoredPopup(popup, open);
    if (open) tui::beginMenuRows(width);
    return open;
}

void TerminalSkin::endAnchoredMenu() const {
    tui::endMenuRows();
    ImGui::EndPopup();
}

// ---------------------------------------------------------------- navigation

ImVec2 TerminalSkin::tabsSize(const std::vector<TabInfo>& items, bool, float width) const {
    if (items.empty()) return {0.0f, 0.0f};
    float natural = 0.0f;
    for (const TabInfo& t : items)
        natural += tuiTabWidth(t);
    return {tui::itemWidth(width, natural), tuiTabsHeight()};
}

bool TerminalSkin::tabs(const char* id, const std::vector<TabInfo>& items, int* current, bool secondary,
                        float width) const {
    if (items.empty()) return false;
    const Scheme& s = widgets::scheme();
    const ImVec2 size = tabsSize(items, secondary, width), p = ImGui::GetCursorScreenPos(), a = tui::snap(p);
    const float end = a.x + size.x;
    float natural = 0.0f;
    for (const TabInfo& t : items)
        natural += tuiTabWidth(t);
    // Their own widths, at the start; the same share each when they don't fit.
    const float share = natural > size.x ? tui::fit(size.x / static_cast<float>(items.size())) : 0.0f;
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::put(dl, a.x, a.y + tui::cellH, s.outlineVariant, tui::repeat("─", tui::count(size.x)));
    bool changed = false;
    float x = a.x;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const TabInfo& t = items[static_cast<std::size_t>(i)];
        const float w = std::min(share > 0.0f ? share : tuiTabWidth(t), end - x);
        if (w < tui::cellW) break;
        ImGui::SetCursorScreenPos({x - a.x + p.x, p.y});
        ImGui::PushID(i);
        if (widgets::navButton("##tab", {w, tui::cellH}) && *current != i) {
            *current = i;
            changed = true;
        }
        const tui::State st = tui::itemState();
        ImGui::PopID();
        const bool on = i == *current;
        const tui::Ink ink =
            tui::inkIn(st, on ? tui::Ink{tui::none, s.primary, s.primary, s.primary}
                              : tui::Ink{tui::none, s.onSurfaceVariant, s.onSurfaceVariant, s.outline});
        tui::fill(dl, {x, a.y}, {x + w, a.y + tui::cellH}, ink.bg);
        const float iconW = showsIcon(t.icon) ? tui::cols(2) : 0.0f;
        const TextStyle style = on ? tui::bold : tui::plain;
        const std::string shown = draw::fitText(style, t.label, std::max(0.0f, w - iconW - tui::cellW));
        const float at = x + tui::center(w, iconW + tui::textWidth(shown, style));
        if (iconW > 0.0f) tui::putIcon(dl, at, a.y, ink.mark, t.icon);
        tui::put(dl, at + iconW, a.y, ink.fg, shown, style);
        if (on)
            tui::put(dl, x, a.y + tui::cellH, st.disabled ? tui::dim() : s.primary, tui::repeat("━", tui::count(w)));
        x += w;
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(size);
    return changed;
}

ImVec2 TerminalSkin::navigationItemSize(float width) const {
    return {tui::itemWidth(width, tui::cols(30)), tui::cellH};
}

bool TerminalSkin::navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                  std::string_view badge, float width) const {
    const ImVec2 sz = navigationItemSize(width), a = tui::snap(ImGui::GetCursorScreenPos());
    const bool clicked = widgets::navButton(id, sz);
    tui::drawRow(ImGui::GetWindowDrawList(), a, sz, tui::itemState(),
                 {.icon = iconName, .label = label, .trailing = badge, .selected = selected});
    return clicked;
}

// A bar's and a rail's destinations are given their width: the same row.
bool TerminalSkin::navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                     std::string_view badge, float width) const {
    return navigationItem(id, iconName, label, selected, badge, std::max(tui::cellW, width));
}
ImVec2 TerminalSkin::navigationBarItemSize(float width) const { return {tui::fit(width), tui::cellH}; }
ImVec2 TerminalSkin::navigationBarSize(float width) const { return {tui::fit(width), tui::cellH}; }
bool TerminalSkin::navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                                      std::string_view badge, float width) const {
    return navigationItem(id, iconName, label, selected, badge, std::max(tui::cellW, width));
}
ImVec2 TerminalSkin::navigationRailItemSize(float width) const { return {tui::fit(width), tui::cellH}; }
ImVec2 TerminalSkin::navigationRailItemSize(float width, std::string_view) const {
    return {tui::fit(width), tui::cellH};
}

// ---------------------------------------------------------------- containers and messages

ImVec2 TerminalSkin::cardSize(float width, const Insets& padding, float height, float contentHeight) const {
    return widgets::cardSize(tui::itemWidth(width, tui::cols(40)), tuiCardPadding(padding),
                             height > 0.0f ? tui::rows(height) : 0.0f, contentHeight);
}

bool TerminalSkin::beginCard(const char* id, CardVariant variant, float width, const Insets& padding, float height,
                             std::optional<Color> color, float) const {
    const Scheme& s = widgets::scheme();
    const Color fill = color.value_or(variant == CardVariant::Filled     ? s.surfaceContainerHigh
                                      : variant == CardVariant::Elevated ? s.surfaceContainerLow
                                                                         : widgets::surfaceColor());
    const bool shown = widgets::beginCard(
        id, {.fill = tui::none, .rounding = 0.0f, .border = tui::none, .borderSize = 0.0f},
        tui::itemWidth(width, tui::cols(40)), tuiCardPadding(padding), height > 0.0f ? tui::rows(height) : 0.0f);
    // Its fill is drawn here, on cells; what is inside still stands on it.
    widgets::popSurface();
    widgets::pushSurface(fill);
    if (!shown) return false;
    const ImVec2 a = tui::snap(ImGui::GetWindowPos()), size = ImGui::GetWindowSize();
    const ImVec2 b{a.x + tui::fit(size.x), a.y + tui::rows(size.y)};
    // In the card's own window, past what ImGui clips its content to, but no further than its parent shows. Not its
    // outer rect: one that starts within a cell (a Row's odd share) is drawn half a cell further.
    const ImRect clip = ImGui::GetCurrentWindow()->ParentWindow->ClipRect;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(clip.Min, clip.Max, false);
    tui::fill(dl, a, b, fill);
    // A filled one is a block of its color, the others a box.
    if (variant != CardVariant::Filled) tui::border(dl, a, b, s.outline);
    dl->PopClipRect();
    return true;
}

void TerminalSkin::endCard() const { widgets::endCard(); }

bool TerminalSkin::beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) const {
    const Scheme& s = widgets::scheme();
    // The border, a blank row (two columns) and the content.
    const ImVec2 pad{tui::cols(3), 2.0f * tui::cellH};
    ImGui::PushStyleColor(ImGuiCol_PopupBg, tui::none.vec4()); // drawn below, on cells
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, s.scrim.withAlpha(0.5f).vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    const float most = tui::fit(ImGui::GetMainViewport()->WorkSize.x - tui::cols(4));
    const float minW = std::min(most, width > 0.0f ? tui::fit(width) : tui::cols(36));
    const float maxW = std::min(most, width > 0.0f ? tui::fit(width) : tui::cols(70));
    const bool shown = widgets::beginModal(title, open, minW, maxW);
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
    if (!shown || widgets::closeModalOnRequest(open)) return false;

    const auto [a, b] = tui::snapWindow();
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
    if (!text.empty()) layout::claimWidth(tui::textWidth(text, tui::bold));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(a, b, false);
    tui::fill(dl, a, b, s.surfaceContainer);
    tui::border(dl, a, b, s.primary, text, s.primary);
    if (icon) tui::putIcon(dl, a.x + tui::cols(3), a.y, s.primary, heroIcon);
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
    const float actionW = content.action.empty() ? 0.0f : tui::textWidth(content.action, tui::bold) + tui::cols(2);
    const float right = actionW + tui::cellW + (content.closeIcon ? iconButtonSize().x : 0.0f);
    const float width = std::max(tui::cols(24), tui::fit(vp->WorkSize.x - tui::cols(4)));
    const float room = std::max(tui::cols(4), width - right - tui::cols(4));
    std::vector<std::string_view> lines = widgets::snackbarLines(content.message, room, tui::plain);
    if (!content.body.empty())
        std::ranges::copy(widgets::snackbarLines(content.body, room, tui::plain), std::back_inserter(lines));
    const float h = static_cast<float>(lines.size()) * tui::cellH;
    // Over the last row but one, where an app has its key hints.
    const ImVec2 a =
        tui::snap({vp->WorkPos.x + tui::center(vp->WorkSize.x, width), layout::overlayBottom() - h - tui::cellH});
    ImGui::SetNextWindowPos(a, ImGuiCond_Always);
    ImGui::SetNextWindowSize({width, h});
    const Color accent = content.intent == ToastIntent::Error     ? s.error
                         : content.intent == ToastIntent::Success ? s.success
                         : content.intent == ToastIntent::Warning ? s.warning
                                                                  : s.primary;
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
        const float y = a.y + static_cast<float>(i) * tui::cellH;
        tui::put(dl, a.x, y, accent, "▌");
        tui::put(dl, a.x + tui::cols(2), y, s.onSurface, lines[i]);
    }
    float x = a.x + width - right;
    if (!content.action.empty()) {
        ImGui::SetCursorScreenPos({x, a.y});
        result.acted = widgets::navButton("###snack_action", {actionW, tui::cellH});
        result.action = {x, a.y, actionW, tui::cellH};
        const tui::Ink ink = tui::inkIn(tui::itemState(), tui::buttonInk(ButtonVariant::Filled));
        tui::fill(dl, {x, a.y}, {x + actionW, a.y + tui::cellH}, ink.bg);
        tui::put(dl, x + tui::cellW, a.y, ink.fg, content.action, tui::bold);
    }
    if (content.closeIcon) {
        x += actionW;
        ImGui::SetCursorScreenPos({x, a.y});
        result.closed = iconButton("##snack_close", "close", IconButtonVariant::Standard, false, false, {});
        result.close = {x, a.y, iconButtonSize().x, tui::cellH};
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
    const ImVec2 text = text::textBlockSize(s, tui::plain);
    const ImVec2 size{text.x + tui::cols(2), tui::rows(text.y)};
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const ImGuiViewport* vp = ImGui::GetWindowViewport();
    const float left = vp->WorkPos.x, right = vp->WorkPos.x + vp->WorkSize.x;
    // Under its element; over it on the last rows.
    const bool under = max.y + size.y <= vp->WorkPos.y + vp->WorkSize.y;
    const float x = std::clamp((min.x + max.x - size.x) * 0.5f, left, std::max(left, right - size.x));
    ImGui::SetNextWindowPos(tui::snap({x, under ? max.y : min.y - size.y}), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, c.inverseSurface.vec4());
    ImGui::PushStyleColor(ImGuiCol_Text, c.inverseOnSurface.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {tui::cellW, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    ImGui::BeginTooltip();
    text::textBlock(s, tui::plain);
    ImGui::EndTooltip();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

// ---------------------------------------------------------------- dividers

ImVec2 TerminalSkin::dividerSize(float width) const { return {width, tui::cellH}; }

void TerminalSkin::divider(float insetStart, float insetEnd, float width) const {
    const ImVec2 a = tui::snap(ImGui::GetCursorScreenPos());
    const float w = width > 0.0f ? width : layout::itemWidth(-1.0f, 0.0f);
    ImGui::Dummy(dividerSize(w));
    const int from = tui::count(dp(insetStart)), to = tui::count(w - dp(insetEnd));
    tui::put(ImGui::GetWindowDrawList(), a.x + tui::cols(from), a.y, widgets::scheme().outlineVariant,
             tui::repeat("─", to - from));
}

ImVec2 TerminalSkin::verticalDividerSize(float height) const { return {tui::cellW, tui::rows(height)}; }

void TerminalSkin::verticalDivider(float insetTop, float insetBottom, float height) const {
    const ImVec2 sz = verticalDividerSize(height), a = tui::snap(ImGui::GetCursorScreenPos());
    ImGui::Dummy(sz);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (float y = std::round(dp(insetTop) / tui::cellH) * tui::cellH; y < sz.y - dp(insetBottom) - 1.0f;
         y += tui::cellH)
        tui::put(dl, a.x, a.y + y, widgets::scheme().outlineVariant, "│");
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
    return {.rowHeight = tui::cellH,
            .height = tui::cellH,
            .background = s.surfaceContainerHigh,
            .scrolledBackground = s.surfaceContainerHigh,
            .title = s.onSurface};
}

TerminalSkin::SnackbarTiming TerminalSkin::snackbarTiming() const {
    return {.enterSeconds = 0.01, .exitSeconds = 0.01}; // there is no part of a row to slide by
}

TerminalSkin::DialogActionsChrome TerminalSkin::dialogActionsChrome() const {
    // Content that scrolls has its scrollbar in the column inside the box's right border, as a ScrollView's is at its
    // edge.
    return {
        .gap = tui::cellH, .spacing = tui::cols(2), .divider = tui::none, .dividerSize = 0.0f, .border = tui::cellW};
}

TerminalSkin::TitleBarChrome TerminalSkin::titleBarChrome() const {
    return {.height = tui::cellH,
            .padding = tui::cellW,
            .button = iconButtonSize(),
            .buttonGap = 0.0f,
            .buttonInset = 0.0f};
}

bool TerminalSkin::captionButton(const char* id, CaptionButton kind, ImVec2, bool active) const {
    const std::string_view icon = kind == CaptionButton::Minimize   ? "remove"
                                  : kind == CaptionButton::Maximize ? "crop_square"
                                  : kind == CaptionButton::Restore  ? "filter_none"
                                                                    : "close";
    return iconButton(id, icon, IconButtonVariant::Standard, false, false,
                      active ? std::nullopt : std::optional<Color>{tui::dim()});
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
        {"success", "#9ECE6A"},
        {"onSuccess", "#10170B"},
        {"warning", "#E0AF68"},
        {"onWarning", "#1B140A"},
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
        {"success", "#33691E"},
        {"onSuccess", "#FFFFFF"},
        {"warning", "#8A5300"},
        {"onWarning", "#FFFFFF"},
        {"inverseSurface", "#2E3444"},
        {"inverseOnSurface", "#F4F5F8"},
        {"scrim", "#000000"},
    };
    // A press that spreads would be cells changing one after the other.
    d.both.tokens = {{.name = "ripple", .value = false}};
    d.shape = Theme::Shape{.extraSmall = 0, .small = 0, .medium = 0, .large = 0, .extraLarge = 0};
    d.spacing = 16.0f;
    // Material's under the theme (its fills, the hover and pressed ones at the theme's hoverOpacity and
    // pressedOpacity), in cells.
    d.tokens = [](const Theme& t) {
        SkinTokens k = material::tokensUnder(t);
        k.controlHeight = k.compactHeight = k.iconSize = tui::cellH;
        k.paddingX = k.gap = tui::cellW;
        k.controlRadius = k.overlayRadius = 0.0f;
        k.strokeWidth = k.focusStrokeWidth = k.focusOffset = 0.0f;
        k.inputUnderline = false;
        k.inputUnderlineWidth = 0.0f;
        k.submenuGap = 0.0f;
        return k;
    };
    for (TextStyleInfo& s : d.typeScale) {
        const bool heading =
            s.name.starts_with("title") || s.name.starts_with("headline") || s.name.starts_with("display");
        s.size = s.lineHeight = tui::cellH;
        s.weight = heading ? Weight::Medium : Weight::Regular;
    }
    d.imguiStyle = [](const Theme& t, ImGuiStyle& st) {
        material::applyImGuiStyle(t, st);
        st.WindowPadding = {tui::cols(2), tui::cellH};
        st.FramePadding = {tui::cellW, 0.0f};
        st.ItemSpacing = {tui::cols(2), tui::cellH};
        st.ItemInnerSpacing = {tui::cellW, 0.0f};
        st.CellPadding = {tui::cellW, 0.0f};
        st.IndentSpacing = tui::cols(2);
        st.SeparatorTextPadding = {tui::cols(2), 0.0f};
        st.ScrollbarSize = tui::cellW;
        st.ScrollbarPadding = 0.0f;
        st.GrabMinSize = tui::cellH;
        // ImGui's smallest window is 32 x 32: two rows. Its size of an overlay is one row at least.
        st.WindowMinSize = {tui::cols(4), tui::cellH};
        st.DisplaySafeAreaPadding = {0.0f, 0.0f};
        st.WindowRounding = st.ChildRounding = st.FrameRounding = st.PopupRounding = 0.0f;
        st.ScrollbarRounding = st.GrabRounding = st.TabRounding = 0.0f;
        st.WindowBorderSize = st.ChildBorderSize = st.PopupBorderSize = st.FrameBorderSize = 0.0f;
        st.TabBorderSize = st.TabBarBorderSize = 0.0f;
        st.TabMinWidthShrink = tui::cols(6); // tabs without room for all: ImGui keeps 80 pixels, ten columns
        // Whole shapes: no translucent fringe beside the cells they cover.
        st.AntiAliasedFill = st.AntiAliasedLines = false;
        st.Colors[ImGuiCol_ScrollbarBg] = t.scheme.surfaceContainer.vec4();
        st.Colors[ImGuiCol_InputTextCursor] = t.scheme.onSurface.vec4();
    };
    return d;
}

} // namespace imlui::terminal
