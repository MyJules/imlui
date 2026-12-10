// Fluent snackbar: Fluent 2's Toast, floating at the bottom of the viewport. A transient message that floats over the
// app is a Toast in Fluent 2 (a MessageBar is an inline, persistent bar in the page's layout). neutralBackground1, no
// visible border (Fluent's is transparent), a `shadow8`, the control radius (borderRadiusMedium), 12dp of padding
// inside its 1dp border, laid out on v9's grid (`auto 1fr auto`): the intent's icon (16dp, 2dp down: ToastTitle's
// media) 8dp before the title, the message in body text Semibold (ToastTitle: 14dp, fontWeightSemibold) and
// neutralForeground1; the body below it, 6dp down, in body text Regular (ToastBody: fontSizeBase300,
// neutralForeground1), in the title's column; the action 12dp after the title as ToastTitle's action, a link
// (brandForegroundLink: hover, pressed; underlined while hovered); the close button a standard icon button
// (fluent::iconButton: subtle, as high as a control).
//
// The intents are ToastTitle's: info (InfoFilled, neutralForeground2), success (CheckmarkCircleFilled,
// statusSuccess.foreground1), warning (WarningFilled, statusWarning.foreground1), error (DiamondDismissFilled,
// statusDanger.foreground1). imlui bundles Fluent UI System Icons' Regular icons only, so they draw Regular `info`,
// `checkmark_circle`, `warning` and, for the error, `dismiss_circle` (the subset has no diamond_dismiss).
//
// It comes and goes as v9's toast does (CollapseDelayed): a fade over durationSlower (400ms) along curveEasyEase, in
// place (FluentSkin::snackbarTiming(): `t` runs over 400ms each way). v9 first opens the toast's room in the stack
// (200ms) and closes it after the fade: a lone floating toast has no neighbours to push, so that phase is left out.
//
// Skin::snackbar's behavior otherwise: `t` fades it, it returns whether the action or the close button was clicked;
// the width comes from the content (the wider of the title and the body) within 344-672dp, at most the viewport less
// 16dp on each side (widgets::snackbarWidth), and a title or body wider than its room wraps (widgets::snackbarLines),
// the toast growing by 20dp (a line) a line from 46dp, and by 6dp more with a body.
export module imlui.skin.fluent.snackbar;

import std;

import imgui;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.skin.fluent.icon_button;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;
import imlui.widgets.snackbar;
import imlui.widgets.surface;

export namespace imlui::fluent {

/// Draws the snackbar (Skin::snackbar's parameters); returns whether the action or the close button was clicked.
SnackbarResult snackbar(const Look& look, const SnackbarContent& content, float t);

/// Where the snackbar's parts lie, in pixels from the bar's top-left corner.
struct SnackbarLayout {
    float width = 0, height = 0;
    ImVec2 iconCenter{};
    float messageX = 0;        ///< where the title's and the body's lines start
    float firstLineCenter = 0; ///< the first line's vertical center; the others follow every 20dp
    std::vector<std::string_view> lines;
    float bodyFirstLineCenter = 0;           ///< the body's first line's vertical center; the others follow every 20dp
    std::vector<std::string_view> bodyLines; ///< empty: no body
    ImVec2 actionPos{}, actionSize{};        ///< the action link's text; a zero size: no action
    ImVec2 closePos{}, closeSize{};          ///< a zero size: no close button
};
/// The layout snackbar() draws on a viewport `viewportWidth` wide.
[[nodiscard]] SnackbarLayout snackbarLayout(const Look& look, const SnackbarContent& content, float viewportWidth);

/// The intent's icon: a Material icon name the Fluent icons map (`info`, `check_circle`, `warning`, `cancel`).
[[nodiscard]] std::string_view toastIntentIcon(ToastIntent intent);
/// The intent icon's color (ToastTitle's media).
[[nodiscard]] Color toastIntentColor(const Colors& c, ToastIntent intent);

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
constexpr float snackbarIconGap = 8.0f; ///< dp between the icon and the message
constexpr float actionGap = 12.0f;  ///< dp between the message and the action
constexpr float closeGap = 4.0f;    ///< dp before the close button
constexpr float lineHeight = 20.0f; ///< dp a message line
constexpr float bodyGap = 6.0f;     ///< dp between the title and the body (ToastBody's padding-top)

} // namespace

const char* snackbarActionLabel(std::string_view action) {
    // Reused (the UI runs on one thread): the label is built twice a frame while a snackbar shows.
    static std::string label;
    label.assign(action).append("###snack_action");
    return label.c_str();
}

std::string_view toastIntentIcon(ToastIntent intent) {
    switch (intent) {
    case ToastIntent::Success: return "checkmark_circle";
    case ToastIntent::Warning: return "warning";
    case ToastIntent::Error: return "dismiss_circle"; // v9's DiamondDismiss isn't in the bundled subset
    case ToastIntent::Info: break;
    }
    return "info";
}

Color toastIntentColor(const Colors& c, ToastIntent intent) {
    switch (intent) {
    case ToastIntent::Success: return c.statusSuccess.foreground1;
    case ToastIntent::Warning: return c.statusWarning.foreground1;
    case ToastIntent::Error: return c.statusDanger.foreground1;
    case ToastIntent::Info: break;
    }
    return c.neutralForeground2;
}

SnackbarLayout snackbarLayout(const Look& look, const SnackbarContent& content, float viewportWidth) {
    const std::string_view message = content.message, body = content.body, action = content.action;
    const bool closeIcon = content.closeIcon;
    SnackbarLayout l;
    const float start = dp(padding) + dp(iconDp) + dp(snackbarIconGap);
    const float end = closeIcon ? dp(padEndClose) : dp(padding);
    const float lineH = dp(lineHeight);
    if (!action.empty()) l.actionSize = {draw::measure(bodyStyle, action).x, lineH};
    if (closeIcon) l.closeSize = iconButtonSize(look);
    float right = 0;
    if (!action.empty()) right += dp(actionGap) + l.actionSize.x;
    if (closeIcon) right += dp(closeGap) + l.closeSize.x;
    // The title and the body share the middle column (`1fr`): the wider of the two sizes the toast.
    const float msgW = draw::measure(snackbarMessageStyle, message).x;
    const float bodyW = body.empty() ? 0.0f : draw::measure(bodyStyle, body).x;
    l.width = widgets::snackbarWidth(start + std::max(msgW, bodyW) + right + end, viewportWidth);
    const float msgRoom = std::max(dp(48), l.width - start - right - end);
    l.lines = widgets::snackbarLines(message, msgW > msgRoom ? msgRoom : draw::hugeExtent, snackbarMessageStyle);
    if (!body.empty())
        l.bodyLines = widgets::snackbarLines(body, bodyW > msgRoom ? msgRoom : draw::hugeExtent, bodyStyle);
    const float titleH = static_cast<float>(l.lines.size()) * lineH;
    const float bodyH = l.bodyLines.empty() ? 0.0f : dp(bodyGap) + static_cast<float>(l.bodyLines.size()) * lineH;
    l.height = std::max(2.0f * dp(padding) + lineH, titleH + bodyH + 2.0f * dp(padding));
    l.firstLineCenter = dp(padding) + lineH * 0.5f;
    l.bodyFirstLineCenter = dp(padding) + titleH + dp(bodyGap) + lineH * 0.5f;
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

SnackbarResult snackbar(const Look& look, const SnackbarContent& content, float t) {
    SnackbarResult result;
    if (t <= 0.001f) return result;
    const std::string_view action = content.action;
    const Colors& c = look.colors;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float ease = imlui::motion::ease(motion::curveEasyEase, t);
    const SnackbarLayout l = snackbarLayout(look, content, vp->WorkSize.x);
    // Above the safe area's bottom, and above a bottom navigation bar (layout::overlayBottom).
    ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f, layout::overlayBottom() - dp(16)}, ImGuiCond_Always,
                            {0.5f, 1.0f});
    ImGui::SetNextWindowSize({l.width, l.height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const auto name = widgets::scopedWindowId("snackbar");
    ImGui::Begin(name.data(), nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoDocking);
    windows::note(); // the snackbar's window, the element's
    ImGui::PopStyleVar(2);
    widgets::pushSurface(c.neutralBackground1);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const int from = dl->VtxBuffer.Size;
    const ImVec2 p = ImGui::GetWindowPos();
    result.bar = {p.x, p.y, l.width, l.height};
    // The shadow lies outside the bar's window.
    dl->PushClipRectFullScreen();
    drawFlyout(dl, p, {p.x + l.width, p.y + l.height}, controlRadius(look), look);
    dl->PopClipRect();
    draw::drawIcon(dl, toastIntentIcon(content.intent), {p.x + l.iconCenter.x, p.y + l.iconCenter.y}, iconDp,
                   toastIntentColor(c, content.intent));
    const float lineH = dp(lineHeight);
    for (std::size_t i = 0; i < l.lines.size(); ++i)
        draw::drawTextV(dl, snackbarMessageStyle, p.x + l.messageX,
                        p.y + l.firstLineCenter + lineH * static_cast<float>(i), c.neutralForeground1, l.lines[i]);
    for (std::size_t i = 0; i < l.bodyLines.size(); ++i)
        draw::drawTextV(dl, bodyStyle, p.x + l.messageX, p.y + l.bodyFirstLineCenter + lineH * static_cast<float>(i),
                        c.neutralForeground1, l.bodyLines[i]);
    if (!action.empty()) {
        ImGui::SetCursorPos(l.actionPos);
        result.acted = invisibleButton(snackbarActionLabel(action), l.actionSize);
        result.action = {p.x + l.actionPos.x, p.y + l.actionPos.y, l.actionSize.x, l.actionSize.y};
        const ItemState item = itemState();
        const Color link = item.pressed   ? c.brandForegroundLinkPressed
                           : item.hovered ? c.brandForegroundLinkHover
                                          : c.brandForegroundLink;
        const ImVec2 a{p.x + l.actionPos.x, p.y + l.actionPos.y};
        const float cy = a.y + l.actionSize.y * 0.5f;
        draw::drawTextV(dl, bodyStyle, a.x, cy, link, action);
        if (item.hovered) {
            const float base = std::round(cy + draw::measure(bodyStyle, "Ag").y * 0.5f - dp(2));
            draw::hLine(dl, a.x, a.x + l.actionSize.x, base, link, std::max(1.0f, std::round(dp(1))));
        }
        if (item.focused) drawFocusRect(dl, a, {a.x + l.actionSize.x, a.y + l.actionSize.y}, controlRadius(look), look);
    }
    if (content.closeIcon) {
        ImGui::SetCursorPos(l.closePos);
        result.closed = iconButton(look, "##snack_close", "dismiss", IconButtonVariant::Standard, false, false, {});
        const ImVec2 min = ImGui::GetItemRectMin(), size = ImGui::GetItemRectSize();
        result.close = {min.x, min.y, size.x, size.y};
    }
    draw::fadeVertices(dl, from, ease); // its parts draw with explicit colors, which ignore the style alpha
    widgets::popSurface();
    ImGui::End();
    return result;
}

} // namespace imlui::fluent
