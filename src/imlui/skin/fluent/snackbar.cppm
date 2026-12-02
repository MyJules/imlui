// Fluent snackbar: Fluent 2's Toast (an `info` toast), floating at the bottom of the viewport. A transient message
// that floats over the app is a Toast in Fluent 2 (a MessageBar is an inline, persistent bar in the page's layout).
// neutralBackground1, no visible border (Fluent's is transparent), a `shadow8`, the control radius
// (borderRadiusMedium), 12dp of padding inside its 1dp border; the info icon (16dp, neutralForeground2: the info
// intent's) 8dp before the title, the message in body text Semibold (ToastTitle: 14dp, fontWeightSemibold) and
// neutralForeground1; the action 12dp after it as ToastTitle's action, a link (brandForegroundLink: hover, pressed;
// underlined while hovered); the close button a standard icon button (fluent::iconButton: subtle, as high as a
// control).
//
// It comes and goes as v9's toast does (CollapseDelayed): a fade over durationSlower (400ms) along curveEasyEase, in
// place (FluentSkin::snackbarTiming(): `t` runs over 400ms each way). v9 first opens the toast's room in the stack
// (200ms) and closes it after the fade: a lone floating toast has no neighbours to push, so that phase is left out.
//
// md::snackbar's behavior otherwise: `t` fades it, it returns whether the action was clicked
// and sets `*closed` when the close button was; the width comes from the content within 344-672dp, at most the
// viewport less 16dp on each side (md::snackbarWidth), and a message wider than its room wraps (md::snackbarLines),
// the toast growing by 20dp (a line) a line from 46dp.
export module imlui.skin.fluent.snackbar;

import std;

import imgui;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.common;
import imlui.skin.fluent.icon_button;
import imlui.theme.dpi;
import imlui.theme.fluent_colors;
import imlui.theme.typography;
import imlui.widgets.common;
import imlui.widgets.snackbar;
import imlui.widgets.surface;

export namespace imlui::fluent {

/// Draws the snackbar (md::snackbar's parameters); returns whether the action was clicked.
bool snackbar(const Look& look, std::string_view message, std::string_view action, float t, bool closeIcon,
              bool* closed);

/// Where the snackbar's parts lie, in pixels from the bar's top-left corner.
struct SnackbarLayout {
    float width = 0, height = 0;
    ImVec2 iconCenter{};
    float messageX = 0;
    float firstLineCenter = 0; ///< the first line's vertical center; the others follow every 20dp
    std::vector<std::string_view> lines;
    ImVec2 actionPos{}, actionSize{}; ///< the action link's text; a zero size: no action
    ImVec2 closePos{}, closeSize{};   ///< a zero size: no close button
};
/// The layout snackbar() draws on a viewport `viewportWidth` wide.
[[nodiscard]] SnackbarLayout snackbarLayout(const Look& look, std::string_view message, std::string_view action,
                                            bool closeIcon, float viewportWidth);

/// The action's ImGui label (its ID inside the bar), in a buffer the next call reuses.
[[nodiscard]] const char* snackbarActionLabel(std::string_view action);

/// The message's style: Fluent's body1Strong (14dp Semibold), a ToastTitle's.
inline constexpr TextStyle snackbarMessageStyle = TextStyle::LabelLarge;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr float padding = 13.0f;    ///< dp: the Toast's 12dp padding inside its 1dp border
constexpr float padEndClose = 6.0f; ///< dp after the close button (its glyph then lies about 12dp inside)
constexpr float iconDp = 16.0f;     ///< the intent icon's size (ToastTitle's media)
constexpr float iconGap = 8.0f;     ///< dp between the icon and the message
constexpr float actionGap = 12.0f;  ///< dp between the message and the action
constexpr float closeGap = 4.0f;    ///< dp before the close button
constexpr float lineHeight = 20.0f; ///< dp a message line

} // namespace

const char* snackbarActionLabel(std::string_view action) {
    // Reused (the UI runs on one thread): the label is built twice a frame while a snackbar shows.
    static std::string label;
    label.assign(action).append("###snack_action");
    return label.c_str();
}

SnackbarLayout snackbarLayout(const Look& look, std::string_view message, std::string_view action, bool closeIcon,
                              float viewportWidth) {
    SnackbarLayout l;
    const float start = dp(padding) + dp(iconDp) + dp(iconGap);
    const float end = closeIcon ? dp(padEndClose) : dp(padding);
    const float lineH = dp(lineHeight);
    if (!action.empty()) l.actionSize = {md::measure(bodyStyle, action).x, lineH};
    if (closeIcon) l.closeSize = iconButtonSize(look);
    float right = 0;
    if (!action.empty()) right += dp(actionGap) + l.actionSize.x;
    if (closeIcon) right += dp(closeGap) + l.closeSize.x;
    const float msgW = md::measure(snackbarMessageStyle, message).x;
    l.width = md::snackbarWidth(start + msgW + right + end, viewportWidth);
    const float msgRoom = std::max(dp(48), l.width - start - right - end);
    l.lines = md::snackbarLines(message, msgW > msgRoom ? msgRoom : md::hugeExtent, snackbarMessageStyle);
    l.height = std::max(2.0f * dp(padding) + lineH, static_cast<float>(l.lines.size()) * lineH + 2.0f * dp(padding));
    l.firstLineCenter = dp(padding) + lineH * 0.5f;
    l.iconCenter = {dp(padding) + dp(iconDp) * 0.5f, l.firstLineCenter};
    l.messageX = start;
    float x = l.width - end;
    if (closeIcon) {
        x -= l.closeSize.x;
        l.closePos = {x, l.firstLineCenter - l.closeSize.y * 0.5f};
        x -= dp(closeGap);
    }
    // The action lines up with the first line (ToastTitle's action is aligned to the start).
    if (!action.empty()) l.actionPos = {x - l.actionSize.x, l.firstLineCenter - lineH * 0.5f};
    return l;
}

bool snackbar(const Look& look, std::string_view message, std::string_view action, float t, bool closeIcon,
              bool* closed) {
    if (t <= 0.001f) return false;
    const Colors& c = look.colors;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float ease = md::ease(motion::curveEasyEase, t);
    const SnackbarLayout l = snackbarLayout(look, message, action, closeIcon, vp->WorkSize.x);
    ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y - dp(16)},
                            ImGuiCond_Always, {0.5f, 1.0f});
    ImGui::SetNextWindowSize({l.width, l.height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const auto name = md::scopedWindowId("snackbar");
    ImGui::Begin(name.data(), nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoDocking);
    windows::note(); // the snackbar's window, the element's
    ImGui::PopStyleVar(2);
    md::pushSurface(c.neutralBackground1);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const int from = dl->VtxBuffer.Size;
    const ImVec2 p = ImGui::GetWindowPos();
    // The shadow lies outside the bar's window.
    dl->PushClipRectFullScreen();
    drawFlyout(dl, p, {p.x + l.width, p.y + l.height}, controlRadius(look), look);
    dl->PopClipRect();
    md::drawIcon(dl, "info", {p.x + l.iconCenter.x, p.y + l.iconCenter.y}, iconDp, c.neutralForeground2);
    const float lineH = dp(lineHeight);
    for (std::size_t i = 0; i < l.lines.size(); ++i)
        md::drawTextV(dl, snackbarMessageStyle, p.x + l.messageX,
                      p.y + l.firstLineCenter + lineH * static_cast<float>(i), c.neutralForeground1, l.lines[i]);
    bool clicked = false;
    if (!action.empty()) {
        ImGui::SetCursorPos(l.actionPos);
        clicked = invisibleButton(snackbarActionLabel(action), l.actionSize);
        const ItemState item = itemState();
        const Color link = item.pressed   ? c.brandForegroundLinkPressed
                           : item.hovered ? c.brandForegroundLinkHover
                                          : c.brandForegroundLink;
        const ImVec2 a{p.x + l.actionPos.x, p.y + l.actionPos.y};
        const float cy = a.y + l.actionSize.y * 0.5f;
        md::drawTextV(dl, bodyStyle, a.x, cy, link, action);
        if (item.hovered) {
            const float base = std::round(cy + md::measure(bodyStyle, "Ag").y * 0.5f - dp(2));
            md::hLine(dl, a.x, a.x + l.actionSize.x, base, link, std::max(1.0f, std::round(dp(1))));
        }
        if (item.focused) drawFocusRect(dl, a, {a.x + l.actionSize.x, a.y + l.actionSize.y}, controlRadius(look), look);
    }
    if (closeIcon) {
        ImGui::SetCursorPos(l.closePos);
        if (iconButton(look, "##snack_close", "close", IconButtonVariant::Standard, false, false, {}) && closed)
            *closed = true;
    }
    md::fadeVertices(dl, from, ease); // its parts draw with explicit colors, which ignore the style alpha
    md::popSurface();
    ImGui::End();
    return clicked;
}

} // namespace imlui::fluent
