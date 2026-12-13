// The current theme as the Material widgets read it: its scheme and shape scale, colors converted for the draw
// list, and the disabled colors.
//
// Disabled state: widgets detect ImGui::BeginDisabled() through the item
// flags and switch to Material's disabled colors (onSurface @ 12% container,
// @ 38% content) instead of ImGui's global alpha.
//
// Inert scopes (beginInert): items take no input, through the same item flag, but don't look disabled: an element
// that plays its `exit` (imlui.types.presence) fades out as it was. The flag can't tell them apart, so a scope
// remembers ImGui's disabled stack depth when it began: the items look disabled only inside a BeginDisabled() opened
// since (or one the scope began in). The disabled flag doesn't release an item that is active already (a focused
// TextField would keep typing): an active item submitted inside the scope (ImGui's ActiveIdIsAlive) is released when it
// ends.
export module imlui.widgets.theme_access;

import std;

import imgui;
import imlui.color;
import imlui.theme.scheme;
import imlui.theme.theme;

export namespace imlui::widgets {

/// Color scheme of the current theme.
[[nodiscard]] const Scheme& scheme();
/// Shape scale of the current theme.
[[nodiscard]] const Theme::Shape& shape();

/// Converts without ImGui's style alpha: disabled colors are explicit.
[[nodiscard]] ImU32 col(Color c);

/// True when the last submitted item is disabled (not only inert).
[[nodiscard]] bool itemDisabled();
/// Whether the disabled item flag, set now, is only an inert scope's: the items then don't look disabled.
[[nodiscard]] bool inertOnly();
/// Whether ImGui's disabled alpha (Style.DisabledAlpha, which BeginDisabled() multiplies into Style.Alpha) applies
/// now: a BeginDisabled() dims only where the disabled item flag wasn't set yet, so not inside an inert scope that
/// began outside any disabled one, even in a BeginDisabled() of its own. For a control that draws its disabled look in
/// explicit colors and undoes ImGui's dimming on what ImGui draws for it.
[[nodiscard]] bool disabledDimmed();

/// Begins a scope whose items take no input (ImGuiItemFlags_Disabled, without BeginDisabled()'s alpha) and don't look
/// disabled (itemDisabled() is false in it). End it with endInert(), in the same window.
void beginInert();
void endInert();
/// How many inert scopes are open: to restore with restoreInertDepth() when an error cut a render pass short (ImGui's
/// own item flag stack is recovered by then).
[[nodiscard]] std::size_t inertDepth();

/// Places the next tooltip window (call right before BeginTooltip) at the last item instead of at the mouse: centered
/// on it, `gap` pixels above it (`above`) or below, on the other side when the item's viewport has no room there, and
/// kept inside that viewport. `size` is the tooltip's whole size, padding included.
void placeTooltip(ImVec2 size, bool above, float gap);
void restoreInertDepth(std::size_t depth);

[[nodiscard]] Color disabledContent();
[[nodiscard]] Color disabledContainer();

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

const Scheme& scheme() { return theme().scheme; }
const Theme::Shape& shape() { return theme().shape; }

ImU32 col(Color c) { return ImGui::ColorConvertFloat4ToU32(c.vec4()); }

namespace {

/// An open inert scope: ImGui's disabled stack depth when it began, or -1 when it began in a BeginDisabled() (its
/// items look disabled, as they did); and ImGui's ActiveIdIsAlive then (0 inside, so its end tells whether the active
/// item was submitted inside).
struct InertScope {
    int disabledDepth = 0;
    ImGuiID alive = 0;
};
std::vector<InertScope> inertScopes; // main thread only

} // namespace

bool inertOnly() {
    return !inertScopes.empty() && inertScopes.back().disabledDepth == ImGui::GetCurrentContext()->DisabledStackSize;
}

bool disabledDimmed() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if ((g.CurrentItemFlags & ImGuiItemFlags_Disabled) == 0 || g.DisabledStackSize == 0) return false;
    // The flag was set by a BeginDisabled() before the outermost inert scope (-1: it began disabled), or there is none.
    return inertScopes.empty() || inertScopes.front().disabledDepth == -1;
}

bool itemDisabled() { return (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0 && !inertOnly(); }

void beginInert() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const bool disabled = (g.CurrentItemFlags & ImGuiItemFlags_Disabled) != 0 && !inertOnly();
    inertScopes.push_back({disabled ? -1 : g.DisabledStackSize, g.ActiveIdIsAlive});
    g.ActiveIdIsAlive = 0;
    ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
}

void endInert() {
    ImGui::PopItemFlag();
    if (inertScopes.empty()) return;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    // The active item was submitted inside: it takes no input any more.
    if (g.ActiveId != 0 && g.ActiveIdIsAlive == g.ActiveId) ImGui::ClearActiveID();
    if (inertScopes.back().alive != 0) g.ActiveIdIsAlive = inertScopes.back().alive;
    inertScopes.pop_back();
}

std::size_t inertDepth() { return inertScopes.size(); }

void placeTooltip(ImVec2 size, bool above, float gap) {
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const ImGuiViewport* vp = ImGui::GetWindowViewport();
    const ImVec2 lo = vp->WorkPos, hi = {vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y};
    const float overY = min.y - gap - size.y, underY = max.y + gap;
    const bool fitsOver = overY >= lo.y, fitsUnder = underY + size.y <= hi.y;
    float y = above ? (fitsOver || !fitsUnder ? overY : underY) : (fitsUnder || !fitsOver ? underY : overY);
    y = std::clamp(y, lo.y, std::max(lo.y, hi.y - size.y));
    float x = (min.x + max.x - size.x) * 0.5f;
    x = std::clamp(x, lo.x, std::max(lo.x, hi.x - size.x));
    ImGui::SetNextWindowPos({std::floor(x), std::floor(y)}, ImGuiCond_Always);
}

void restoreInertDepth(std::size_t depth) {
    if (inertScopes.size() > depth) inertScopes.resize(depth);
}

Color disabledContent() {
    if (const auto& contrast = theme().contrast) return contrast->disabledText;
    return scheme().onSurface.withAlpha(0.38f);
}
Color disabledContainer() { return scheme().onSurface.withAlpha(0.12f); }

} // namespace imlui::widgets
