// Material cards: elevated, filled and outlined containers, in the core's card window (imlui.widgets.card).
export module imlui.skin.material.card;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.runtime.frame_request;
import imlui.runtime.layout_cache;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.widgets.card;
import imlui.skin.material.common;
import imlui.widgets.surface;

export namespace imlui::md {

/// Begins a card container (auto-height unless `height` > 0). Pair with endCard(), also when it returns false.
/// `width` follows resolveSize (itemWidth): 0 is the natural 320dp, -1 fills (the Card element passes -1 when its
/// width is unset). Returns false when the card is clipped away (ImGui's BeginChild): its content would render under
/// SkipItems at near-zero sizes, so skip it (ImGui keeps an auto-height card's last content height meanwhile).
///
/// ImGui fits an auto-height card to its content a frame later, and hides a new one for its first frame: endCard() asks
/// for the frame that fits it. A caller that knows the height its content takes passes the card's (cardSize) as
/// `height` on the first frame, with ImGui::SetNextWindowContentSize() for the content's, and 0 from then on.
bool beginCard(const char* id, CardVariant v, float width = 0.0f, const Insets& padding = Insets::all(16.0f),
               float height = 0.0f, std::optional<Color> color = std::nullopt, float rounding = -1.0f);

} // namespace imlui::md

module :private;

namespace imlui::md {

bool beginCard(const char* id, CardVariant v, float width, const Insets& padding, float height,
               std::optional<Color> color, float rounding) {
    const Scheme& s = widgets::scheme();
    const float rnd = rounding >= 0 ? dp(rounding) : dp(widgets::shape().medium);
    if (v == CardVariant::Elevated) {
        // Drawn before the card's window exists: an auto-height card's height is what endCard() recorded for this frame
        // (none on the first, where ImGui hides the card).
        const float h = widgets::lastCardHeight(id, height);
        if (h > 0) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = widgets::cardSize(width, padding, height, 0.0f).x;
            draw::drawShadow(ImGui::GetWindowDrawList(), p, {p.x + w, p.y + h}, rnd, 1.0f);
        }
    }
    const Color bg = color.value_or(v == CardVariant::Filled     ? s.surfaceContainerHighest
                                    : v == CardVariant::Outlined ? s.surface
                                                                 : s.surfaceContainerLow);
    return widgets::beginCard(id,
                              {.fill = bg,
                               .rounding = rnd,
                               .border = s.outlineVariant,
                               .borderSize = v == CardVariant::Outlined ? strokeWidth() : surfaceOutline()},
                              width, padding, height);
}

} // namespace imlui::md
