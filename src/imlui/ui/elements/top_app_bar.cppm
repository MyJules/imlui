// TopAppBar: the Material 3 top app bar (small, center-aligned, medium, large), as a typed element.
export module imlui.ui.elements.top_app_bar;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.draw.primitives;
import imlui.theme.typography;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.enum_names;
import imlui.ui.scroll_link;
import imlui.runtime.animation;
import imlui.runtime.placement;
import imlui.theme.icons;

export namespace imlui {

/// The Material top app bar. The children are actions, right-aligned in the 64dp top row by their widths, each
/// centered vertically by its height (intrinsic sizes, else last frame's: Frame::Child::expectedWidth / Height).
///
/// Props:   title = "", navigationIcon = "", variant = "small" ("center", "medium", "large"),
///          color = unset (the current surface), scrolledColor = unset (the skin's), liftOnScroll = true
///
/// While the content below it is scrolled (the first ScrollView or ListView that scrolls vertically its parent renders
/// after it, see imlui.ui.scroll_link) it takes its scrolled color, Material 3's on-scroll container.
/// Raw:     width
/// Signals: onNavigationClicked(self) (the navigation icon was clicked)
class TopAppBar final : public Element {
public:
    static void declare(TypeBuilder<TopAppBar>& type);

    void render(Frame& frame) override;
    void destroyed() override; ///< lets go of its link to the content below (scroll_link::dropBar)
    /// Its width (a fill of `maxWidth` unless set) and its variant's height (taller only for an action taller than
    /// the 64dp row). None while an action has no intrinsic size.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& title() const;
    void setTitle(std::string title);
    /// An icon name; empty for none.
    [[nodiscard]] const std::string& navigationIcon() const;
    void setNavigationIcon(std::string icon);
    [[nodiscard]] TopAppBarVariant variant() const;
    void setVariant(TopAppBarVariant variant);
    /// The container color; unset: the current surface.
    [[nodiscard]] const std::optional<Color>& color() const;
    void setColor(std::optional<Color> color);
    /// The container color while content scrolls under the bar; unset: the skin's (Material: surfaceContainer).
    [[nodiscard]] const std::optional<Color>& scrolledColor() const;
    void setScrolledColor(std::optional<Color> color);
    /// Whether the bar takes its scrolled color while content scrolls under it.
    [[nodiscard]] bool liftOnScroll() const;
    void setLiftOnScroll(bool lift);

private:
    std::string m_title;
    std::string m_navigationIcon;
    TopAppBarVariant m_variant = TopAppBarVariant::Small;
    std::optional<Color> m_color;
    std::optional<Color> m_scrolledColor;
    bool m_liftOnScroll = true;
    bool m_scrolledUnder = false; ///< the content below is scrolled (scroll_link, last frame's report)
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// The color change's spring: Compose's TopAppBar (Spring.StiffnessMediumLow, critically damped).
constexpr float liftStiffness = 400.0f;

} // namespace

void TopAppBar::declare(TypeBuilder<TopAppBar>& type) {
    type.doc("The app's top bar: an optional navigation icon, a title and, as children, **actions** (`IconButton`s, "
             "...) right-aligned in the top row, each centered vertically.\n"
             "Natural size: the available width (unless `width` is set), the `variant`'s height.\n"
             "Along the top edge of the safe area (a phone's status bar above it), its background goes on under the "
             "status bar, edge to edge, while its contents stay below it.\n"
             "While the content below it is scrolled away from its top, it takes its scrolled color, eased.")
        .fillsWidth(); // an unset width fills
    type.property("title", &TopAppBar::title, &TopAppBar::setTitle)
        .doc("The title: `titleLarge` for `\"small\"` and `\"center\"`, `headlineSmall` for `\"medium\"`, "
             "`headlineMedium` for `\"large\"`. Cut with an ellipsis to its room (in the top row, up to the first "
             "action).")
        .property("navigationIcon", &TopAppBar::navigationIcon, &TopAppBar::setNavigationIcon)
        .doc("The icon's name for a leading icon button (clicks fire `onNavigationClicked`); `\"\"` for none.")
        .property("variant", &TopAppBar::variant, &TopAppBar::setVariant)
        .doc("`\"small\"` (default: 64dp high in Material, 48dp in Fluent), `\"center\"` (as high, the title "
             "centered; at the start when it doesn't fit centered), `\"medium\"` (112dp, 104dp) or `\"large\"` "
             "(152dp, 128dp); `medium` and `large` put the title below the top row. In a terminal every one is one "
             "row.")
        .property("color", &TopAppBar::color, &TopAppBar::setColor)
        .doc("The container color; unset: the current surface.")
        .property("scrolledColor", &TopAppBar::scrolledColor, &TopAppBar::setScrolledColor)
        .doc("The container color while content scrolls under the bar; unset: the design's (Material: "
             "`surfaceContainer`; Fluent: the same as at rest).")
        .property("liftOnScroll", &TopAppBar::liftOnScroll, &TopAppBar::setLiftOnScroll)
        .doc("Whether the bar takes its scrolled color while the content below it is scrolled: the first "
             "`ScrollView` or `ListView` that scrolls vertically its parent renders after it (a sibling, or inside "
             "one: a `Loader`'s page).")
        .signal<>("onNavigationClicked")
        .doc("Called when the navigation icon is clicked.");
}

void TopAppBar::render(Frame& frame) {
    const bool medium = m_variant == TopAppBarVariant::Medium, large = m_variant == TopAppBarVariant::Large;
    const Skin::TopAppBarChrome chrome = skin().topAppBarChrome(m_variant);
    const float barH = chrome.rowHeight;
    const float h = chrome.height;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = frame.resolvedWidth();
    ImDrawList* dl = frame.drawList();
    // Material 3's on-scroll color: the content below scrolled (last frame's report) eases the container to it.
    scroll_link::openBar(&m_scrolledUnder);
    const float liftTarget = m_liftOnScroll && m_scrolledUnder ? 1.0f : 0.0f;
    const float lift = motion::spring(ImGui::GetID("##lift"), liftTarget, liftStiffness, 1.0f);
    const Color rest = m_color.value_or(chrome.background);
    const Color bg = lift > 0.0f ? mix(rest, m_scrolledColor.value_or(chrome.scrolledBackground), lift) : rest;
    // On whole pixels: ImGui anti-aliases a filled rect's fractional edges. Along the safe area's top edge (a phone's
    // status bar above), the background goes on under the status bar, edge to edge; the bar's contents stay below it.
    const ImVec2 barMin{std::round(p.x), std::round(p.y)}, barMax{std::round(p.x + w), std::round(p.y + h)};
    const auto [bgMin, bgMax] = layout::bleedIntoSafeArea(barMin, barMax, {.top = true, .right = true, .left = true});
    const bool bleeds = bgMin.x != barMin.x || bgMin.y != barMin.y || bgMax.x != barMax.x;
    if (bleeds) dl->PushClipRect(bgMin, bgMax, false);
    dl->AddRectFilled(bgMin, bgMax, ImGui::ColorConvertFloat4ToU32(bg.vec4()));
    if (bleeds) dl->PopClipRect();

    float titleX = p.x + frame.dp(16);
    if (!m_navigationIcon.empty()) {
        // Centered in the row by the design's icon button height (Material's 48dp, Fluent's smaller), as the actions.
        ImGui::SetCursorScreenPos({p.x + frame.dp(4), p.y + (barH - skin().iconButtonSize().y) * 0.5f});
        if (skin().iconButton("##nav", appIcon(m_navigationIcon), IconButtonVariant::Standard, false, false,
                              std::nullopt))
            emit("onNavigationClicked");
        titleX = p.x + frame.dp(56);
    }
    // Actions, right-aligned by their total width, each centered in the 64dp row (intrinsic sizes, else last
    // frame's). On an action's first frame without either, they render unseen.
    float total = 0.0f;
    bool unknown = false;
    frame.forEachChild([&](Frame::Child& child) {
        if (!child.isVisual()) return;
        unknown = unknown || !child.expectedSize(w).has_value();
        total += child.expectedWidth(w);
    });
    float x = p.x + w - frame.dp(4) - total;
    const float actionsX = x;
    frame.forEachChild([&](Frame::Child& child) {
        if (!child.isVisual()) {
            child.render();
            return;
        }
        ImGui::SetCursorScreenPos({x, p.y + (barH - child.expectedHeight(w, frame.dp(48))) * 0.5f});
        const bool rendered = unknown ? child.renderUnseen() : child.render();
        // Not rendered (no instance, an unknown type, past maxDepth): no item was submitted, so the last item's rect
        // is the previous action's. It takes no width, and an empty item ends the cursor move.
        if (!rendered) ImGui::Dummy({0.0f, 0.0f});
        x += rendered ? ImGui::GetItemRectSize().x : 0.0f;
    });

    // The title is cut to its room (ending in an ellipsis): in the top row from its start to the first action, a
    // gap before it (the bar's end padding without actions); below the row (medium, large), the bar's width less the
    // padding on both sides.
    const float pad = frame.dp(16);
    if (medium || large) {
        const TextStyle ts = large ? TextStyle::HeadlineMedium : TextStyle::HeadlineSmall;
        const float th = draw::measure(ts, m_title).y;
        draw::drawTextFit(dl, ts, {p.x + pad, p.y + h - frame.dp(large ? 28 : 24) - th}, w - 2.0f * pad, chrome.title,
                          m_title);
    } else {
        const TextStyle ts = TextStyle::TitleLarge;
        const float end = total > 0.0f ? actionsX - frame.dp(8) : p.x + w - pad;
        const ImVec2 tsz = draw::measure(ts, m_title);
        // Centered in the bar while that keeps it clear of the navigation icon and the actions, else at the start.
        const float centered = p.x + (w - tsz.x) * 0.5f;
        const bool center = m_variant == TopAppBarVariant::Center && centered >= titleX && centered + tsz.x <= end;
        draw::drawTextFit(dl, ts, {center ? centered : titleX, p.y + (barH - tsz.y) * 0.5f}, end - titleX, chrome.title,
                          m_title);
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({w, h});
}

void TopAppBar::destroyed() { scroll_link::dropBar(&m_scrolledUnder); }

std::optional<ImVec2> TopAppBar::intrinsicSize(const Frame& frame, float maxWidth) {
    const Skin::TopAppBarChrome chrome = skin().topAppBarChrome(m_variant);
    const float barH = chrome.rowHeight;
    const float w = frame.widthIn(maxWidth);
    float h = chrome.height;
    // The actions are centered in the 64dp row, asked with the bar's width like render() asks them.
    bool known = true;
    frame.forEachChild([&](Frame::Child& child) {
        if (!child.isVisual() || !known) return;
        const std::optional<ImVec2> size = child.intrinsicSize(w);
        known = size.has_value();
        if (known) h = std::max(h, (barH - size->y) * 0.5f + size->y);
    });
    if (!known) return std::nullopt;
    return ImVec2{w, h};
}

const std::string& TopAppBar::title() const { return m_title; }
void TopAppBar::setTitle(std::string title) { m_title = std::move(title); }
const std::string& TopAppBar::navigationIcon() const { return m_navigationIcon; }
void TopAppBar::setNavigationIcon(std::string icon) { m_navigationIcon = std::move(icon); }
TopAppBarVariant TopAppBar::variant() const { return m_variant; }
void TopAppBar::setVariant(TopAppBarVariant variant) { m_variant = variant; }
const std::optional<Color>& TopAppBar::color() const { return m_color; }
void TopAppBar::setColor(std::optional<Color> color) { m_color = color; }
const std::optional<Color>& TopAppBar::scrolledColor() const { return m_scrolledColor; }
void TopAppBar::setScrolledColor(std::optional<Color> color) { m_scrolledColor = color; }
bool TopAppBar::liftOnScroll() const { return m_liftOnScroll; }
void TopAppBar::setLiftOnScroll(bool lift) { m_liftOnScroll = lift; }

} // namespace imlui
