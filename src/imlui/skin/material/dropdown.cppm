// Exposed dropdown menu: a text-field-looking anchor that opens a menu of items.
export module imlui.skin.material.dropdown;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.skin.material.common;
import imlui.skin.material.field;
import imlui.widgets.field;
import imlui.skin.material.nested_controls;

export namespace imlui::md {

/// Exposed dropdown menu (text-field look + menu). `current` is 0-based, -1 = none.
bool dropdown(const char* id, const std::vector<std::string>& items, int* current, const DropdownOptions& o,
              const std::vector<std::string>& icons = {});
/// The size of dropdown() with the same options (`o.width` resolved like itemWidth(): 0 is the natural 240dp).
[[nodiscard]] ImVec2 dropdownSize(const DropdownOptions& o);

} // namespace imlui::md

module :private;

namespace imlui::md {

ImVec2 dropdownSize(const DropdownOptions& o) {
    const float w = layout::itemWidth(o.width == 0.0f ? dp(240) : o.width, dp(240));
    const float h = controlHeight(16);
    // The supporting text's dummy is on the line below the field's (ImGui's next line: a whole pixel, the item
    // spacing below).
    if (o.supporting.empty()) return {w, h};
    return {w, std::trunc(h + ImGui::GetStyle().ItemSpacing.y) + dp(20)};
}

bool dropdown(const char* id, const std::vector<std::string>& items, int* current, const DropdownOptions& o,
              const std::vector<std::string>& icons) {
    const float w = dropdownSize(o).x;
    const float h = controlHeight(16);
    ImGui::PushID(id);
    ImGui::BeginGroup();
    widgets::field::FieldFrame f;
    f.p = ImGui::GetCursorScreenPos();
    f.w = w;
    f.h = h;
    f.outlined = o.outlined;
    const bool lead = showsIcon(o.leadingIcon);
    f.inputX = f.p.x + (lead ? dp(52) : controlPadding(16));
    f.inputW = w - (f.inputX - f.p.x) - dp(52);

    const bool clicked = widgets::navButton("##field", {w, h});
    const bool dis = widgets::itemDisabled();
    const bool hov = ImGui::IsItemHovered();
    const bool focused = widgets::focusVisible();
    if (clicked) ImGui::OpenPopup("##menu");
    const bool open = ImGui::IsPopupOpen("##menu");
    field::drawFieldBackground(f, open, hov, dis);
    const bool has = *current >= 0 && *current < static_cast<int>(items.size());
    field::drawFieldDecor(f, field::requiredLabel(o.label, o.field.required), open, hov, has, o.error, dis,
                          o.leadingIcon, open ? "arrow_drop_up" : "arrow_drop_down", ImGui::GetID("##lbl"), false);
    if (has) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const Scheme& s = widgets::scheme();
        // Under a filled field's floating label: the center of a 24dp line 8dp above the bottom, closer in a shorter
        // field (field::filledLayout).
        float y = (o.label.empty() || o.outlined) ? f.p.y + h * 0.5f : f.p.y + field::filledLayout(h).lineCenter;
        dl->PushClipRect({f.inputX, f.p.y}, {f.inputX + f.inputW, f.p.y + h}, true);
        draw::drawTextV(dl, TextStyle::BodyLarge, f.inputX, y, dis ? widgets::disabledContent() : s.onSurface,
                        items[static_cast<std::size_t>(*current)]);
        dl->PopClipRect();
    }
    if (focused) focusRing(ImGui::GetWindowDrawList(), f.p, {f.p.x + w, f.p.y + h}, dp(widgets::shape().extraSmall));
    bool changed = false;
    // The menu and its rows are the skin's (NestedControls): a skin overriding menuItem() restyles them.
    const NestedControls& nested = NestedControls::current();
    if (nested.beginAnchoredMenu("##menu", f.p, {f.p.x + w, f.p.y + h}, w)) {
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            ImGui::PushID(i);
            const auto idx = static_cast<std::size_t>(i);
            MenuItemOptions row;
            row.label = items[idx];
            if (idx < icons.size()) row.icon = icons[idx];
            row.selected = i == *current;
            if (nested.menuItem("##it", row) && i != *current) {
                *current = i;
                changed = true;
            }
            if (i == *current && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
            ImGui::PopID();
        }
        nested.endAnchoredMenu();
    }
    if (!o.supporting.empty()) {
        field::drawSupporting({f.p.x, f.p.y + h}, w, o.supporting, o.error, dis);
        ImGui::Dummy({w, dp(20)});
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

} // namespace imlui::md
