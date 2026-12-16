// The terminal's key hints look (imlui_feature_look(keyhints terminal)): linked into a program that has both the key
// hints and the terminal skin, or a skin built on it (BASE terminal). A hint is one row of characters: its keys with a
// space at each side in `primary`, then its text and a space in `onSurfaceVariant`, so a line reads
// " ↑↓ move  Space stage  ? help  Ctrl+Q quit " (the keys of a merged hint side by side, joinedKeys()). Hovered and
// pressed as every control of the skin is (tui::inkIn: a block of surfaceContainerHighest, of onSurface pressed).
export module imlui.features.keyhints.looks.terminal;

import std;

import imgui;
import imlui.color;
import imlui.features.keyhints.look;
import imlui.features.linked;
import imlui.skin.terminal.tui;
import imlui.theme.scheme;
import imlui.widgets.common;

export namespace imlui::keyhints {

/// Key hints in character cells (see above).
class TerminalKeyHintsLook : public KeyHintsLook {
public:
    [[nodiscard]] KeyHintsMetrics metrics() const override;
    [[nodiscard]] float keysWidth(const KeyHint& hint) const override;
    [[nodiscard]] float textWidth(std::string_view text) const override;
    void draw(ImDrawList* dl, ImVec2 a, ImVec2 b, float textX, const KeyHint& hint,
              const KeyHintState& state) const override;
};

} // namespace imlui::keyhints

export namespace imlui::keyhints::looks::terminal {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "keyhints", .skin = "terminal", .make = &make};

} // namespace imlui::keyhints::looks::terminal

module :private;

namespace imlui::keyhints {

KeyHintsMetrics TerminalKeyHintsLook::metrics() const { return {.rowHeight = tui::cellH, .padX = 0, .keyGap = 0}; }

float TerminalKeyHintsLook::keysWidth(const KeyHint& hint) const {
    return tui::textWidth(joinedKeys(hint)) + tui::cols(2); // a space at each side
}

float TerminalKeyHintsLook::textWidth(std::string_view text) const {
    return tui::textWidth(text) + tui::cols(1); // and a space after it
}

void TerminalKeyHintsLook::draw(ImDrawList* dl, ImVec2 a, ImVec2 b, float textX, const KeyHint& hint,
                                const KeyHintState& state) const {
    const Scheme& s = widgets::scheme();
    const tui::Ink ink =
        tui::inkIn({.hovered = state.hovered, .pressed = state.pressed, .disabled = state.disabled, .focused = false},
                   {tui::none, s.onSurfaceVariant, s.primary, s.onSurfaceVariant});
    const ImVec2 p = tui::snap(a), q = tui::snap(b);
    if (ink.bg.a > 0.0f) tui::fill(dl, p, {q.x, p.y + tui::cellH}, ink.bg);
    tui::putFit(dl, p.x + tui::cellW, p.y, std::max(0.0f, q.x - p.x - tui::cols(2)), ink.mark, joinedKeys(hint));
    const float x = tui::snap({a.x + textX, a.y}).x;
    if (const float room = q.x - x - tui::cellW; room > 0) tui::putFit(dl, x, p.y, room, ink.fg, hint.text);
}

} // namespace imlui::keyhints

namespace imlui::keyhints::looks::terminal {

std::unique_ptr<FeatureLook> make() { return std::make_unique<TerminalKeyHintsLook>(); }

} // namespace imlui::keyhints::looks::terminal
