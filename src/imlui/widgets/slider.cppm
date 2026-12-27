// Material slider with value label while dragging.
export module imlui.widgets.slider;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.lua.errors;
import imlui.runtime.focus_keys;
import imlui.runtime.touch_scroll;
import imlui.widgets.common;
import imlui.widgets.value_format;
import imlui.diag.cache_registry;

export namespace imlui::widgets {

/// slider()'s format check, shared with the other skins' sliders: `format` when isValidFloatFormat(), else
/// defaultValueFormat, an invalid format being reported once (whichever slider meets it first).
[[nodiscard]] const char* checkedSliderFormat(const char* format);
/// A slider's value as its value label shows it: `v` printed with checkedSliderFormat(`valueFormat`) into `buf`
/// (truncated to fit, empty when printing fails). Returns `buf`.
const char* formatSliderValue(std::span<char> buf, const char* valueFormat, double v);
/// The text of a slider's value label: `v` as `format` says.
[[nodiscard]] std::string sliderLabel(const ValueFormat& format, double v);
/// slider()'s snapping: `vmin + k * step` for the step nearest to `v` and at most `vmax`, withoutBinaryNoise().
/// `step` > 0, the range finite and not empty.
[[nodiscard]] double snapToStep(double v, double vmin, double vmax, double step);
/// `v`, the sum of decimal numbers as large as `magnitude`, as a decimal sum would give it: without the noise of the
/// binary one (0.1 * 3 = 0.30000000000000004, 0.3 - 0.1 * 3 = -5.6e-17), and never -0. Its digits are rounded to the
/// 15 a double keeps of `magnitude`.
[[nodiscard]] double withoutBinaryNoise(double v, double magnitude);

/// A slider's range and step as slider() reads them; the value logic below is every skin's slider's.
struct SliderRange {
    double vmin = 0, vmax = 0;
    double range = 0;    ///< vmax - vmin
    double step = 0;     ///< > 0, or 0: continuous (also for a step that isn't finite)
    bool ranged = false; ///< the range is finite and not empty; else the value is left alone
};
[[nodiscard]] SliderRange sliderRange(double vmin, double vmax, double step);
/// Moves `*v` to the value under `mouseX` on a track from `x0` to `x1`: snapped to the step, clamped to the range,
/// written only when it differs. Returns whether it did; nothing happens without a range. The pointer is on whole
/// pixels (ImGui floors it), so the track is measured in whole pixels too: a slider laid out at half a pixel gives the
/// values one at a whole pixel does.
bool sliderDragTo(double* v, const SliderRange& r, float mouseX, float x0, float x1);
/// Whether the last item, a slider held down (`active`), follows the pointer this frame: the pointer's x while it
/// drags, none otherwise. A touch press that a scroll view may still take (touch::pressHeld()) doesn't drag yet, so a
/// scrolling drag doesn't move the slider; lifted without scrolling, the tap is applied on release.
[[nodiscard]] std::optional<float> sliderPointerX(bool active);
/// Where `v` lies on the track, 0..1 (0 without a range).
[[nodiscard]] float sliderFraction(double v, const SliderRange& r);
/// The last tick on a track `length` pixels long: ticks 0..sliderStops() mark the whole steps inside the range (range
/// 1, step 0.4: 0, 0.4, 0.8); -1 when there are none (continuous, no range, more than 40 steps, or steps less than
/// sliderStopGapDp apart).
[[nodiscard]] int sliderStops(const SliderRange& r, float length);
/// The least distance between two ticks: closer, they make a dashed line of the track.
inline constexpr float sliderStopGapDp = 4.0f;
/// Where tick `i` lies on the track, 0..1.
[[nodiscard]] float sliderStopAt(const SliderRange& r, int i);
/// The keyboard of the last item, a slider, while it has the nav focus (after Tab, the arrows, or a click) and isn't
/// disabled or inert (beginInert: an exiting element): Left/Right step `*v` down/up by the step (a hundredth of the
/// range when continuous), PageDown/PageUp by a tenth of the range (whole steps, at least one), Home/End go to the
/// ends. The slider owns those keys meanwhile, so they don't move the nav focus; Up/Down and Tab still do. After a
/// click, before a key showed its focus ring, a Shortcut element on one of them comes first
/// (imlui.runtime.focus_keys); Space and Enter, which do nothing here, are always the Shortcuts'. A key press shows the
/// focus indicator. Writes `*v` (snapped and clamped like sliderDragTo()) and returns true only when it
/// changed; nothing happens without a range.
bool sliderKeys(double* v, const SliderRange& r);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

namespace {

/// Formats already reported as invalid, so each is reported once rather than every frame.
std::unordered_set<std::string> reportedFormats;

} // namespace

const char* checkedSliderFormat(const char* format) {
    if (isValidFloatFormat(format)) return format;
    if (reportedFormats.emplace(format).second)
        luaui::reportError(
            std::format("Slider: invalid format \"{}\" (expected one %f, %e or %g conversion); using \"{}\"", format,
                        defaultValueFormat));
    return defaultValueFormat;
}

const char* formatSliderValue(std::span<char> buf, const char* valueFormat, double v) {
    if (buf.empty()) return "";
    const char* format = checkedSliderFormat(valueFormat);
    // The format is the Slider's `format` prop, chosen by the script, so it can't be a literal.
    // checkedSliderFormat() only lets through a format with exactly one floating conversion (and `%%`), which
    // matches the one double argument, so -Wformat-nonliteral is off for this call only.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-nonliteral"
    if (std::snprintf(buf.data(), buf.size(), format, v) < 0) buf[0] = char{};
#pragma clang diagnostic pop
    return buf.data();
}

std::string sliderLabel(const ValueFormat& format, double v) {
    if (format.text)
        if (std::optional<std::string> text = format.text(v)) return std::move(*text);
    if (*format.printf == '\0') return {};
    std::array<char, 64> buf{};
    return formatSliderValue(buf, format.printf, v);
}

double withoutBinaryNoise(double v, double magnitude) {
    // Counted from the largest number: where the sum is small, its noise is still that one's.
    constexpr int digits = std::numeric_limits<double>::digits10;
    if (!std::isfinite(v) || !std::isfinite(magnitude) || magnitude == 0.0) return v;
    const int decimals = digits - 1 - static_cast<int>(std::floor(std::log10(std::abs(magnitude))));
    if (decimals <= 0) return v; // whole numbers: they have no noise
    std::array<char, 512> buf{}; // a double has up to 324 decimals before its first digit
    if (std::snprintf(buf.data(), buf.size(), "%.*f", decimals, v) < 0) return v;
    return std::strtod(buf.data(), nullptr) + 0.0; // -0 + 0 is 0
}

/// `vmin + k * step` for the step nearest to `v` and at most `vmax`, withoutBinaryNoise().
double snapToStep(double v, double vmin, double vmax, double step) {
    // The last whole step in the range; the small slack keeps it when the division comes out just below a whole
    // number (1 / 0.1 = 9.999...), as for the ticks.
    const double last = std::floor((vmax - vmin) / step + 1e-6);
    const double steps = std::clamp(std::round((v - vmin) / step), 0.0, last) * step;
    return withoutBinaryNoise(vmin + steps, std::max(std::abs(vmin), steps));
}

SliderRange sliderRange(double vmin, double vmax, double step) {
    SliderRange r;
    r.vmin = vmin;
    r.vmax = vmax;
    // inf - inf is NaN and inf - x is inf: a finite, positive range means finite bounds too.
    r.range = vmax - vmin;
    r.ranged = std::isfinite(r.range) && r.range > 0;
    r.step = std::isfinite(step) && step > 0 ? step : 0.0;
    return r;
}

std::optional<float> sliderPointerX(bool active) {
    if (active && ImGui::IsMouseDown(ImGuiMouseButton_Left) && !touch::pressHeld()) return ImGui::GetMousePos().x;
    if (ImGui::IsItemDeactivated() && touch::heldTap()) return ImGui::GetMousePos().x;
    return std::nullopt;
}

bool sliderDragTo(double* v, const SliderRange& r, float mouseX, float x0, float x1) {
    if (!r.ranged) return false;
    // Floored as the pointer is; the slack keeps a start that rounding errors left just below a whole pixel.
    const float start = std::floor(x0 + 0.01f), length = std::max(1.0f, std::round(x1 - x0));
    const float mt = std::clamp((mouseX - start) / length, 0.0f, 1.0f);
    double nv = r.vmin + static_cast<double>(mt) * r.range;
    if (r.step > 0) nv = snapToStep(nv, r.vmin, r.vmax, r.step);
    nv = std::clamp(nv, r.vmin, r.vmax); // the last step's slack
    if (nv == *v) return false;
    *v = nv;
    return true;
}

float sliderFraction(double v, const SliderRange& r) {
    return r.ranged ? static_cast<float>(std::clamp((v - r.vmin) / r.range, 0.0, 1.0)) : 0.0f;
}

int sliderStops(const SliderRange& r, float length) {
    if (!(r.step > 0 && r.ranged && r.range / r.step <= 40)) return -1;
    if (static_cast<double>(length) * r.step / r.range < static_cast<double>(dp(sliderStopGapDp)) - 1e-3) return -1;
    // The small slack keeps the last tick when the division comes out just below a whole number (1 / 0.1 = 9.999...).
    return static_cast<int>(std::floor(r.range / r.step + 1e-6));
}

float sliderStopAt(const SliderRange& r, int i) {
    return static_cast<float>(std::min(1.0, static_cast<double>(i) * r.step / r.range));
}

bool sliderKeys(double* v, const SliderRange& r) {
    focus_keys::leaveActivation();
    // The item flag itself, not itemDisabled(): an inert scope (an exiting element) takes no input either. ImGui keeps
    // a disabled item's nav focus, and IsItemFocused() / IsKeyPressed() don't read the flag.
    if (!r.ranged || (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0 || !ImGui::IsItemFocused()) return false;
    constexpr std::array keys{ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_Home,
                              ImGuiKey_End,       ImGuiKey_PageUp,     ImGuiKey_PageDown};
    // Every key each frame: taken now, the nav (in the next NewFrame) leaves it to the slider.
    ImGuiKey hit = ImGuiKey_None;
    for (const ImGuiKey key : keys)
        if (focus_keys::take(key) && ImGui::IsKeyPressed(key) && hit == ImGuiKey_None) hit = key;
    if (hit == ImGuiKey_None) return false;
    const double small = r.step > 0 ? r.step : r.range / 100.0;
    const double large = r.step > 0 ? r.step * std::max(1.0, std::round(r.range / r.step / 10.0)) : r.range / 10.0;
    const double from = std::clamp(*v, r.vmin, r.vmax);
    double nv = from;
    if (hit == ImGuiKey_LeftArrow)
        nv = from - small;
    else if (hit == ImGuiKey_RightArrow)
        nv = from + small;
    else if (hit == ImGuiKey_PageDown)
        nv = from - large;
    else if (hit == ImGuiKey_PageUp)
        nv = from + large;
    else if (hit == ImGuiKey_Home)
        nv = r.vmin;
    else // End
        nv = r.vmax;
    ImGui::SetNavCursorVisible(true);
    if (r.step > 0) nv = snapToStep(nv, r.vmin, r.vmax, r.step);
    nv = std::clamp(nv, r.vmin, r.vmax);
    if (nv == *v) return false;
    *v = nv;
    return true;
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredFormats =
    diag::registerCache("slider.reportedFormats", diag::Bound::perState(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = reportedFormats.size()}; });

} // namespace

} // namespace imlui::widgets
