// The widgets' animation: the animation core (imlui.runtime.animation: animate(), tween(), spring(), animateColor(),
// re-exported) and the Material hover/press state layer made of one.
export module imlui.widgets.animation;

import std;

import imgui;
export import imlui.runtime.animation;

export namespace imlui::md {

/// Hover/press state-layer opacity (Material: 8% hover, 10% pressed), animated.
float stateLayer(ImGuiID id, bool hovered, bool active);

} // namespace imlui::md

module :private;

namespace imlui::md {

float stateLayer(ImGuiID id, bool hovered, bool active) {
    return animate(id + 0x5157, active ? 0.10f : (hovered ? 0.08f : 0.0f), 22.0f);
}

} // namespace imlui::md
