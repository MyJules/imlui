// Material 3's state layers: the overlay in an item's content color that shows it is hovered (8%), has the keyboard
// focus (10%) or is pressed, the press as a ripple that spreads from where the pointer went down. The opacities, the
// ripple and its spread are Material's own tokens (md::look(), material::MaterialLook), Material 3's by default; with
// `ripple = false` a press shows the pressed layer over the whole item at once.
//
// The ripple follows Compose's Material ripple (RippleAnimation): it starts as a circle of 30% of the item's longer
// side around the press point and grows in 225ms (rippleDuration) (fast-out-slow-in) to cover the item (half its diagonal plus 10dp),
// its center moving to the item's center meanwhile; it fades in over the first 75ms at the pressed opacity (10%),
// stays while the press is held, and fades out in 150ms once it is let go and the ripple has spread. A press from the
// keyboard (Space, Enter) spreads from the center. A touch press that a scroll view may still take (it lands on a
// list's row) shows no ripple until it is the item's: lifted as a tap, or held 100ms without moving (Android's tap
// timeout), so a swipe that scrolls a list doesn't flash the row it started on.
//
// The values move in the animation store (imlui.runtime.animation), keyed by the item's ID: owned by nothing,
// bounded by the store's age, and dropped as soon as a ripple has faded.
export module imlui.skin.material.state_layer;

import std;

import imgui;
import imlui.color;
import imlui.runtime.touch_scroll;
import imlui.theme.dpi;
import imlui.skin.material.animation;
import imlui.skin.material.tokens;
import imlui.draw.primitives;
import imlui.widgets.focus;

export namespace imlui::md {

/// The ripple's timing, seconds: its fade in, its fade out after the release, and how long a touch press a scroll view
/// may still take waits before it shows (its spread is look().rippleDuration).
inline constexpr float rippleFadeInSeconds = 0.075f;
inline constexpr float rippleFadeOutSeconds = 0.15f;
inline constexpr float rippleTapDelaySeconds = 0.1f;

/// The shape a state layer covers: the rect [a, b] with `radius` corners on `corners` (ImDrawFlags_Round*, as
/// fillRoundRect() takes them). A circle is a square whose radius is half its side.
struct LayerShape {
    ImVec2 a, b;
    float radius = 0.0f;
    ImDrawFlags corners = ImDrawFlags_RoundAll;
};

/// What an item's state layer shows: its ImGui ID (the key of its animations), and whether it is hovered, pressed (the
/// active item) and has a visible keyboard focus.
struct Interaction {
    ImGuiID id = 0;
    bool hovered = false;
    bool pressed = false;
    bool focused = false;
};

/// The last item's interaction (ImGui's last item: hovered, active, focusVisible()).
[[nodiscard]] Interaction lastItemInteraction();

/// Draws an item's state layer over `shape` in its content `color` (the alpha is the layer's): a uniform layer of 8%
/// while hovered (by a mouse or a pen: a finger hovers nothing) and 10% with the keyboard focus, faded in and out, and
/// a press as a ripple at 10% (see the module comment). Call it every frame the item shows, after its button (a press
/// is seen on the frame it starts).
void drawStateLayer(ImDrawList* dl, const LayerShape& shape, Color color, const Interaction& in);

/// Whether the item `id` shows a ripple now (spreading, held or fading out).
[[nodiscard]] bool rippling(ImGuiID id);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// The ripple's values in the animation store, under the item's ID mixed with this salt.
constexpr ImGuiID rippleSalt = 0x52495050; // "RIPP"
enum RippleValue : unsigned { Progress, Fade, OriginX, OriginY, Delay };

ImGuiID rippleId(ImGuiID item, RippleValue v) { return motion::channelId(item ^ rippleSalt, v); }

/// Material's fast-out-slow-in (Compose's FastOutSlowInEasing), the ripple's spread.
constexpr motion::CubicBezier fastOutSlowIn{0.4f, 0.0f, 0.2f, 1.0f};

void startRipple(ImGuiID id) {
    motion::jumpTo(rippleId(id, Progress), 0.0f);
    motion::jumpTo(rippleId(id, Fade), 1.0f);
}

void dropRipple(ImGuiID id) {
    for (const RippleValue v : {Progress, Fade, OriginX, OriginY, Delay})
        motion::forget(rippleId(id, v));
}

/// Starts, delays or drops the ripple of `in` for this frame's press.
void trackPress(const LayerShape& shape, const Interaction& in) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (in.pressed && g.ActiveId == in.id && g.ActiveIdIsJustActivated) {
        // Where it spreads from, relative to the shape (which a scroll moves): the pointer, else the center.
        ImVec2 origin{(shape.b.x - shape.a.x) * 0.5f, (shape.b.y - shape.a.y) * 0.5f};
        const ImVec2 m = ImGui::GetIO().MousePos;
        if (g.ActiveIdSource == ImGuiInputSource_Mouse && m.x >= shape.a.x && m.x <= shape.b.x && m.y >= shape.a.y &&
            m.y <= shape.b.y)
            origin = {m.x - shape.a.x, m.y - shape.a.y};
        dropRipple(in.id);
        motion::jumpTo(rippleId(in.id, OriginX), origin.x);
        motion::jumpTo(rippleId(in.id, OriginY), origin.y);
        if (touch::pressHeld())
            motion::jumpTo(rippleId(in.id, Delay), 0.0f);
        else
            startRipple(in.id);
        return;
    }
    const ImGuiID delay = rippleId(in.id, Delay);
    if (!motion::hasValue(delay)) return;
    const float waited = motion::tween(delay, 1.0f, rippleTapDelaySeconds, motion::Easing::Linear);
    // Held: shown once the wait is over or the press is decided for the item. Let go: a tap shows it now; a press a
    // scroll view took (the item lost it while the finger moved on) shows none.
    const bool show = in.pressed ? waited >= 1.0f || !touch::pressHeld() : !touch::scrolling();
    if (show) {
        motion::forget(delay);
        startRipple(in.id);
    } else if (!in.pressed) {
        dropRipple(in.id);
    }
}

void drawRipple(ImDrawList* dl, const LayerShape& shape, Color color, const Interaction& in) {
    trackPress(shape, in);
    const ImGuiID progressId = rippleId(in.id, Progress);
    if (!motion::hasValue(progressId)) return;
    const float spread = look().rippleDuration;
    const float t = motion::tween(progressId, 1.0f, spread, motion::Easing::Linear);
    const bool out = !in.pressed && t >= 1.0f;
    const float fade =
        motion::tween(rippleId(in.id, Fade), out ? 0.0f : 1.0f, rippleFadeOutSeconds, motion::Easing::Linear);
    if (out && fade <= 0.0f) {
        dropRipple(in.id);
        return;
    }
    const float alpha = look().pressedOpacity * std::min(1.0f, t * spread / rippleFadeInSeconds) * fade;
    const float w = shape.b.x - shape.a.x, h = shape.b.y - shape.a.y;
    const ImVec2 origin{shape.a.x + motion::valueOf(rippleId(in.id, OriginX)).value_or(w * 0.5f),
                        shape.a.y + motion::valueOf(rippleId(in.id, OriginY)).value_or(h * 0.5f)};
    const ImVec2 center{shape.a.x + w * 0.5f, shape.a.y + h * 0.5f};
    const float from = std::max(w, h) * 0.3f, to = std::hypot(w, h) * 0.5f + dp(10);
    const float r = from + (to - from) * motion::ease(fastOutSlowIn, t);
    const ImVec2 c{origin.x + (center.x - origin.x) * t, origin.y + (center.y - origin.y) * t};
    draw::fillRoundRectCircle(dl, shape.a, shape.b, shape.radius, c, r, color.withAlpha(alpha), shape.corners);
}

} // namespace

Interaction lastItemInteraction() {
    return {.id = ImGui::GetItemID(),
            .hovered = ImGui::IsItemHovered(),
            .pressed = ImGui::IsItemActive(),
            .focused = widgets::focusVisible()};
}

void drawStateLayer(ImDrawList* dl, const LayerShape& shape, Color color, const Interaction& in) {
    // A finger hovers nothing: the item under a touch press shows its ripple only (when the press is its own).
    const bool hovered = in.hovered && ImGui::GetIO().MouseSource != ImGuiMouseSource_TouchScreen;
    // The same key as stateLayer(): an item drawn by either fades from where the other left it.
    // Without the ripple, a press shows the pressed layer over the whole item, as stateLayer() does.
    const auto& l = look();
    const float target = !l.ripple && in.pressed ? l.pressedOpacity
                         : in.focused            ? l.focusOpacity
                         : hovered               ? l.hoverOpacity
                                                 : 0.0f;
    const float layer = motion::animate(in.id + 0x5157, target, 22.0f);
    if (layer > 0.0f) draw::fillRoundRect(dl, shape.a, shape.b, shape.radius, color.withAlpha(layer), shape.corners);
    if (l.ripple) drawRipple(dl, shape, color, in);
}

bool rippling(ImGuiID id) { return motion::hasValue(rippleId(id, Progress)); }

} // namespace imlui::md
