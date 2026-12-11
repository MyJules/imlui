// Selection controls: checkbox, radio button, switch, chips and segmented buttons.
export module imlui.skin.material.selection;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.skin.material.common;

export namespace imlui::md {

/// Checkbox with optional label; toggles `*v`. Returns true when clicked. `mixed` draws the indeterminate state (a
/// dash in the filled box) whatever `*v` is; the caller passes `*v` false with it, so a click checks the box.
bool checkbox(const char* label, bool* v, bool mixed = false);
/// The size of checkbox(label).
[[nodiscard]] ImVec2 checkboxSize(const char* label);
/// Radio button with optional label. Returns true when clicked.
bool radio(const char* label, bool selected);
/// The size of radio(label).
[[nodiscard]] ImVec2 radioSize(const char* label);
/// Material switch; toggles `*v`. Returns true when clicked.
bool switchToggle(const char* label, bool* v, bool withIcons = true);
/// The size of switchToggle(label).
[[nodiscard]] ImVec2 switchSize(const char* label);

/// Chip. `dismissible` adds a trailing remove icon (Material's input chip's), a button of its own: its click, or
/// Delete / Backspace on the focused chip, is reported as `dismissed`.
ChipResult chip(const char* label, bool selected, ChipVariant v = ChipVariant::Filter,
                std::string_view leadingIcon = {}, bool dismissible = false);
/// The size of chip() with the same arguments.
[[nodiscard]] ImVec2 chipSize(const char* label, bool selected, ChipVariant v = ChipVariant::Filter,
                              std::string_view leadingIcon = {}, bool dismissible = false);

/// Segmented button: one of `items` selected. Returns true when changed. Draws nothing without items.
bool segmented(const char* id, const std::vector<std::string>& items, int* current, float width = 0.0f,
               const std::vector<std::string>& icons = {});
/// The size of segmented() with the same items and `width` (resolved like itemWidth()); {0, 0} without items.
[[nodiscard]] ImVec2 segmentedSize(const std::vector<std::string>& items, float width = 0.0f);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {
/// The circle of radius `r` around `c`, as a state layer's shape.
LayerShape circleShape(ImVec2 c, float r) { return {{c.x - r, c.y - r}, {c.x + r, c.y + r}, r}; }
/// A checkbox's, radio button's or switch's row: controlHeight (40dp), its state layer's diameter.
float controlRowHeight() { return controlHeight(); }
/// Center of the `h` x `h` box at `p`, on whole pixels: even-sized circles and boxes around it stay symmetric.
ImVec2 pixelCenter(ImVec2 p, float h) { return {std::round(p.x + h * 0.5f), std::round(p.y + h * 0.5f)}; }
/// The width of a checkbox's or radio button's label with its margins (0 without one).
float markLabelWidth(std::string_view text) {
    return text.empty() ? 0.0f : dp(4) + draw::measure(TextStyle::BodyLarge, text).x + dp(4);
}

/// A chip's measurements.
struct ChipLayout {
    bool lead = false; ///< a leading icon (or the check of a selected filter chip)
    float iconW = 0.0f;
    float padL = 0.0f;
    float dismissW = 0.0f; ///< the trailing remove button: 8dp, the icon, 8dp (0 when not dismissible)
    float w = 0.0f;
    float h = 0.0f;
};

ChipLayout chipLayout(std::string_view text, bool selected, ChipVariant v, std::string_view leadingIcon,
                      bool dismissible) {
    ChipLayout l;
    const bool check = v == ChipVariant::Filter && selected;
    l.lead = check || showsIcon(leadingIcon);
    l.h = compactHeight();
    l.iconW = l.lead ? dp(controlIconSize()) + controlGap() : 0.0f;
    l.padL = controlPadding(l.lead ? 8 : 16);
    // Material's input chip: the label, 8dp, the 18dp remove icon, 8dp (instead of the 16dp trailing padding).
    l.dismissW = dismissible ? controlPadding(8) + dp(controlIconSize()) + controlPadding(8) : 0.0f;
    l.w = l.padL + l.iconW + draw::measure(TextStyle::LabelLarge, text).x +
          (dismissible ? l.dismissW : controlPadding(16));
    return l;
}

/// A segmented button's height, and its width (`width` resolved) for `items`.
ImVec2 segmentedLayout(const std::vector<std::string>& items, float width) {
    float natural = 0;
    const float room = controlPadding(24) * 2 + dp(controlIconSize()) + controlGap(); // the paddings, an icon
    for (auto& it : items)
        natural = std::max(natural, draw::measure(TextStyle::LabelLarge, it).x + room);
    return {layout::itemWidth(width, natural * static_cast<float>(items.size())), controlHeight()};
}
} // namespace

ImVec2 checkboxSize(const char* label) {
    const float h = controlRowHeight();
    return {h + markLabelWidth(widgets::visibleLabel(label)), h};
}

ImVec2 radioSize(const char* label) {
    const float h = controlRowHeight();
    return {h + markLabelWidth(widgets::visibleLabel(label)), h};
}

ImVec2 switchSize(const char* label) {
    const std::string_view text = widgets::visibleLabel(label);
    const float labelW = text.empty() ? 0.0f : dp(12) + draw::measure(TextStyle::BodyLarge, text).x;
    return {dp(52) + labelW, controlRowHeight()};
}

ImVec2 chipSize(const char* label, bool selected, ChipVariant v, std::string_view leadingIcon, bool dismissible) {
    const ChipLayout l = chipLayout(widgets::visibleLabel(label), selected, v, leadingIcon, dismissible);
    return {l.w, l.h};
}

ImVec2 segmentedSize(const std::vector<std::string>& items, float width) {
    if (items.empty()) return {0.0f, 0.0f};
    return segmentedLayout(items, width);
}

bool checkbox(const char* label, bool* v, bool mixed) {
    const Scheme& s = widgets::scheme();
    const float box = dp(18), h = controlRowHeight();
    const std::string_view text = widgets::visibleLabel(label);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = widgets::navButton(label, checkboxSize(label));
    if (clicked) {
        *v = !*v;
        mixed = false; // drawn checked from this frame on
    }
    const bool dis = widgets::itemDisabled();
    ImGuiID id = ImGui::GetItemID();
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool focused = widgets::focusVisible();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c = pixelCenter(p, h);
    const bool on = *v || mixed; // the indeterminate box is filled like a checked one (Material 3)
    if (!dis) drawStateLayer(dl, circleShape(c, h * 0.5f), on ? s.primary : s.onSurface, {id, hov, act, focused});
    ImVec2 a{c.x - box * 0.5f, c.y - box * 0.5f}, b{c.x + box * 0.5f, c.y + box * 0.5f};
    float t = motion::animate(id + 1, on ? 1.0f : 0.0f, 20.0f);
    Color fill = dis ? widgets::disabledContent() : s.primary;
    Color outline = dis ? widgets::disabledContent() : s.onSurfaceVariant;
    if (t > 0.01f) {
        draw::fillRoundRect(dl, a, b, dp(2), fill.withAlpha(fill.a * t));
        draw::drawIcon(dl, mixed ? "remove" : "check", c, 18.0f * (0.6f + 0.4f * t),
                       (dis ? s.surface : s.onPrimary).withAlpha(t));
    }
    if (t < 0.99f) draw::strokeRoundRect(dl, a, b, dp(2), outline.withAlpha(outline.a * (1 - t)), dp(2));
    if (!text.empty())
        draw::drawTextV(dl, TextStyle::BodyLarge, p.x + h + dp(4), c.y, dis ? widgets::disabledContent() : s.onSurface,
                        text);
    if (focused) focusRing(dl, a, b, dp(2));
    return clicked;
}

bool radio(const char* label, bool selected) {
    const Scheme& s = widgets::scheme();
    const float h = controlRowHeight();
    const std::string_view text = widgets::visibleLabel(label);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = widgets::navButton(label, radioSize(label));
    const bool dis = widgets::itemDisabled();
    ImGuiID id = ImGui::GetItemID();
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool focused = widgets::focusVisible();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c = pixelCenter(p, h);
    if (!dis) drawStateLayer(dl, circleShape(c, h * 0.5f), selected ? s.primary : s.onSurface, {id, hov, act, focused});
    Color ring = dis ? widgets::disabledContent() : (selected ? s.primary : s.onSurfaceVariant);
    // 20dp ring with a 2dp stroke inside it.
    draw::strokeCircle(dl, c, dp(10), ring, dp(2));
    float t = motion::animate(id + 1, selected ? 1.0f : 0.0f, 18.0f);
    if (t > 0.01f) draw::fillCircle(dl, c, dp(5) * t, ring);
    if (!text.empty())
        draw::drawTextV(dl, TextStyle::BodyLarge, p.x + h + dp(4), c.y, dis ? widgets::disabledContent() : s.onSurface,
                        text);
    if (focused) focusRing(dl, {c.x - dp(10), c.y - dp(10)}, {c.x + dp(10), c.y + dp(10)}, dp(10));
    return clicked;
}

bool switchToggle(const char* label, bool* v, bool withIcons) {
    const Scheme& s = widgets::scheme();
    const float tw = dp(52), th = dp(32), h = controlRowHeight();
    const std::string_view text = widgets::visibleLabel(label);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = widgets::navButton(label, switchSize(label));
    if (clicked) *v = !*v;
    const bool dis = widgets::itemDisabled();
    ImGuiID id = ImGui::GetItemID();
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool focused = widgets::focusVisible();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Track on whole pixels, so the thumb (centered on its end caps) lines up with the snapped track.
    const ImVec2 a{std::round(p.x), std::round(p.y + (h - th) * 0.5f)}, b{a.x + tw, a.y + th};
    float t = motion::animate(id + 1, *v ? 1.0f : 0.0f, 16.0f);

    Color trackOff = s.surfaceContainerHighest, trackOn = s.primary;
    Color thumbOff = hov ? s.onSurfaceVariant : s.outline, thumbOn = hov ? s.primaryContainer : s.onPrimary;
    Color border = s.outline;
    if (dis) {
        trackOff = s.surfaceContainerHighest.withAlpha(0.12f);
        trackOn = s.onSurface.withAlpha(0.12f);
        thumbOff = s.onSurface.withAlpha(0.38f);
        thumbOn = s.surface;
        border = s.onSurface.withAlpha(0.12f);
    }
    draw::fillRoundRect(dl, a, b, th * 0.5f, mix(trackOff, trackOn, t));
    if (t < 0.99f) draw::strokeRoundRect(dl, a, b, th * 0.5f, border.withAlpha(border.a * (1 - t)), dp(2));

    // Thumb (M3): 16dp unselected, 24dp selected, 28dp pressed, centered on the track's end-cap centers, which
    // leaves 8dp to the track edge unselected and 4dp selected.
    const bool showIcon = withIcons && t > 0.5f;
    float r = act ? dp(14) : (showIcon ? dp(12) : dp(8) + dp(4) * t);
    ImVec2 c{a.x + th * 0.5f + (tw - th) * t, a.y + th * 0.5f};
    if (!dis) drawStateLayer(dl, circleShape(c, dp(20)), *v ? s.primary : s.onSurface, {id, hov, act, focused});
    draw::fillCircle(dl, c, r, mix(thumbOff, thumbOn, t));
    if (showIcon) draw::drawIcon(dl, "check", c, 16.0f, dis ? s.onSurface.withAlpha(0.38f) : s.onPrimaryContainer);
    if (!text.empty())
        draw::drawTextV(dl, TextStyle::BodyLarge, p.x + tw + dp(12), a.y + th * 0.5f,
                        dis ? widgets::disabledContent() : s.onSurface, text);
    if (focused) focusRing(dl, a, b, th * 0.5f);
    return clicked;
}

ChipResult chip(const char* label, bool selected, ChipVariant v, std::string_view leadingIcon, bool dismissible) {
    const Scheme& s = widgets::scheme();
    const std::string_view text = widgets::visibleLabel(label);
    const bool check = v == ChipVariant::Filter && selected;
    const ChipLayout l = chipLayout(text, selected, v, leadingIcon, dismissible);
    const bool lead = l.lead;
    const float h = l.h, iconW = l.iconW, padL = l.padL, w = l.w;
    ImVec2 p = ImGui::GetCursorScreenPos();
    ChipResult res;
    if (dismissible) ImGui::BeginGroup();
    res.clicked = widgets::navButton(label, {w - l.dismissW, h});
    const bool dis = widgets::itemDisabled();
    ImGuiID id = ImGui::GetItemID();
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool focused = widgets::focusVisible();
    if (dismissible && widgets::dismissKeyPressed()) res.dismissed = true;
    bool dismissHov = false, dismissFocused = false;
    if (dismissible) {
        // The remove icon's own button, the rest of the chip: a click there dismisses instead of clicking.
        ImGui::SetCursorScreenPos({p.x + w - l.dismissW, p.y});
        if (widgets::navButton("##dismiss", {l.dismissW, h})) res.dismissed = true;
        dismissHov = ImGui::IsItemHovered();
        hov = hov || dismissHov;
        act = act || ImGui::IsItemActive();
        dismissFocused = widgets::focusVisible();
        ImGui::EndGroup();
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{p.x + w, p.y + h};
    const float rnd = dp(widgets::shape().small);
    const bool filled = selected && v != ChipVariant::Assist;
    Color fg = filled ? s.onSecondaryContainer : (v == ChipVariant::Assist ? s.onSurface : s.onSurfaceVariant);
    Color iconCol = filled ? s.onSecondaryContainer : s.primary;
    if (dis) {
        fg = widgets::disabledContent();
        iconCol = fg;
    }
    if (filled)
        draw::fillRoundRect(dl, p, q, rnd, dis ? widgets::disabledContainer() : s.secondaryContainer);
    else if (strokeWidth() > 0)
        draw::strokeRoundRect(dl, p, q, rnd, dis ? widgets::disabledContainer() : s.outline, strokeWidth());
    if (!dis) drawStateLayer(dl, {p, q, rnd}, fg, {id, hov, act, focused});
    float x = p.x + padL;
    if (lead) {
        draw::drawIcon(dl, check ? std::string_view{"check"} : leadingIcon,
                       {x + dp(controlIconSize()) * 0.5f, p.y + h * 0.5f}, controlIconSize(), iconCol);
        x += iconW;
    }
    draw::drawText(dl, TextStyle::LabelLarge, {x, draw::textTop(TextStyle::LabelLarge, p.y + h * 0.5f)}, fg, text);
    if (dismissible) {
        const float icon = dp(controlIconSize());
        const ImVec2 ic{std::round(q.x - controlPadding(8) - icon * 0.5f), std::round(p.y + h * 0.5f)};
        // The hovered remove icon gets a circle of the state layer's color behind it, to show what a click does.
        if (dismissHov && !dis) draw::fillCircle(dl, ic, icon * 0.5f + dp(3), fg.withAlpha(0.08f));
        draw::drawIcon(dl, "close", ic, controlIconSize(), filled || dis ? fg : s.onSurfaceVariant);
        if (dismissFocused) {
            const float r = icon * 0.5f + dp(3);
            focusRing(dl, {ic.x - r, ic.y - r}, {ic.x + r, ic.y + r}, r);
        }
    }
    if (focused) focusRing(dl, p, q, rnd);
    return res;
}

bool segmented(const char* id, const std::vector<std::string>& items, int* current, float width,
               const std::vector<std::string>& icons) {
    if (items.empty()) return false;
    const Scheme& s = widgets::scheme();
    const ImVec2 size = segmentedLayout(items, width);
    const float w = size.x, h = size.y;
    const float segW = w / static_cast<float>(items.size());
    const float rnd = controlRounding(h), stroke = strokeWidth(), iconSz = controlIconSize();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool changed = false;
    const int n = static_cast<int>(items.size());
    bool anyDisabled = false;
    // The focused segment and its corners: its ring goes on after the loop and the outline, which would paint over it.
    struct Ring {
        ImVec2 a, b;
        ImDrawFlags corners;
    };
    std::optional<Ring> ring;
    for (int i = 0; i < n; ++i) {
        ImVec2 a{p.x + segW * static_cast<float>(i), p.y}, b{a.x + segW, p.y + h};
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (widgets::navButton("##seg", {segW, h}) && *current != i) {
            *current = i;
            changed = true;
        }
        const bool dis = widgets::itemDisabled();
        anyDisabled = anyDisabled || dis;
        bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
        ImGuiID sid = ImGui::GetItemID();
        const bool focused = widgets::focusVisible();
        ImGui::PopID();
        ImDrawFlags corners = n == 1       ? ImDrawFlags_RoundAll
                              : i == 0     ? ImDrawFlags_RoundLeft
                              : i == n - 1 ? ImDrawFlags_RoundRight
                                           : ImDrawFlags_RoundNone;
        bool sel = *current == i;
        Color fg = dis ? widgets::disabledContent() : (sel ? s.onSecondaryContainer : s.onSurface);
        float selT = motion::animate(sid + 7, sel ? 1.0f : 0.0f, 18.0f);
        if (selT > 0.01f) {
            // The fade scales the fill's own alpha: the disabled container is a translucent onSurface.
            const Color fill = dis ? widgets::disabledContainer() : s.secondaryContainer;
            draw::fillRoundRect(dl, a, b, rnd, fill.withAlpha(fill.a * selT), corners);
        }
        if (!dis) drawStateLayer(dl, {a, b, rnd, corners}, fg, {sid, hov, act, focused});
        const auto idx = static_cast<std::size_t>(i);
        ImVec2 ts = draw::measure(TextStyle::LabelLarge, items[idx]);
        const std::string_view ic =
            sel ? std::string_view{"check"} : (idx < icons.size() ? std::string_view{icons[idx]} : std::string_view{});
        const bool showIcon = showsIcon(ic);
        float iconW = showIcon ? dp(iconSz) + controlGap() : 0.0f;
        float x = a.x + (segW - ts.x - iconW) * 0.5f;
        if (showIcon) draw::drawIcon(dl, ic, {x + dp(iconSz) * 0.5f, p.y + h * 0.5f}, iconSz, fg);
        draw::drawText(dl, TextStyle::LabelLarge, {x + iconW, draw::textTop(TextStyle::LabelLarge, p.y + h * 0.5f)}, fg,
                       items[idx]);
        if (i > 0 && stroke > 0)
            draw::vLine(dl, a.x, a.y, b.y, anyDisabled ? widgets::disabledContainer() : s.outline, stroke);
        if (focused) ring = Ring{a, b, corners};
    }
    if (stroke > 0)
        draw::strokeRoundRect(dl, p, {p.x + w, p.y + h}, rnd, anyDisabled ? widgets::disabledContainer() : s.outline,
                              stroke);
    if (ring) focusRing(dl, ring->a, ring->b, rnd, ring->corners);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({w, h});
    return changed;
}

} // namespace imlui::md
