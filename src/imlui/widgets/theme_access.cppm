// The current theme as the Material widgets read it: its scheme and shape scale, colors converted for the draw
// list, and the disabled colors.
//
// Disabled state: widgets detect ImGui::BeginDisabled() through the item
// flags and switch to Material's disabled colors (onSurface @ 12% container,
// @ 38% content) instead of ImGui's global alpha.
//
// Inert scopes (beginInert): items take no input, through the same item flag, but don't look disabled: an element
// that plays its `exit` (imlui.ui.presence) fades out as it was. The flag can't tell them apart, so a scope remembers
// ImGui's disabled stack depth when it began: the items look disabled only inside a BeginDisabled() opened since (or
// one the scope began in).
export module imlui.widgets.theme_access;

import std;

import imgui;
import imlui.color;
import imlui.theme.scheme;
import imlui.theme.theme;

export namespace imlui::md {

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

/// Begins a scope whose items take no input (ImGuiItemFlags_Disabled, without BeginDisabled()'s alpha) and don't look
/// disabled (itemDisabled() is false in it). End it with endInert(), in the same window.
void beginInert();
void endInert();
/// How many inert scopes are open: to restore with restoreInertDepth() when an error cut a render pass short (ImGui's
/// own item flag stack is recovered by then).
[[nodiscard]] std::size_t inertDepth();
void restoreInertDepth(std::size_t depth);

[[nodiscard]] Color disabledContent();
[[nodiscard]] Color disabledContainer();

} // namespace imlui::md

module :private;

namespace imlui::md {

const Scheme& scheme() { return theme().scheme; }
const Theme::Shape& shape() { return theme().shape; }

ImU32 col(Color c) { return ImGui::ColorConvertFloat4ToU32(c.vec4()); }

namespace {

/// The open inert scopes: each one's ImGui disabled stack depth when it began, or -1 when it began in a
/// BeginDisabled() (its items look disabled, as they did). Main thread only.
std::vector<int> inertScopes;

} // namespace

bool inertOnly() { return !inertScopes.empty() && inertScopes.back() == ImGui::GetCurrentContext()->DisabledStackSize; }

bool itemDisabled() { return (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0 && !inertOnly(); }

void beginInert() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const bool disabled = (g.CurrentItemFlags & ImGuiItemFlags_Disabled) != 0 && !inertOnly();
    inertScopes.push_back(disabled ? -1 : g.DisabledStackSize);
    ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
}

void endInert() {
    ImGui::PopItemFlag();
    if (!inertScopes.empty()) inertScopes.pop_back();
}

std::size_t inertDepth() { return inertScopes.size(); }

void restoreInertDepth(std::size_t depth) {
    if (inertScopes.size() > depth) inertScopes.resize(depth);
}

Color disabledContent() { return scheme().onSurface.withAlpha(0.38f); }
Color disabledContainer() { return scheme().onSurface.withAlpha(0.12f); }

} // namespace imlui::md
