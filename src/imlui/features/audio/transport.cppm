// The AudioPlayer's and the Video's transport (`controls = true`): a play / pause icon button, the time played, a
// position slider, the length, a mute button with a volume slider, and a video's subtitles and full-screen buttons, in
// a row. Where it is narrow the volume slider goes first, then the subtitles button, then the times, then the mute
// button. Composed only of the active skin's core controls (Skin::iconButton, Skin::slider) and the theme's text, so it
// looks right under every skin, an app's own included, with no look of the feature's: the audio feature has none. Its
// glyphs are drawn, not icons (as the neutral calendar's arrows): a skin draws only the icons it lists
// (Skin::iconNames(), which the skin test kit checks), and the feature can't know them.
export module imlui.features.audio.transport;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.types.frame;
import imlui.widgets.common;

export namespace imlui::audio {

/// What the transport shows.
struct TransportState {
    bool playing = false;
    double position = 0;    ///< seconds
    double duration = 0;    ///< seconds; 0 when unknown (the slider then has nowhere to go)
    bool enabled = true;    ///< false without a sound: drawn disabled
    bool seekable = true;   ///< false after an error, and for a source that can't seek: the slider is disabled
    double volume = 1;
    bool muted = false;
    std::optional<bool> subtitles{};  ///< whether they are shown; without one there is no button
    std::optional<bool> fullscreen{}; ///< as `subtitles`
    bool characters = false; ///< in a terminal: its glyphs are characters
};

/// What the user did with it this frame.
struct TransportResult {
    bool toggled = false;          ///< the play / pause button was clicked
    std::optional<double> seekTo;  ///< the slider moved to this position (seconds)
    // New values. The volume's lowest end mutes and keeps the volume, so the mute button always has one to go back to.
    std::optional<double> volume;
    std::optional<bool> muted;
    std::optional<bool> subtitles;
    std::optional<bool> fullscreen;
};

/// The transport, `width` pixels wide (resolved: > 0), at the cursor: one ImGui item of transportSize(width). With an
/// element's `frame`, rectOf finds the controls as its parts: "play", "position", "mute", "volume", "subtitles" and
/// "fullscreen".
TransportResult transport(const char* id, const TransportState& s, float width, const Frame* frame = nullptr);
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

/// The slider of the position is worth its place from this width on (dp), and that of the volume beside it.
constexpr float leastSeek = 48.0f;
constexpr float leastSeekWithVolume = 120.0f;
constexpr float volumeWidth = 72.0f;

/// The glyphs: `size` pixels high, centered at `c`.
struct Glyph {
    ImDrawList* dl;
    ImVec2 c;
    float size;
    Color color;

    [[nodiscard]] ImVec2 at(float x, float y) const { return {c.x + x * size, c.y + y * size}; }
    [[nodiscard]] float stroke() const { return std::max(1.0f, size * 0.1f); }

    /// In a terminal, whose cells have no room for a drawing.
    void character(std::string_view text) const {
        draw::drawTextV(dl, labelStyle, c.x - draw::measure(labelStyle, text).x * 0.5f, c.y, color, text);
    }
    void play() const {
        // Its weight a little right of the center, as a play icon's is.
        dl->AddTriangleFilled(at(-0.32f, -0.5f), at(0.48f, 0.0f), at(-0.32f, 0.5f), color.u32());
    }
    void pause() const {
        const float h = size * 0.5f;
        const float bar = std::max(1.0f, std::round(size * 0.22f)), gap = std::max(1.0f, std::round(size * 0.2f));
        dl->AddRectFilled({c.x - gap * 0.5f - bar, c.y - h}, {c.x - gap * 0.5f, c.y + h}, color.u32());
        dl->AddRectFilled({c.x + gap * 0.5f, c.y - h}, {c.x + gap * 0.5f + bar, c.y + h}, color.u32());
    }
    /// A speaker with two waves, or a cross.
    void speaker(bool silent) const {
        dl->AddRectFilled(at(-0.55f, -0.18f), at(-0.33f, 0.18f), color.u32());
        dl->AddQuadFilled(at(-0.33f, -0.18f), at(-0.02f, -0.46f), at(-0.02f, 0.46f), at(-0.33f, 0.18f), color.u32());
        if (silent) {
            dl->AddLine(at(0.17f, -0.17f), at(0.51f, 0.17f), color.u32(), stroke());
            dl->AddLine(at(0.51f, -0.17f), at(0.17f, 0.17f), color.u32(), stroke());
            return;
        }
        constexpr float half = std::numbers::pi_v<float> * 0.28f;
        for (const float radius : {0.26f, 0.52f}) {
            dl->PathArcTo(at(0.0f, 0.0f), radius * size, -half, half);
            dl->PathStroke(color.u32(), stroke());
        }
    }
    /// A box with two lines of text, struck through when they are `hidden`.
    void subtitles(bool hidden) const {
        dl->AddRect(at(-0.6f, -0.46f), at(0.6f, 0.46f), color.u32(), size * 0.12f, stroke());
        struct Word {
            float y, from, to;
        };
        for (const Word& w :
             {Word{0.0f, -0.36f, 0.08f}, Word{0.0f, 0.2f, 0.36f}, Word{0.2f, -0.36f, -0.2f}, Word{0.2f, -0.08f, 0.36f}})
            dl->AddLine(at(w.from, w.y), at(w.to, w.y), color.u32(), stroke());
        if (hidden) dl->AddLine(at(-0.62f, -0.62f), at(0.62f, 0.62f), color.u32(), stroke());
    }
    /// Four corners, pointing out or in.
    void corners(bool in) const {
        constexpr float edge = 0.45f, tip = 0.15f;
        for (const float x : {-1.0f, 1.0f})
            for (const float y : {-1.0f, 1.0f}) {
                const float corner = in ? tip : edge, ends = in ? edge : tip;
                dl->PathLineTo(at(x * ends, y * corner));
                dl->PathLineTo(at(x * corner, y * corner));
                dl->PathLineTo(at(x * corner, y * ends));
                dl->PathStroke(color.u32(), stroke());
            }
    }
};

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

TransportResult transport(const char* id, const TransportState& s, float width, const Frame* frame) {
    TransportResult r;
    const Skin& sk = skin();
    const ImVec2 size = transportSize(width);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 button = sk.iconButtonSize();
    const float gap = dp(sk.tokens().gap);
    const double longest = std::max(s.duration, s.position);
    const float labelW = labelWidth(longest);
    // The slider takes what the rest leaves.
    float sliderW = width - button.x - gap - (s.fullscreen ? button.x : 0.0f);
    const auto fits = [&](float takes, float leaves) {
        if (sliderW - takes < dp(leaves)) return false;
        sliderW -= takes;
        return true;
    };
    const bool mute = fits(gap + button.x, leastSeek);
    if (!mute && s.fullscreen) sliderW -= gap;
    const bool labels = fits(2.0f * (labelW + gap), leastSeek);
    const bool subtitles = s.subtitles && mute && labels && fits(button.x, leastSeek);
    const bool volume = mute && labels && subtitles == s.subtitles.has_value() &&
                        fits(dp(volumeWidth) + (subtitles || s.fullscreen ? gap : 0.0f), leastSeekWithVolume);
    sliderW = std::max(sliderW, 1.0f);

    ImGui::PushID(id);
    ImGui::BeginGroup();
    if (!s.enabled) ImGui::BeginDisabled();

    const Color content = s.enabled ? widgets::scheme().onSurfaceVariant : widgets::disabledContent();
    const float cy = at.y + size.y * 0.5f;
    float x = at.x;
    const auto notePart = [&](const char* name, ImVec2 min, ImVec2 max) {
        if (frame) frame->recordRect(min, {max.x - min.x, max.y - min.y}, name + 2); // without its ##
    };
    // Its button at `x`: whether it was clicked, and what to draw its glyph with. `on`: for one that stays pressed.
    const auto iconButton = [&](const char* name, std::optional<bool> on = std::nullopt) {
        ImGui::SetCursorScreenPos({x, std::round(at.y + (size.y - button.y) * 0.5f)});
        const bool clicked =
            sk.iconButton(name, "", IconButtonVariant::Standard, on.has_value(), on == true, std::nullopt);
        const ImVec2 bMin = ImGui::GetItemRectMin(), bMax = ImGui::GetItemRectMax();
        notePart(name, bMin, bMax);
        x += button.x;
        return std::pair{clicked,
                         Glyph{.dl = ImGui::GetWindowDrawList(),
                               .c = {std::round((bMin.x + bMax.x) * 0.5f), std::round((bMin.y + bMax.y) * 0.5f)},
                               .size = std::round(std::min(dp(14.0f), (bMax.y - bMin.y) * 0.5f)),
                               .color = on == true && s.enabled ? widgets::scheme().primary : content}};
    };
    const auto slider = [&](const char* name, double* v, double most, float w, const char* format) {
        const float h = sk.sliderSize(w).y;
        const float y = std::round(at.y + (size.y - h) * 0.5f);
        ImGui::SetCursorScreenPos({x, y});
        notePart(name, {x, y}, {x + w, y + h});
        x += w;
        return sk.slider(name, v, 0.0, most, 0.0, w, format);
    };

    const auto [toggled, playGlyph] = iconButton("##play");
    r.toggled = toggled;
    if (s.characters)
        playGlyph.character(s.playing ? "║" : "►");
    else if (s.playing)
        playGlyph.pause();
    else
        playGlyph.play();
    x += gap;

    if (labels) {
        const std::string played = timeLabel(s.position, longest);
        draw::drawTextV(ImGui::GetWindowDrawList(), labelStyle,
                        std::round(x + labelW - draw::measure(labelStyle, played).x), cy, content, played);
        x += labelW + gap;
    }

    if (!s.seekable) ImGui::BeginDisabled();
    double place = std::clamp(s.position, 0.0, std::max(s.duration, 0.0));
    if (slider("##position", &place, std::max(s.duration, 1e-6), sliderW, "%.0f s")) r.seekTo = place;
    if (!s.seekable) ImGui::EndDisabled();

    if (labels) {
        x += gap;
        draw::drawTextV(ImGui::GetWindowDrawList(), labelStyle, std::round(x), cy, content,
                        timeLabel(s.duration, longest));
        x += labelW;
    }

    const bool silent = s.muted || !(s.volume > 0.0);
    if (mute) {
        x += gap;
        const auto [clicked, glyph] = iconButton("##mute");
        if (s.characters)
            glyph.character(silent ? "×" : "♪");
        else
            glyph.speaker(silent);
        if (clicked) {
            r.muted = !silent;
            if (silent && !(s.volume > 0.0)) r.volume = 1.0; // the app's 0: there is none to go back to
        }
    }
    if (volume) {
        constexpr double percent = 100.0;
        double loud = silent ? 0.0 : std::min(s.volume, 1.0) * percent;
        if (slider("##volume", &loud, percent, dp(volumeWidth), "%.0f %%")) {
            r.muted = loud <= 0.0;
            if (loud > 0.0) r.volume = loud / percent;
        }
        x += gap;
    }
    if (subtitles) {
        const auto [clicked, glyph] = iconButton("##subtitles", s.subtitles);
        if (s.characters)
            glyph.character(*s.subtitles ? "≡" : "−");
        else
            glyph.subtitles(!*s.subtitles);
        if (clicked) r.subtitles = !*s.subtitles;
    }
    if (s.fullscreen) {
        if (!mute) x += gap;
        const auto [clicked, glyph] = iconButton("##fullscreen");
        glyph.corners(*s.fullscreen);
        if (clicked) r.fullscreen = !*s.fullscreen;
    }

    if (!s.enabled) ImGui::EndDisabled();
    // The group is exactly the transport's rect, whatever its parts' own rects are.
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(size);
    ImGui::EndGroup();
    ImGui::PopID();
    return r;
}

} // namespace imlui::audio
