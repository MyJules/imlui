// The AudioPlayer's transport (`controls = true`): a play / pause icon button, the time played, a position slider and
// the length, in a row. Composed only of the active skin's core controls (Skin::iconButton, Skin::slider) and the
// theme's text, so it looks right under every skin, an app's own included, with no look of the feature's: the audio
// feature has none. The play and pause glyphs are drawn, not icons (as the neutral calendar's arrows): a skin draws only
// the icons it lists (Skin::iconNames(), which the skin test kit checks), and the feature can't know them.
export module imlui.features.audio.transport;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::audio {

/// What the transport shows.
struct TransportState {
    bool playing = false;
    double position = 0;    ///< seconds
    double duration = 0;    ///< seconds; 0 when unknown (the slider then has nowhere to go)
    bool enabled = true;    ///< false without a sound: drawn disabled
    bool seekable = true;   ///< false after an error: only the button works, which tries again
};

/// What the user did with it this frame.
struct TransportResult {
    bool toggled = false;          ///< the play / pause button was clicked
    std::optional<double> seekTo;  ///< the slider moved to this position (seconds)
};

/// The transport, `width` pixels wide (resolved: > 0), at the cursor: one ImGui item of transportSize(width).
TransportResult transport(const char* id, const TransportState& s, float width);
/// Its size at `width` pixels: that width, and the taller of the skin's icon button and slider.
[[nodiscard]] ImVec2 transportSize(float width);
/// Its width when the element sets none, pixels.
[[nodiscard]] float transportNaturalWidth();
/// How far it may draw past its item: the most the skin's icon button and slider may.
[[nodiscard]] Outset transportOutset();

/// `seconds` as "m:ss", or "h:mm:ss" when `longest` is an hour or more (so both labels have the same form).
[[nodiscard]] std::string timeLabel(double seconds, double longest);

} // namespace imlui::audio

module :private;

namespace imlui::audio {

namespace {

constexpr TextStyle labelStyle = TextStyle::LabelMedium;

/// The play (a triangle pointing right) or pause (two bars) glyph, `size` pixels high, centered at `c`.
void glyph(ImDrawList* dl, ImVec2 c, float size, bool pause, Color color) {
    const float h = size * 0.5f;
    if (pause) {
        const float bar = std::max(1.0f, std::round(size * 0.22f)), gap = std::max(1.0f, std::round(size * 0.2f));
        dl->AddRectFilled({c.x - gap * 0.5f - bar, c.y - h}, {c.x - gap * 0.5f, c.y + h}, color.u32());
        dl->AddRectFilled({c.x + gap * 0.5f, c.y - h}, {c.x + gap * 0.5f + bar, c.y + h}, color.u32());
        return;
    }
    // Its weight a little right of the center, as a play icon's is.
    const float w = size * 0.8f, x = c.x - w * 0.4f;
    dl->AddTriangleFilled({x, c.y - h}, {x + w, c.y}, {x, c.y + h}, color.u32());
}

/// The widest a label of `longest`'s form is: its digits as zeros (digits are about as wide in a UI font).
float labelWidth(double longest) {
    std::string form = timeLabel(longest, longest);
    for (char& c : form)
        if (c >= '0' && c <= '9') c = '0';
    return draw::measure(labelStyle, form).x;
}

} // namespace

std::string timeLabel(double seconds, double longest) {
    const auto total = static_cast<long long>(std::max(0.0, std::isfinite(seconds) ? seconds : 0.0));
    const long long h = total / 3600;
    const long long m = (total % 3600) / 60;
    const long long sec = total % 60;
    if (longest >= 3600.0 || h > 0) return std::format("{}:{:02}:{:02}", h, m, sec);
    return std::format("{}:{:02}", m, sec);
}

float transportNaturalWidth() { return dp(320.0f); }

ImVec2 transportSize(float width) {
    const Skin& sk = skin();
    const ImVec2 button = sk.iconButtonSize();
    const float height = std::max({button.y, sk.sliderSize(std::max(width, 1.0f)).y,
                                   draw::measure(labelStyle, "0:00").y});
    return {width, height};
}

Outset transportOutset() {
    const Skin& sk = skin();
    const Outset b = sk.drawOutset(ControlKind::IconButton);
    const Outset s = sk.drawOutset(ControlKind::Slider);
    return {std::max(b.left, s.left), std::max(b.top, s.top), std::max(b.right, s.right),
            std::max(b.bottom, s.bottom)};
}

TransportResult transport(const char* id, const TransportState& s, float width) {
    TransportResult r;
    const Skin& sk = skin();
    const ImVec2 size = transportSize(width);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 button = sk.iconButtonSize();
    const float gap = dp(sk.tokens().gap);
    const double longest = std::max(s.duration, s.position);
    const float labelW = labelWidth(longest);
    // The slider takes what the button and the labels leave; too narrow for the labels, it goes without them.
    float sliderW = width - button.x - 2.0f * (labelW + gap) - gap;
    const bool labels = sliderW >= dp(48.0f);
    if (!labels) sliderW = width - button.x - gap;
    sliderW = std::max(sliderW, 1.0f);

    ImGui::PushID(id);
    ImGui::BeginGroup();
    if (!s.enabled) ImGui::BeginDisabled();

    ImGui::SetCursorScreenPos({at.x, std::round(at.y + (size.y - button.y) * 0.5f)});
    if (sk.iconButton("##play", "", IconButtonVariant::Standard, false, false, std::nullopt)) r.toggled = true;
    const ImVec2 bMin = ImGui::GetItemRectMin(), bMax = ImGui::GetItemRectMax();
    const Color content = s.enabled ? widgets::scheme().onSurfaceVariant : widgets::disabledContent();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    glyph(dl, {std::round((bMin.x + bMax.x) * 0.5f), std::round((bMin.y + bMax.y) * 0.5f)},
          std::round(std::min(dp(14.0f), (bMax.y - bMin.y) * 0.5f)), s.playing, content);

    float x = at.x + button.x + gap;
    const Color text = s.enabled && s.seekable ? widgets::scheme().onSurfaceVariant : widgets::disabledContent();
    const float cy = at.y + size.y * 0.5f;
    if (labels) {
        const std::string played = timeLabel(s.position, longest);
        draw::drawTextV(dl, labelStyle, std::round(x + labelW - draw::measure(labelStyle, played).x), cy, text,
                        played);
        x += labelW + gap;
    }

    const float sliderH = sk.sliderSize(sliderW).y;
    ImGui::SetCursorScreenPos({x, std::round(at.y + (size.y - sliderH) * 0.5f)});
    if (!s.seekable) ImGui::BeginDisabled();
    double v = std::clamp(s.position, 0.0, std::max(s.duration, 0.0));
    if (sk.slider("##position", &v, 0.0, std::max(s.duration, 1e-6), 0.0, sliderW, "%.0f s")) r.seekTo = v;
    if (!s.seekable) ImGui::EndDisabled();
    x += sliderW + gap;

    if (labels) draw::drawTextV(dl, labelStyle, std::round(x), cy, text, timeLabel(s.duration, longest));

    if (!s.enabled) ImGui::EndDisabled();
    // The group is exactly the transport's rect, whatever its parts' own rects are.
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(size);
    ImGui::EndGroup();
    ImGui::PopID();
    return r;
}

} // namespace imlui::audio
