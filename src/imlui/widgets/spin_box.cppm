// Numeric field with decrement / increment icon buttons.
//
// The number is typed in imlui's own text editor (widgets::textEditor), as ImGui's InputScalar did it before: shown
// with `decimals` decimals ("%.<decimals>f"), all of it selected when the editing begins, and read back only when the
// editing ends (Enter, Tab, a click elsewhere, the window losing the focus; Escape puts the text it began with back,
// and that is read), as InputScalar without ImGuiItemFlags_LiveEditOnInputScalar. What is read is the number at the
// text's start, as sscanf's %lf reads it (spinBoxParse()); a text without one leaves the value alone. Only what a
// number is written with may be typed: digits, a decimal point (',' as '.'), signs and an exponent.
export module imlui.widgets.spin_box;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.runtime.focus_request;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;
import imlui.widgets.field;
import imlui.widgets.slider;
import imlui.widgets.text_editor;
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
/// `decimals` decimals, the number typed written to `*v` when the editing ends (spinBoxApply() then checks it). Stores
/// whether it is active, for spinBoxFocused(). While it is edited it asks for a number keyboard (with a decimal point
/// when `decimals` > 0, and a minus key).
SpinBoxInput spinBoxInput(double* v, int decimals, float width);
/// `v` as a spin box shows it: `decimals` decimals (at least 0), as printf's "%.<decimals>f".
[[nodiscard]] std::string spinBoxText(double v, int decimals);
/// The number a spin box's text starts with, as ImGui's InputScalar read it (sscanf's "%lf"): blanks before it
/// skipped, a ',' read as a decimal point, the longest number at the start (the rest ignored); nullopt when it starts
/// with none or the number is out of a double's range. "inf" and "nan" are numbers (spinBoxApply() drops them).
[[nodiscard]] std::optional<double> spinBoxParse(std::string_view text);
/// Whether `c` may be typed in a spin box: what a number is written with (digits, '.', ',', '+', '-', 'e', 'E').
[[nodiscard]] bool spinBoxTypable(char32_t c);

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

namespace {

/// The text of the spin box being edited: kept from frame to frame while it is (the editor writes it back each frame),
/// and on the frame the editing ends, when it is read.
struct SpinEdit {
    ImGuiID id = 0;
    std::uint64_t context = 0;
    int frame = 0;
    std::string text;
};
SpinEdit spinEdit;
/// The text of a spin box not being edited, its buffer handed from box to box and frame to frame: formatting into it
/// (std::format_to) costs no allocation, where std::format made a new string for every box every frame.
std::string spinShown;

/// spinBoxText() into `out`, replacing what it held and keeping its capacity.
void spinBoxTextInto(std::string& out, double v, int decimals) {
    out.clear();
    std::format_to(std::back_inserter(out), "{:.{}f}", v, std::max(0, decimals));
}

} // namespace

std::string spinBoxText(double v, int decimals) {
    std::string s;
    spinBoxTextInto(s, v, decimals);
    return s;
}

bool spinBoxTypable(char32_t c) {
    return (c >= U'0' && c <= U'9') || c == U'.' || c == U',' || c == U'+' || c == U'-' || c == U'e' || c == U'E';
}

std::optional<double> spinBoxParse(std::string_view text) {
    std::string s{text};
    std::ranges::replace(s, ',', '.');
    std::size_t at = s.find_first_not_of(" \t");
    if (at == std::string::npos) return std::nullopt;
    // A '+' sign, which from_chars doesn't take; not before another sign (sscanf reads none then).
    if (s[at] == '+') {
        ++at;
        if (at < s.size() && (s[at] == '+' || s[at] == '-')) return std::nullopt;
    }
    double v = 0.0;
    const auto [end, error] = std::from_chars(s.data() + at, s.data() + s.size(), v);
    if (error != std::errc{}) return std::nullopt;
    return v;
}

SpinBoxInput spinBoxInput(double* v, int decimals, float width) {
    const ImGuiID id = ImGui::GetID("##value");
    const std::uint64_t context = contextKey();
    const int frame = ImGui::GetFrameCount();
    // The text being edited (or that was, last frame: the editing may have ended before this call, by Tab or a lost
    // focus), else the value.
    const bool kept = spinEdit.id == id && spinEdit.context == context && frame - spinEdit.frame <= 1;
    std::string text;
    if (kept) {
        text = std::move(spinEdit.text);
    } else {
        text = std::move(spinShown);
        spinBoxTextInto(text, *v, decimals);
    }
    TextEditorOptions o;
    o.selectAllOnActivate = true; // as InputScalar: the text all selected as the editing begins
    o.filter = spinBoxTypable;
    // Asked for the focus while it is edited: it has it. Left to ImGui, the request would show the focus indicator.
    if (ImGui::GetActiveID() == id) static_cast<void>(focus::take());
    textEditor("##value", text, width, o);
    if (ImGui::IsItemActive()) {
        spinEdit = {.id = id, .context = context, .frame = frame, .text = std::move(text)};
    } else {
        if (kept && ImGui::IsItemDeactivated()) {
            if (const std::optional<double> typed = spinBoxParse(text)) *v = *typed; // spinBoxApply() checks it
        }
        if (spinEdit.id == id) spinEdit = {};
        spinShown = std::move(text); // its buffer, for the next box
    }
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
