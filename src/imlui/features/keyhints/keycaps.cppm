// Key hints drawn as keycaps, shared by the looks of the skins in a window (the neutral one, Material's, Fluent's):
// each key of a chord a small outlined cap with its name in it, the chords of a merged hint side by side, then the
// hint's text. A look says only what it draws with (KeycapStyle: its type, colors, radii and lengths).
export module imlui.features.keyhints.keycaps;

import std;

import imgui;
import imlui.color;
import imlui.draw.primitives;
import imlui.features.keyhints.look;
import imlui.theme.dpi;
import imlui.theme.typography;

export namespace imlui::keyhints {

/// What a keycap look draws with. Lengths in pixels.
struct KeycapStyle {
    TextStyle keyStyle = TextStyle::LabelSmall; ///< the key's name in its cap
    TextStyle textStyle = TextStyle::BodySmall; ///< the hint's text
    Color keyText, text, outline;               ///< the cap's name, the hint's text, the cap's outline
    Color hover, pressed;                       ///< the layer over a hovered or pressed hint
    Color disabled;                             ///< text and outlines inside `enabled = false`
    float capRadius = 0, capStroke = 1, capPadX = 0, capPadY = 0;
    float partGap = 0;  ///< between the caps of one chord
    float chordGap = 0; ///< between the chords of a merged hint
    KeyHintsMetrics metrics;
    float hoverRadius = 0; ///< the corners of the hover and press layer
    /// The icons the arrow keys (↑ ↓ ← →, as keyLabel() names them) are drawn with, from the skin's pack: a design's
    /// font may have no arrows. Empty: the character.
    std::array<std::string_view, 4> arrowIcons{};
};

/// The arrow keys' names, in KeycapStyle::arrowIcons' order.
inline constexpr std::array<std::string_view, 4> arrowKeys{"↑", "↓", "←", "→"};

/// A look that draws keycaps in its style().
class KeycapLook : public KeyHintsLook {
public:
    [[nodiscard]] virtual KeycapStyle style() const = 0;

    [[nodiscard]] KeyHintsMetrics metrics() const override;
    [[nodiscard]] float keysWidth(const KeyHint& hint) const override;
    [[nodiscard]] float textWidth(std::string_view text) const override;
    void draw(ImDrawList* dl, ImVec2 a, ImVec2 b, float textX, const KeyHint& hint,
              const KeyHintState& state) const override;
};

} // namespace imlui::keyhints

module :private;

namespace imlui::keyhints {

namespace {

/// The icon `part` is drawn with: an arrow's, or none.
std::string_view arrowIconOf(const KeycapStyle& k, std::string_view part) {
    for (std::size_t i = 0; i < arrowKeys.size(); ++i)
        if (part == arrowKeys[i]) return k.arrowIcons[i];
    return {};
}

float capHeight(const KeycapStyle& k) { return std::round(draw::measure(k.keyStyle, "Ag").y + 2.0f * k.capPadY); }

/// A cap is at least as wide as it is high: a one-letter key is a square.
float capWidth(const KeycapStyle& k, std::string_view part) {
    if (!arrowIconOf(k, part).empty()) return capHeight(k);
    return std::max(capHeight(k), std::round(draw::measure(k.keyStyle, part).x + 2.0f * k.capPadX));
}

float keysWidthIn(const KeycapStyle& k, const KeyHint& hint) {
    float w = 0;
    for (std::size_t i = 0; i < hint.keys.size(); ++i) {
        if (i > 0) w += k.chordGap;
        const std::vector<std::string>& parts = hint.keys[i].parts;
        for (std::size_t j = 0; j < parts.size(); ++j)
            w += (j > 0 ? k.partGap : 0.0f) + capWidth(k, parts[j]);
    }
    return w;
}

} // namespace

KeyHintsMetrics KeycapLook::metrics() const { return style().metrics; }

float KeycapLook::keysWidth(const KeyHint& hint) const { return keysWidthIn(style(), hint); }

float KeycapLook::textWidth(std::string_view text) const { return std::ceil(draw::measure(style().textStyle, text).x); }

void KeycapLook::draw(ImDrawList* dl, ImVec2 a, ImVec2 b, float textX, const KeyHint& hint,
                      const KeyHintState& state) const {
    const KeycapStyle k = style();
    if (!state.disabled && (state.pressed || state.hovered))
        draw::fillRoundRect(dl, a, b, k.hoverRadius, state.pressed ? k.pressed : k.hover);
    const Color keyText = state.disabled ? k.disabled : k.keyText;
    const Color outline = state.disabled ? k.disabled : k.outline;
    const float capH = capHeight(k), mid = (a.y + b.y) * 0.5f;
    const float top = std::round(mid - capH * 0.5f);
    float x = a.x + k.metrics.padX;
    for (std::size_t i = 0; i < hint.keys.size(); ++i) {
        if (i > 0) x += k.chordGap;
        const std::vector<std::string>& parts = hint.keys[i].parts;
        for (std::size_t j = 0; j < parts.size(); ++j) {
            if (j > 0) x += k.partGap;
            const float w = capWidth(k, parts[j]);
            const ImVec2 ca{std::round(x), top}, cb{std::round(x + w), top + capH};
            draw::strokeRoundRect(dl, ca, cb, k.capRadius, outline, k.capStroke);
            if (const std::string_view icon = arrowIconOf(k, parts[j]); !icon.empty()) {
                // As tall as the name's capitals: the cap less its padding, in dp.
                draw::drawIcon(dl, icon, {(ca.x + cb.x) * 0.5f, mid}, (capH - 2.0f * k.capPadY) / dp(1.0f), keyText);
            } else {
                const ImVec2 ts = draw::measure(k.keyStyle, parts[j]);
                draw::drawText(dl, k.keyStyle, {std::round((ca.x + cb.x - ts.x) * 0.5f), std::round(mid - ts.y * 0.5f)},
                               keyText, parts[j]);
            }
            x += w;
        }
    }
    const ImVec2 ts = draw::measure(k.textStyle, hint.text);
    const float tx = a.x + textX, room = b.x - k.metrics.padX - tx;
    if (room > 0)
        draw::drawTextFit(dl, k.textStyle, {std::round(tx), std::round(mid - ts.y * 0.5f)}, room,
                          state.disabled ? k.disabled : k.text, hint.text);
}

} // namespace imlui::keyhints
