// The names a theme's raw ImGui overrides use: the ImGuiStyle fields its `style` can set and the ImGuiCol names
// of its `imguiColors`, with the checks Lua input goes through (imlui.lua.theme_table) and the setter the theme
// applies them with.
export module imlui.theme.style_fields;

import std;

import imgui;

export namespace imlui {

/// The largest Theme::spacing, Theme::shape radius and magnitude of a style value (dp, before the DPI scale).
inline constexpr float maxStyleValue = 10000.0f;

/// Whether a style field name is known (for validating Lua input).
[[nodiscard]] bool isStyleField(std::string_view name);
/// The ImGuiStyle field names a theme's `style` can override, in declaration order.
[[nodiscard]] std::vector<std::string_view> styleFieldNames();

/// Why `value` can't set ImGuiStyle field `name` ("" when it can, or when `name` isn't a field): a component that
/// isn't finite or whose magnitude exceeds maxStyleValue, an `Alpha` or `DisabledAlpha` outside 0..1, or a
/// `WindowMinSize` below 1 (ImGui asserts on those), or a text alignment (`WindowTitleAlign`, `ButtonTextAlign`,
/// `SelectableTextAlign`, `SeparatorTextAlign`: fractions) with a component outside 0..1. A scalar field uses `value.x`
/// only.
[[nodiscard]] std::string styleValueProblem(std::string_view name, ImVec2 value);

/// Sets ImGuiStyle field `name` of `style` to `value` (a scalar field takes `value.x`); nothing when `name` isn't a
/// field.
void setStyleField(ImGuiStyle& style, std::string_view name, ImVec2 value);
/// ImGuiStyle field `name` of `style` (a scalar field in `x`, `y` 0); {0, 0} when `name` isn't a field.
[[nodiscard]] ImVec2 styleField(const ImGuiStyle& style, std::string_view name);

/// Looks up an ImGuiCol index by its name ("WindowBg", "Text", ...); -1 if unknown.
[[nodiscard]] int imguiColorIndex(std::string_view name);

} // namespace imlui

module :private;

namespace imlui {

namespace {

using FloatField = float ImGuiStyle::*;
using VecField = ImVec2 ImGuiStyle::*;

struct StyleField {
    std::string_view name;
    std::variant<FloatField, VecField> member;
};

const StyleField styleFields[] = {
    {"Alpha", &ImGuiStyle::Alpha},
    {"DisabledAlpha", &ImGuiStyle::DisabledAlpha},
    {"WindowPadding", &ImGuiStyle::WindowPadding},
    {"WindowRounding", &ImGuiStyle::WindowRounding},
    {"WindowBorderSize", &ImGuiStyle::WindowBorderSize},
    {"WindowMinSize", &ImGuiStyle::WindowMinSize},
    {"WindowTitleAlign", &ImGuiStyle::WindowTitleAlign},
    {"ChildRounding", &ImGuiStyle::ChildRounding},
    {"ChildBorderSize", &ImGuiStyle::ChildBorderSize},
    {"PopupRounding", &ImGuiStyle::PopupRounding},
    {"PopupBorderSize", &ImGuiStyle::PopupBorderSize},
    {"FramePadding", &ImGuiStyle::FramePadding},
    {"FrameRounding", &ImGuiStyle::FrameRounding},
    {"FrameBorderSize", &ImGuiStyle::FrameBorderSize},
    {"ItemSpacing", &ImGuiStyle::ItemSpacing},
    {"ItemInnerSpacing", &ImGuiStyle::ItemInnerSpacing},
    {"CellPadding", &ImGuiStyle::CellPadding},
    {"IndentSpacing", &ImGuiStyle::IndentSpacing},
    {"ScrollbarSize", &ImGuiStyle::ScrollbarSize},
    {"ScrollbarRounding", &ImGuiStyle::ScrollbarRounding},
    {"GrabMinSize", &ImGuiStyle::GrabMinSize},
    {"GrabRounding", &ImGuiStyle::GrabRounding},
    {"TabRounding", &ImGuiStyle::TabRounding},
    {"TabBorderSize", &ImGuiStyle::TabBorderSize},
    {"TabBarBorderSize", &ImGuiStyle::TabBarBorderSize},
    {"TabBarOverlineSize", &ImGuiStyle::TabBarOverlineSize},
    {"ButtonTextAlign", &ImGuiStyle::ButtonTextAlign},
    {"SelectableTextAlign", &ImGuiStyle::SelectableTextAlign},
    {"SeparatorTextBorderSize", &ImGuiStyle::SeparatorTextBorderSize},
    {"SeparatorTextAlign", &ImGuiStyle::SeparatorTextAlign},
    {"SeparatorTextPadding", &ImGuiStyle::SeparatorTextPadding},
};

} // namespace

bool isStyleField(std::string_view name) {
    for (const auto& f : styleFields)
        if (f.name == name) return true;
    return false;
}

std::vector<std::string_view> styleFieldNames() {
    std::vector<std::string_view> names;
    for (const auto& f : styleFields) names.push_back(f.name);
    return names;
}

std::string styleValueProblem(std::string_view name, ImVec2 value) {
    const auto field = std::ranges::find(styleFields, name, &StyleField::name);
    if (field == std::ranges::end(styleFields)) return {};
    const bool scalar = std::holds_alternative<FloatField>(field->member);
    for (const float v : {value.x, value.y}) {
        if (!std::isfinite(v)) return "not a finite number";
        if (std::abs(v) > maxStyleValue) return "larger than " + std::to_string(static_cast<int>(maxStyleValue));
        if (scalar) break;
    }
    const auto fraction = [](float v) { return v >= 0.0f && v <= 1.0f; };
    if ((name == "Alpha" || name == "DisabledAlpha") && !fraction(value.x)) return "must be in 0..1";
    // The text alignments: fractions of the free space (0 left or top, 1 right or bottom).
    if (name.ends_with("Align") && !(fraction(value.x) && fraction(value.y))) return "must be in 0..1";
    if (name == "WindowMinSize" && !(value.x >= 1.0f && value.y >= 1.0f)) return "must be at least 1";
    return {};
}

void setStyleField(ImGuiStyle& style, std::string_view name, ImVec2 value) {
    for (const auto& f : styleFields) {
        if (f.name != name) continue;
        if (const auto* fp = std::get_if<FloatField>(&f.member))
            style.*(*fp) = value.x;
        else
            style.*std::get<VecField>(f.member) = value;
    }
}

ImVec2 styleField(const ImGuiStyle& style, std::string_view name) {
    const auto field = std::ranges::find(styleFields, name, &StyleField::name);
    if (field == std::ranges::end(styleFields)) return {0.0f, 0.0f};
    if (const auto* fp = std::get_if<FloatField>(&field->member)) return {style.*(*fp), 0.0f};
    return style.*std::get<VecField>(field->member);
}

int imguiColorIndex(std::string_view name) {
    for (int i = 0; i < ImGuiCol_COUNT; ++i)
        if (name == ImGui::GetStyleColorName(i)) return i;
    return -1;
}

} // namespace imlui
