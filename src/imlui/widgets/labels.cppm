// ImGui labels and window names: the visible part of a "Text##id" label, and names for top-level windows that are
// unique per ID scope.
export module imlui.widgets.labels;

import std;

import imgui;

export namespace imlui::widgets {

/// End of the visible part of an ImGui label ("Text##id" -> "Text").
[[nodiscard]] const char* labelEnd(const char* label);
/// Visible part of an ImGui label ("Text##id" -> "Text").
[[nodiscard]] std::string_view visibleLabel(const char* label);

/// Name for a top-level window or a modal popup owned by the current ID scope: "label###id<hash>". ImGui names
/// top-level windows by their name alone, ignoring the ID stack, so the hash of `id` in the current scope (an
/// element renders inside its node's scope) keeps two instances apart. It doesn't depend on `label`, so the window
/// keeps its position, size and popup state across frames and title changes.
[[nodiscard]] std::string scopedWindowName(std::string_view label, std::string_view id);
/// scopedWindowName("", id) in a fixed buffer, for a window named every frame without a title: "###id<hash>" with no
/// allocation (a std::string of it is past the small-string buffer). An `id` longer than 40 characters is cut in the
/// name (the hash still covers all of it).
[[nodiscard]] std::array<char, 64> scopedWindowId(std::string_view id);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

const char* labelEnd(const char* label) {
    std::string_view sv{label};
    auto pos = sv.find("##");
    return label + (pos == std::string_view::npos ? sv.size() : pos);
}

std::string_view visibleLabel(const char* label) {
    return {label, static_cast<std::size_t>(labelEnd(label) - label)};
}

std::string scopedWindowName(std::string_view label, std::string_view id) {
    return std::format("{}###{}{:08X}", label, id, ImGui::GetID(id.data(), id.data() + id.size()));
}

std::array<char, 64> scopedWindowId(std::string_view id) {
    std::array<char, 64> name{};
    const int shown = static_cast<int>(std::min<std::size_t>(id.size(), 40));
    const ImGuiID hash = ImGui::GetID(id.data(), id.data() + id.size());
    std::snprintf(name.data(), name.size(), "###%.*s%08X", shown, id.data(), hash);
    return name;
}

} // namespace imlui::widgets
