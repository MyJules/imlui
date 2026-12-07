// Cards: elevated, filled and outlined containers (ImGui child windows).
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

export namespace imlui::md {

/// Begins a card container (auto-height unless `height` > 0). Pair with endCard(), also when it returns false.
/// `width` follows resolveSize (itemWidth): 0 is the natural 320dp, -1 fills (the Card element passes -1 when its
/// width is unset). Returns false when the card is clipped away (ImGui's BeginChild): its content would render under
/// SkipItems at near-zero sizes, so skip it (ImGui keeps an auto-height card's last content height meanwhile).
///
/// ImGui fits an auto-height card to its content a frame later, and hides a new one for its first frame: endCard() asks
/// for the frame that fits it. A caller that knows the height its content takes passes the card's (cardSize) as
/// `height` on the first frame, with ImGui::SetNextWindowContentSize() for the content's, and 0 from then on.
bool beginCard(const char* id, CardVariant v, float width = 0.0f, float padding = 16.0f, float height = 0.0f,
               std::optional<Color> color = std::nullopt, float rounding = -1.0f);
/// Ends the card. A new auto-height card, hidden on this frame, takes the height it will have on the next one.
void endCard();
/// How many cards are open: to restore with restoreCardDepth() when an error cut a render pass short.
[[nodiscard]] std::size_t cardDepth();
/// Forgets the cards opened above `depth` (what a render pass that threw left open; ImGui's error recovery ends
/// their child windows).
void restoreCardDepth(std::size_t depth);
/// The size beginCard() .. endCard() takes with the same `width`, `padding` and `height`, around content
/// `contentHeight` tall (an auto-height card: ImGui fits it to its content, in whole pixels, plus the padding).
[[nodiscard]] ImVec2 cardSize(float width, float padding, float height, float contentHeight);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

struct CardFrame {
    ImGuiID sizeKey; ///< the size the card has on the next frame, in the layout cache, for that frame's shadow
    int frame;       ///< the ImGui frame it was opened in
};

std::vector<CardFrame> cards; // main thread only, like all ImGui code

/// Every frame ends with no card open, unless a render pass threw past an endCard() and nothing restored the
/// depth: drop what an earlier frame left.
void dropStale() {
    if (!cards.empty() && cards.front().frame != ImGui::GetFrameCount()) cards.clear();
}

/// ImGui's auto-fit height of a child window: its content's whole pixels plus the padding, at least its minimum.
float fitHeight(float contentHeight, float padding) {
    return std::max({std::trunc(contentHeight) + 2.0f * padding, 4.0f, ImGui::GetStyle().WindowRounding - 1.0f});
}

/// The padding above and below the content, in whole pixels: so is a fitted card's height then, as ImGui sizes a child
/// window with a height of its own (a card's first frame), and its top and bottom edges are on pixels.
float verticalPadding(float padding) { return std::round(dp(padding)); }

/// The height the open card `window` has on the next frame: what ImGui fits to the content it holds now.
float nextHeight(const ImGuiWindow& window) {
    // Not fitted: a `height` of its own (ContentSizeExplicit: only on the first frame, see beginCard()). Clipped away:
    // ImGui keeps the content's size.
    const bool fitted = (window.ChildFlags & ImGuiChildFlags_AutoResizeY) != 0 || window.ContentSizeExplicit.y != 0.0f;
    if (!fitted || window.SkipItems) return window.Size.y;
    const auto& dc = window.DC;
    return fitHeight(std::max(dc.CursorMaxPos.y, dc.IdealMaxPos.y) - dc.CursorStartPos.y, window.WindowPadding.y);
}

} // namespace

bool beginCard(const char* id, CardVariant v, float width, float padding, float height, std::optional<Color> color,
               float rounding) {
    const Scheme& s = scheme();
    ImGuiID key = ImGui::GetID(id);
    const float rnd = rounding >= 0 ? dp(rounding) : dp(shape().medium);
    const float w = cardSize(width, padding, height, 0.0f).x;
    Color bg = color.value_or(v == CardVariant::Filled     ? s.surfaceContainerHighest
                              : v == CardVariant::Outlined ? s.surface
                                                           : s.surfaceContainerLow);
    if (v == CardVariant::Elevated) {
        // Drawn before the card's window exists: an auto-height card's height is what endCard() recorded for this frame
        // (none on the first, where ImGui hides the card).
        const float h = height > 0 ? std::trunc(height) : layout::lastSize(key).value_or(ImVec2{}).y;
        if (h > 0) {
            ImVec2 p = ImGui::GetCursorScreenPos();
            drawShadow(ImGui::GetWindowDrawList(), p, {p.x + w, p.y + h}, rnd, 1.0f);
        }
    }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, bg.vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, s.outlineVariant.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, rnd);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, v == CardVariant::Outlined ? strokeWidth() : 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {dp(padding), verticalPadding(padding)});
    ImGuiChildFlags cf = ImGuiChildFlags_AlwaysUseWindowPadding;
    if (height <= 0) cf |= ImGuiChildFlags_AutoResizeY;
    if (v == CardVariant::Outlined) cf |= ImGuiChildFlags_Borders;
    // Not a scrolling container: no scrollbar, and the wheel goes to the view the card is in (content taller than a
    // fixed-height card is clipped; the wheel used to scroll it, with no scrollbar to show it).
    const bool visible = ImGui::BeginChild(id, {w, height > 0 ? height : 0.0f}, cf,
                                           ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    pushSurface(bg);
    dropStale();
    cards.push_back({key, ImGui::GetFrameCount()});
    return visible;
}

ImVec2 cardSize(float width, float padding, float height, float contentHeight) {
    // ImGui sizes a child window in whole pixels.
    const float w = std::trunc(itemWidth(width, dp(320)));
    if (height > 0) return {w, std::trunc(height)};
    return {w, fitHeight(contentHeight, verticalPadding(padding))};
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

} // namespace imlui::md
