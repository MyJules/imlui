// Material's dock look (imlui_feature_look(docking material)): linked into a program that has both the docking and the
// Material skin, or a skin built on it (BASE material). Material 3's pane layout: each area is a pane of a Window's
// background (surfaceContainerLow) with the shape scale's medium corners (12dp) on the app's background, the gaps
// between them (ImGui's DockingSeparatorSize, the theme's `spacing`, 8dp) just that background; secondary tabs (a 2dp
// primary line under the selected tab's whole width) over a 1dp outlineVariant divider, the label in Title Small,
// onSurface selected and onSurfaceVariant not, the state layer (onSurface, primary when selected) of 8% hovered and
// 10% pressed, the focus ring inside the tab; a hovered splitter shows a 4dp primary pill, 40dp long (48dp dragged);
// a floating group has a floating Window's outline. Drawn with the active MaterialSkin's tokens (a subclass's
// included), else with the theme's Material ones. A skin built on Material that docks its own way derives from
// MaterialDockLook and registers its own (registerLook()).
export module imlui.features.docking.looks.material;

import std;

import imgui;
import imlui.color;
import imlui.features.docking.look;
import imlui.features.linked;
import imlui.skin;
import imlui.skin.material.common;
import imlui.skin.material.design;
import imlui.skin.material.material_skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;

export namespace imlui::docking {

/// Material 3's pane layout (see above).
class MaterialDockLook : public DockLook {
public:
    [[nodiscard]] DockChrome chrome() const override;
    void tab(ImDrawList* dl, const DockTab& tab) const override;
    void floatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const override;
};

} // namespace imlui::docking

export namespace imlui::docking::looks::material {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "docking", .skin = "material", .make = &make};

} // namespace imlui::docking::looks::material

module :private;

namespace imlui::docking {

namespace {

/// Makes the active skin's Material tokens (a MaterialSkin's, its subclass's included; else the theme's) the ones the
/// md:: helpers read, for its duration.
class MaterialScope {
public:
    MaterialScope() {
        if (const auto* m = dynamic_cast<const MaterialSkin*>(&skin()))
            md::pushTokens(m->tokens(), m->look());
        else
            md::pushTokens(skin().tokens(), imlui::material::themeLook());
    }
    ~MaterialScope() { md::popTokens(); }
    MaterialScope(const MaterialScope&) = delete;
    MaterialScope& operator=(const MaterialScope&) = delete;
};

} // namespace

DockChrome MaterialDockLook::chrome() const {
    const MaterialScope scope;
    const Scheme& s = widgets::scheme();
    const ImVec4& windowBg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    return {.pane = skin().windowChrome().background,
            .paneRounding = dp(widgets::shape().medium),
            .background = skin().applicationBackground().value_or(Color{windowBg.x, windowBg.y, windowBg.z, windowBg.w}),
            .dockSpace = std::nullopt, // the app's background shows
            .divider = s.outlineVariant,
            .dividerSize = std::max(1.0f, std::round(dp(1))),
            .indicator = s.primary,
            .indicatorSize = std::max(1.0f, std::round(dp(2))),
            .indicatorInset = 0.0f,
            .indicatorRounding = 0.0f,
            .handle = s.primary.withAlpha(0.6f),
            .handleActive = s.primary,
            .handleSize = dp(4),
            .handleLength = dp(40),
            .handleActiveLength = dp(48)};
}

void MaterialDockLook::tab(ImDrawList* dl, const DockTab& tab) const {
    const MaterialScope scope;
    const Scheme& s = widgets::scheme();
    const float layer = md::stateLayer(tab.id, tab.hovered, tab.pressed);
    if (layer > 0)
        draw::fillRoundRect(dl, tab.min, tab.max, 0.0f, (tab.selected ? s.primary : s.onSurface).withAlpha(layer));
    const Color fg = tab.selected ? s.onSurface : s.onSurfaceVariant;
    constexpr TextStyle style = TextStyle::TitleSmall;
    // Centered in its room when it fits (ImGui sized the tab for its own font), else cut with an ellipsis.
    const float room = tab.labelMax - tab.labelMin, w = draw::measure(style, tab.label).x;
    const float x = w < room ? std::round(tab.labelMin + (room - w) * 0.5f) : tab.labelMin;
    draw::drawTextFit(dl, style, {x, draw::textTop(style, (tab.min.y + tab.max.y) * 0.5f)}, room, fg, tab.label);
    if (tab.closeButton) {
        const ImVec2 c{(tab.closeMin.x + tab.closeMax.x) * 0.5f, (tab.closeMin.y + tab.closeMax.y) * 0.5f};
        const float side = tab.closeMax.x - tab.closeMin.x;
        if (tab.closeHovered || tab.closePressed)
            draw::fillCircle(dl, c, side * 0.5f + dp(2),
                             s.onSurface.withAlpha(tab.closePressed ? md::look().pressedOpacity
                                                                    : md::look().hoverOpacity));
        draw::drawIcon(dl, "close", c, side / dp(1.0f), fg);
    }
    if (tab.focused) {
        // Inside the tab: its tab bar clips what lies outside.
        const float in = md::focusRingWidth() + md::focusRingOffset();
        md::focusRing(dl, {tab.min.x + in, tab.min.y + in}, {tab.max.x - in, tab.max.y - in}, 0.0f);
    }
}

void MaterialDockLook::floatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const {
    const Skin::WindowChrome w = skin().windowChrome();
    if (w.borderSize > 0) draw::strokeRoundRect(dl, a, b, radius, w.border, std::max(1.0f, std::round(w.borderSize)));
}

} // namespace imlui::docking

namespace imlui::docking::looks::material {

std::unique_ptr<FeatureLook> make() { return std::make_unique<MaterialDockLook>(); }

} // namespace imlui::docking::looks::material
