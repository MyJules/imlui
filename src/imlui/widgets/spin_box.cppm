// Numeric field with decrement / increment icon buttons.
export module imlui.widgets.spin_box;

import std;

import imgui;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;
import imlui.widgets.field;
import imlui.widgets.slider;
import imlui.input.keyboard;

export namespace imlui::widgets {


/// What a spin box's buttons add or subtract for `step`: `step` when it is finite and positive, else its magnitude
/// when that is, else 1. A NaN step made the value NaN, a zero one did nothing (and still reported a change), a
/// negative one turned the buttons around.
[[nodiscard]] double spinStepSize(double step);
/// The value rules of spinBox(), shared with the other skins' spin boxes. `*v` is what the frame's text input left
/// (`old` before it); `steps` (-1, 0 or 1) button presses of spinStepSize(step) are added, as decimal numbers add up
/// (withoutBinaryNoise()). A value that isn't finite (typed "nan" or "inf") goes back to `old`; a changed value is
/// clamped to vmin..vmax, unless the range is empty (vmin > vmax or a NaN bound: like the Slider, the value is left
/// alone). Returns whether `*v` differs from `old`.
bool spinBoxApply(double* v, double old, int steps, double step, double vmin, double vmax);

/// Whether the spin box's input was being edited last frame, under the current ID scope (the box's PushID(id)): its
/// container is drawn before the input, to stay under its text.
[[nodiscard]] bool spinBoxFocused();
/// The input item of a spin box.
struct SpinBoxInput {
    bool active = false; ///< being edited
    bool hovered = false;
    bool disabled = false; ///< itemDisabled()
};
/// Submits the spin box's input ("##value") at the cursor, `width` wide, in the skin's pushed style: `*v` with
/// `decimals` decimals (spinBoxApply() then checks what was typed). Stores whether it is active, for spinBoxFocused().
/// While it is edited it asks for a number keyboard (with a decimal point when `decimals` > 0, and a minus key).
SpinBoxInput spinBoxInput(double* v, int decimals, float width);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

double spinStepSize(double step) {
    if (std::isfinite(step) && step > 0.0) return step;
    if (std::isfinite(step) && step < 0.0) return -step;
    return 1.0;
}

bool spinBoxApply(double* v, double old, int steps, double step, double vmin, double vmax) {
    if (!std::isfinite(*v)) *v = old;
    if (steps != 0) {
        const double by = static_cast<double>(steps) * spinStepSize(step);
        *v = withoutBinaryNoise(*v + by, std::max(std::abs(*v), std::abs(by)));
    }
    // A step on a value that isn't finite (a NaN bound to `value`) leaves it so: nothing to step from.
    if (!std::isfinite(*v)) *v = old;
    const auto same = [&] { return *v == old || (std::isnan(*v) && std::isnan(old)); };
    if (!same() && vmin <= vmax) *v = std::clamp(*v, vmin, vmax);
    return !same();
}

bool spinBoxFocused() { return ImGui::GetStateStorage()->GetBool(ImGui::GetID("##focused"), false); }

SpinBoxInput spinBoxInput(double* v, int decimals, float width) {
    ImGui::SetNextItemWidth(width);
    char fmt[16];
    std::snprintf(fmt, sizeof fmt, "%%.%df", std::max(0, decimals));
    ImGui::InputScalar("##value", ImGuiDataType_Double, v, nullptr, nullptr, fmt); // spinBoxApply() checks the value
    SpinBoxInput in;
    in.active = ImGui::IsItemActive();
    in.hovered = ImGui::IsItemHovered();
    in.disabled = itemDisabled();
    if (in.active) {
        keyboard::Options keys;
        keys.type = decimals > 0 ? keyboard::InputType::Decimal : keyboard::InputType::Number;
        keys.signedNumber = true;
        keys.action = keyboard::ImeAction::Done;
        keyboard::request(keys);
    }
    const ImGuiID focusedKey = ImGui::GetID("##focused");
    ImGui::GetStateStorage()->SetBool(focusedKey, in.active);
    windows::noteStorage(focusedKey);
    return in;
}

} // namespace imlui::widgets
