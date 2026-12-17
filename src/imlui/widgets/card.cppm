// Cards: a skin's card is a child window (beginCard() .. endCard()) in the look the skin gives it (CardStyle):
// Material's elevated, filled and outlined cards (imlui.skin.material.card), Fluent's. Sizing, fitting to the content
// and the depth a render pass restores are the same for every skin.
export module imlui.widgets.card;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.runtime.frame_request;
import imlui.runtime.layout_cache;
import imlui.widgets.common;
import imlui.widgets.surface;
import imlui.widgets.window_padding;

export namespace imlui::widgets {

/// A card's container, as a skin draws it.
struct CardStyle {
    Color fill;            ///< the background, pushed as the surface (pushSurface) for the content
    float rounding = 0.0f; ///< the corner radius, pixels
    Color border;          ///< the outline's color
    float borderSize = 0;  ///< the outline's thickness, pixels; 0: none
};

/// Begins a card container (auto-height unless `height` > 0) in `style`, its content `padding` (dp, a side each) in
/// from its edges. Pair with endCard(), also when it returns false. `width` follows resolveSize (itemWidth): 0 is the
/// natural 320dp, -1 fills (the Card element passes -1 when its width is unset). Returns false when the card is clipped
/// away (ImGui's BeginChild): its content would render under SkipItems at near-zero sizes, so skip it (ImGui keeps an
/// auto-height card's last content height meanwhile). A shadow is the skin's, drawn before (the height an auto-height
/// card has on this frame: lastCardHeight()).
///
/// ImGui fits an auto-height card to its content a frame later, and hides a new one for its first frame: endCard() asks
/// for the frame that fits it. A caller that knows the height its content takes passes the card's (cardSize) as
/// `height` on the first frame, with ImGui::SetNextWindowContentSize() for the content's, and 0 from then on.
bool beginCard(const char* id, const CardStyle& style, float width, const Insets& padding, float height);
/// The height card `id` (in the current ID scope) has on this frame: `height` when positive, else what endCard()
/// recorded for this frame; 0 on an auto-height card's first frame, where ImGui hides it.
[[nodiscard]] float lastCardHeight(const char* id, float height);
/// Ends the card. A new auto-height card, hidden on this frame, takes the height it will have on the next one.
void endCard();
/// How many cards are open: to restore with restoreCardDepth() when an error cut a render pass short.
[[nodiscard]] std::size_t cardDepth();
/// Forgets the cards opened above `depth` (what a render pass that threw left open; ImGui's error recovery ends
/// their child windows).
void restoreCardDepth(std::size_t depth);
/// The size beginCard() .. endCard() takes with the same `width`, `padding` and `height`, around content
/// `contentHeight` tall (an auto-height card: ImGui fits it to its content, in whole pixels, plus the padding).
[[nodiscard]] ImVec2 cardSize(float width, const Insets& padding, float height, float contentHeight);

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

namespace {

struct CardFrame {
    ImGuiID sizeKey; ///< the size the card has on the next frame, in the layout cache, for that frame's shadow
    int frame;       ///< the ImGui frame it was opened in
    Insets padding;  ///< pixels (cardPadding())
};

std::vector<CardFrame> cards; // main thread only, like all ImGui code

/// Every frame ends with no card open, unless a render pass threw past an endCard() and nothing restored the
/// depth: drop what an earlier frame left.
void dropStale() {
    if (!cards.empty() && cards.front().frame != ImGui::GetFrameCount()) cards.clear();
}

/// ImGui's auto-fit height of a child window: its content's whole pixels plus the padding above and below it, at
/// least its minimum.
float fitHeight(float contentHeight, float padding) {
    return std::max({std::trunc(contentHeight) + padding, 4.0f, ImGui::GetStyle().WindowRounding - 1.0f});
}

/// `padding` (dp) in pixels: above and below the content in whole pixels, so is a fitted card's height then, as ImGui
/// sizes a child window with a height of its own (a card's first frame), and its top and bottom edges are on pixels.
Insets cardPadding(const Insets& padding) {
    return {dp(padding.left), std::round(dp(padding.top)), dp(padding.right), std::round(dp(padding.bottom))};
}

/// The height the open card `window` has on the next frame: what ImGui fits to the content it holds now.
float nextHeight(const ImGuiWindow& window) {
    // Not fitted: a `height` of its own (ContentSizeExplicit: only on the first frame, see beginCard()). Clipped away:
    // ImGui keeps the content's size.
    const bool fitted = (window.ChildFlags & ImGuiChildFlags_AutoResizeY) != 0 || window.ContentSizeExplicit.y != 0.0f;
    if (!fitted || window.SkipItems) return window.Size.y;
    const auto& dc = window.DC;
    return fitHeight(std::max(dc.CursorMaxPos.y, dc.IdealMaxPos.y) - dc.CursorStartPos.y,
                     2.0f * window.WindowPadding.y);
}

} // namespace

float lastCardHeight(const char* id, float height) {
    return height > 0 ? std::trunc(height) : layout::lastSize(ImGui::GetID(id)).value_or(ImVec2{}).y;
}

bool beginCard(const char* id, const CardStyle& style, float width, const Insets& padding, float height) {
    const ImGuiID key = ImGui::GetID(id);
    const float w = cardSize(width, padding, height, 0.0f).x;
    const Insets px = cardPadding(padding);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, style.fill.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, style.border.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, style.rounding);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, style.borderSize);
    // Each axis's smaller side; the rest of a side is padded inside the window (beginWindowPadding).
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, windowPadding(px));
    if (ImGuiContext& g = *ImGui::GetCurrentContext();
        g.NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasContentSize) {
        // A content height given for the first frame (SetNextWindowContentSize) is the content's: padded inside the
        // window, its extent is that much taller.
        const ImVec2 outer = windowPadding(px);
        g.NextWindowData.ContentSizeVal.y += px.top + px.bottom - 2.0f * outer.y;
    }
    // Flattened: Tab and the arrows go on to what is in the card, which isn't a stop of its own to enter with Enter.
    ImGuiChildFlags cf = ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened;
    if (height <= 0) cf |= ImGuiChildFlags_AutoResizeY;
    if (style.borderSize > 0) cf |= ImGuiChildFlags_Borders;
    // Not a scrolling container: no scrollbar, and the wheel goes to the view the card is in (content taller than a
    // fixed-height card is clipped; the wheel used to scroll it, with no scrollbar to show it).
    const bool visible = ImGui::BeginChild(id, {w, height > 0 ? height : 0.0f}, cf,
                                           ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    beginWindowPadding(px);
    pushSurface(style.fill);
    dropStale();
    cards.push_back({key, ImGui::GetFrameCount(), px});
    return visible;
}

ImVec2 cardSize(float width, const Insets& padding, float height, float contentHeight) {
    // ImGui sizes a child window in whole pixels.
    const float w = std::trunc(layout::itemWidth(width, dp(320)));
    if (height > 0) return {w, std::trunc(height)};
    const Insets px = cardPadding(padding);
    return {w, fitHeight(contentHeight, px.top + px.bottom)};
}

std::size_t cardDepth() {
    dropStale();
    return cards.size();
}

void restoreCardDepth(std::size_t depth) {
    if (cards.size() > depth) cards.resize(depth);
}

void endCard() {
    popSurface();
    if (!cards.empty()) endWindowPadding(cards.back().padding);
    const ImGuiWindow& window = *ImGui::GetCurrentContext()->CurrentWindow;
    const ImVec2 at = window.Pos;
    const ImVec2 size = window.Size;
    const float next = nextHeight(window);
    // Its first frame, with a height only its content tells: ImGui laid it out to measure it, empty and hidden.
    const bool measured = window.Appearing && window.HiddenFramesCannotSkipItems > 0;
    ImGui::EndChild();
    if (measured) {
        // It takes the space it is shown in on the next frame, so what is around it is in place already (and cards
        // around cards are measured on one frame, not one frame each).
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy({size.x, next});
        requestFrame();
        layout::noteStale();
    }
    if (!cards.empty()) {
        // The content grew or shrank: the card fits it on the next frame, asked for when this one's height was off.
        const ImGuiID key = cards.back().sizeKey;
        if (next != size.y && !measured) layout::assumeHeight(key, size.y);
        layout::recordSize(key, {size.x, next});
        cards.pop_back();
    }
}

} // namespace imlui::widgets
