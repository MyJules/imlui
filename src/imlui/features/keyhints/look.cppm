// The keyhints feature's skin interface (docs/extending.md, "Feature looks"): what a skin implements to draw a hint
// line its own way, KeyHintsLook, a FeatureLook (imlui.features.linked). The skins imlui ships have one each
// (looks/material.cppm, looks/fluent.cppm, looks/terminal.cppm, linked when a program has both the key hints and that
// skin); a skin without one draws with its base's (imlui_skin(<name> BASE <base>)), else with the neutral look
// (imlui.features.keyhints.neutral). A look measures and draws one hint (its keys, then what it does); the element
// (imlui.features.keyhints.key_hints) orders, merges and fits the hints, and keeps the items that take the clicks.
export module imlui.features.keyhints.look;

import std;

import imgui;
import imlui.features.linked;

export namespace imlui::keyhints {

/// The feature's name, what FEATURES takes and what its looks are registered under.
inline constexpr std::string_view featureName = "keyhints";

/// One key chord of a hint, as the user presses it where the app runs (imlui.input.key_label).
struct HintKey {
    std::string label;              ///< the chord as one text: "Ctrl+S", "?", "⌘S"
    std::vector<std::string> parts; ///< its keys apart, one keycap each: { "Ctrl", "S" }
};

/// One hint as a look draws it: its keys (several when neighbours with the same text were merged: ↑ and ↓) and what
/// they do.
struct KeyHint {
    std::vector<HintKey> keys;
    std::string text;
};

/// The hint's state: under the mouse, held down, or disabled (inside `enabled = false`).
struct KeyHintState {
    bool hovered = false, pressed = false, disabled = false;
};

/// The lengths a look lays its hints out with, in pixels.
struct KeyHintsMetrics {
    float rowHeight = 0; ///< a hint's height: the line's, or one row of a vertical list
    float padX = 0;      ///< inside a hint, before its keys and after its text: half the room between two hints
    float keyGap = 0;    ///< between the keys and the text
};

/// The keys of `hint` as one text: one-character labels side by side ("↑↓", "jk"), longer ones with a "/" between
/// ("Ctrl+S/Ctrl+O"). A look that draws the keys as one text (the terminal's) shows this.
[[nodiscard]] std::string joinedKeys(const KeyHint& hint);

/// How a skin draws key hints.
class KeyHintsLook : public FeatureLook {
public:
    [[nodiscard]] virtual KeyHintsMetrics metrics() const = 0;
    /// The width of `hint`'s keys as draw() draws them.
    [[nodiscard]] virtual float keysWidth(const KeyHint& hint) const = 0;
    /// The width of a hint's text as draw() draws it.
    [[nodiscard]] virtual float textWidth(std::string_view text) const = 0;
    /// Draws `hint` in [a, b] (a whole hint: its padding on both sides, metrics().rowHeight high): its keys from
    /// a.x + padX, its text from a.x + textX, cut to b.x. The hover and press feedback covers [a, b].
    virtual void draw(ImDrawList* dl, ImVec2 a, ImVec2 b, float textX, const KeyHint& hint,
                      const KeyHintState& state) const = 0;
};

} // namespace imlui::keyhints

module :private;

namespace imlui::keyhints {

namespace {

/// Whether `s` is one UTF-8 character.
bool oneCharacter(std::string_view s) {
    if (s.empty()) return false;
    const auto lead = static_cast<unsigned char>(s.front());
    const std::size_t n = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    return s.size() == n;
}

} // namespace

std::string joinedKeys(const KeyHint& hint) {
    std::string out;
    for (std::size_t i = 0; i < hint.keys.size(); ++i) {
        const std::string& label = hint.keys[i].label;
        if (i > 0 && !(oneCharacter(label) && oneCharacter(hint.keys[i - 1].label))) out += '/';
        out += label;
    }
    return out;
}

} // namespace imlui::keyhints
