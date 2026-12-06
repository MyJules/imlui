// "flat": a minimal example design, added from outside the library. It is written against imlui's public API only
// (`import imlui;` and `import imgui;`, as an app's own module would be) and links only the `imlui` target: nothing
// in src/ knows it. Read it with docs/extending.md's "Adding a design", which walks through it.
//
// A design is two parts, registered together under one name with registerSkin(name, design, factory):
//
//   - the Design (flatDesign()): data the theme layer reads. Its seed, tokens, type ramp, text faces, icon set and
//     ImGui style apply to every control, the ones this skin doesn't draw too.
//   - the Skin (FlatSkin): the controls it draws differently. The Skin base class is Material, so FlatSkin overrides
//     a handful (button, checkbox, switch, card, tooltip, divider, one chrome hook) and every other control (radio,
//     slider, text field, menus, ...) falls back to Material, drawn with the flat tokens: square corners, compact.
//
// The look: square corners, no shadows, 1px outlines, the scheme's neutral roles with one accent (the theme's key
// color, the seed unless the theme overrides `primary`), compact density, no motion.
//
// The skin, its design and their registration are one module on purpose, so the example reads as one file; a real
// design splits them as the Fluent one does (src/imlui/skin/fluent/: the skin class, design.cppm, one module per
// control).
export module example.flat_skin;

import std;

import imgui;
import imlui;

export namespace example {

/// The name `theme { design = "flat" }` selects.
inline constexpr std::string_view flatDesignName = "flat";

/// The flat skin: draws the controls it overrides, the base class (Material) draws the rest.
class FlatSkin final : public imlui::Skin {
public:
    [[nodiscard]] std::string_view name() const override { return flatDesignName; }

    // Each draw function comes with its size function: layouts place a control by its size before it draws.
    bool button(const char* label, imlui::ButtonVariant variant, ImVec2 size, std::string_view iconName) const override;
    [[nodiscard]] ImVec2 buttonSize(const char* label, imlui::ButtonVariant variant, ImVec2 size,
                                    std::string_view iconName) const override;
    bool checkbox(const char* label, bool* v, bool mixed) const override;
    [[nodiscard]] ImVec2 checkboxSize(const char* label) const override;
    bool switchToggle(const char* label, bool* v, bool withIcons) const override;
    [[nodiscard]] ImVec2 switchSize(const char* label) const override;
    void divider(float insetStart, float insetEnd, float width) const override;
    [[nodiscard]] ImVec2 dividerSize(float width) const override;

    // A card keeps Material's size, its endCard() and cardSize(): only its paint changes.
    bool beginCard(const char* id, imlui::CardVariant variant, float width, float padding, float height,
                   std::optional<imlui::Color> color, float rounding) const override;
    void tooltip(std::string_view s, imlui::TooltipAppearance appearance) const override;

    // Element chrome: a ScrollView's corners.
    [[nodiscard]] float scrollViewRounding() const override;
};

/// The flat design: what the theme layer draws with under `design = "flat"`.
[[nodiscard]] imlui::Design flatDesign();
/// Makes the skin (the factory registerSkin() takes).
[[nodiscard]] std::unique_ptr<imlui::Skin> makeFlatSkin();
/// Registers the design and the skin under "flat": the one call an app makes before engine.run().
void registerFlatSkin();

} // namespace example

module :private;

namespace example {

using namespace imlui;

namespace {

/// The skin's metrics in pixels, from its tokens (dp): what every override measures and draws with. Inside an
/// override read tokens(), not md::controlHeight() and the like: those read the tokens the base class pushes around
/// its own forwards, and an override that draws itself has none pushed.
struct Metrics {
    float height = 0; ///< a control's height
    float pad = 0;    ///< inside a button, before and after its content
    float gap = 0;    ///< between a control's parts (a box and its label)
    float mark = 0;   ///< a checkbox's box, a switch's track height
    float stroke = 0; ///< an outline, whole pixels (0: none)
    float focus = 0;  ///< the keyboard focus outline, whole pixels
};

Metrics metrics(const SkinTokens& k) {
    const auto line = [](float w) { return w > 0 ? std::max(1.0f, std::round(dp(w))) : 0.0f; };
    return {.height = dp(k.controlHeight * k.density),
            .pad = dp(k.paddingX * k.density),
            .gap = dp(k.gap * k.density),
            .mark = dp(k.iconSize),
            .stroke = line(k.strokeWidth),
            .focus = line(k.focusStrokeWidth)};
}

constexpr Color clear{0, 0, 0, 0};

/// The one accent: the theme's key color (the seed, or a `primary` override), the same in light and dark.
Color accent() { return keyColor(theme()); }
/// Text and glyphs on the accent: black or white, whichever reads better.
Color onAccent() {
    const Color a = accent();
    return 0.2126f * a.r + 0.7152f * a.g + 0.0722f * a.b > 0.5f ? Color{0, 0, 0, 1} : Color{1, 1, 1, 1};
}

/// The last item's state, read right after its button.
struct ItemState {
    bool hovered = false, pressed = false, disabled = false, focused = false;
};
ItemState itemState() {
    return {ImGui::IsItemHovered(), ImGui::IsItemActive(), md::itemDisabled(), md::focusVisible()};
}

/// The state layer: `content` at 8% hovered, 16% pressed, over whatever fill is under it.
Color stateLayer(const ItemState& s, Color content) {
    if (s.disabled) return clear;
    return content.withAlpha(s.pressed ? 0.16f : s.hovered ? 0.08f : 0.0f);
}

/// The keyboard focus outline: the accent, inside the item (nothing outside it to clip).
void drawFocus(ImDrawList* dl, ImVec2 a, ImVec2 b, const Metrics& m) {
    md::strokeRoundRect(dl, a, b, 0.0f, accent(), m.focus);
}

/// A checkbox's and a switch's layout: the mark at the left, the label after a gap.
struct MarkLayout {
    std::string_view text;
    ImVec2 mark;  ///< the mark's size
    ImVec2 total; ///< the item's size
};
MarkLayout markLayout(const Metrics& m, const char* label, ImVec2 mark) {
    MarkLayout l{md::visibleLabel(label), mark, {}};
    l.total = {mark.x, std::max(m.height, mark.y)};
    if (!l.text.empty()) l.total.x += m.gap + md::measure(TextStyle::BodyMedium, l.text).x;
    return l;
}
/// The mark's top-left corner in the item at `p`, on a whole pixel.
ImVec2 markOrigin(ImVec2 p, const MarkLayout& l) {
    return {std::round(p.x), std::round(p.y + (l.total.y - l.mark.y) * 0.5f)};
}
void drawMarkLabel(ImDrawList* dl, ImVec2 p, const MarkLayout& l, const Metrics& m, bool disabled) {
    if (l.text.empty()) return;
    md::drawTextV(dl, TextStyle::BodyMedium, p.x + l.mark.x + m.gap, p.y + l.total.y * 0.5f,
                  disabled ? md::disabledContent() : md::scheme().onSurface, l.text);
}

} // namespace

// ---------------------------------------------------------------- buttons

// Every variant is a rectangle: Filled and the FAB in the accent, Tonal and Elevated a neutral fill (no shadow: flat),
// Outlined a 1px outline, Text the accent text alone.
ImVec2 FlatSkin::buttonSize(const char* label, ButtonVariant, ImVec2 size, std::string_view iconName) const {
    const Metrics m = metrics(tokens());
    const std::string_view text = md::visibleLabel(label);
    const bool icon = hasIcon(iconName);
    float content = text.empty() ? 0.0f : md::measure(TextStyle::LabelLarge, text).x;
    if (icon) content += m.mark + (text.empty() ? 0.0f : m.gap);
    const float h = size.y > 0 ? size.y : m.height;
    // `size.x`: > 0 fixed, 0 natural, -1 fill; md::itemWidth resolves it in the layout box.
    return {md::itemWidth(size.x, std::max(content + 2.0f * m.pad, h)), h};
}

bool FlatSkin::button(const char* label, ButtonVariant variant, ImVec2 size, std::string_view iconName) const {
    const Metrics m = metrics(tokens());
    const ImVec2 sz = buttonSize(label, variant, size, iconName); // draw exactly what the layout measured
    const ImVec2 a = ImGui::GetCursorScreenPos(), b{a.x + sz.x, a.y + sz.y};
    const bool clicked = md::navButton(label, sz); // takes part in keyboard navigation
    const ItemState st = itemState();

    const Scheme& s = md::scheme();
    Color fill = clear, border = clear, fg = s.onSurface;
    switch (variant) {
    case ButtonVariant::Filled:
    case ButtonVariant::Fab:
        fill = accent();
        fg = onAccent();
        break;
    case ButtonVariant::Tonal:
    case ButtonVariant::Elevated: fill = s.surfaceContainerHighest; break;
    case ButtonVariant::Outlined: border = s.outline; break;
    case ButtonVariant::Text: fg = accent(); break;
    }
    if (st.disabled) {
        fg = md::disabledContent();
        if (fill.a > 0) fill = md::disabledContainer();
        if (border.a > 0) border = md::disabledContainer();
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    md::fillRoundRect(dl, a, b, 0.0f, fill);
    md::fillRoundRect(dl, a, b, 0.0f, stateLayer(st, fg));
    if (m.stroke > 0) md::strokeRoundRect(dl, a, b, 0.0f, border, m.stroke);

    // The content (icon, gap, label) centered.
    const std::string_view text = md::visibleLabel(label);
    const bool icon = hasIcon(iconName);
    const float textW = text.empty() ? 0.0f : md::measure(TextStyle::LabelLarge, text).x;
    const float iconW = icon ? m.mark + (text.empty() ? 0.0f : m.gap) : 0.0f;
    float x = a.x + (sz.x - iconW - textW) * 0.5f;
    const float cy = a.y + sz.y * 0.5f;
    if (icon) {
        md::drawIcon(dl, iconName, {x + m.mark * 0.5f, cy}, tokens().iconSize, fg); // the icon's size in dp
        x += iconW;
    }
    if (!text.empty()) md::drawTextV(dl, TextStyle::LabelLarge, x, cy, fg, text);
    if (st.focused) drawFocus(dl, a, b, m);
    return clicked;
}

// ---------------------------------------------------------------- selection controls

// A square box: an outline unchecked, the accent filled with a check (or a bar, mixed) checked.
ImVec2 FlatSkin::checkboxSize(const char* label) const {
    const Metrics m = metrics(tokens());
    return markLayout(m, label, {m.mark, m.mark}).total;
}

bool FlatSkin::checkbox(const char* label, bool* v, bool mixed) const {
    const Metrics m = metrics(tokens());
    const MarkLayout l = markLayout(m, label, {m.mark, m.mark});
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = md::navButton(label, l.total);
    if (clicked) *v = !*v;
    const ItemState st = itemState();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = markOrigin(p, l), b{a.x + l.mark.x, a.y + l.mark.y};
    const Scheme& s = md::scheme();
    const bool on = *v || (mixed && !clicked);
    if (on) {
        md::fillRoundRect(dl, a, b, 0.0f, st.disabled ? md::disabledContainer() : accent());
        const Color glyph = st.disabled ? md::disabledContent() : onAccent();
        const float u = l.mark.x / 16.0f; // the glyphs on a 16-unit grid
        if (mixed && !clicked) {
            md::hLine(dl, a.x + 4 * u, b.x - 4 * u, a.y + 8 * u, glyph, 2 * u);
        } else {
            const std::array<ImVec2, 3> check{
                {{a.x + 3.5f * u, a.y + 8 * u}, {a.x + 6.5f * u, a.y + 11 * u}, {a.x + 12.5f * u, a.y + 5 * u}}};
            dl->AddPolyline(check.data(), static_cast<int>(check.size()), glyph.u32(), 2 * u, ImDrawFlags_None);
        }
    } else if (m.stroke > 0) {
        md::strokeRoundRect(dl, a, b, 0.0f, st.disabled ? md::disabledContainer() : s.onSurfaceVariant, m.stroke);
    }
    md::fillRoundRect(dl, a, b, 0.0f, stateLayer(st, s.onSurface));
    drawMarkLabel(dl, p, l, m, st.disabled);
    if (st.focused) drawFocus(dl, p, {p.x + l.total.x, p.y + l.total.y}, m);
    return clicked;
}

// A rectangular track twice as wide as high with a square thumb; it jumps, no slide (flat: no motion).
// `withIcons` is accepted and ignored.
ImVec2 FlatSkin::switchSize(const char* label) const {
    const Metrics m = metrics(tokens());
    return markLayout(m, label, {2.0f * m.mark, m.mark}).total;
}

bool FlatSkin::switchToggle(const char* label, bool* v, bool) const {
    const Metrics m = metrics(tokens());
    const MarkLayout l = markLayout(m, label, {2.0f * m.mark, m.mark});
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = md::navButton(label, l.total);
    if (clicked) *v = !*v;
    const ItemState st = itemState();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = markOrigin(p, l), b{a.x + l.mark.x, a.y + l.mark.y};
    const Scheme& s = md::scheme();
    const Color track = st.disabled ? md::disabledContainer() : *v ? accent() : clear;
    const Color thumb = st.disabled ? md::disabledContent() : *v ? onAccent() : s.onSurfaceVariant;
    md::fillRoundRect(dl, a, b, 0.0f, track);
    if (!*v && m.stroke > 0) md::strokeRoundRect(dl, a, b, 0.0f, s.outline, m.stroke);
    const float inset = std::round(dp(3)), side = l.mark.y - 2.0f * inset;
    const float x = *v ? b.x - inset - side : a.x + inset;
    md::fillRoundRect(dl, {x, a.y + inset}, {x + side, a.y + inset + side}, 0.0f, thumb);
    md::fillRoundRect(dl, a, b, 0.0f, stateLayer(st, s.onSurface));
    drawMarkLabel(dl, p, l, m, st.disabled);
    if (st.focused) drawFocus(dl, p, {p.x + l.total.x, p.y + l.total.y}, m);
    return clicked;
}

// ---------------------------------------------------------------- containers, messages, dividers

// Every card is an outlined rectangle with no shadow. Material's card (the base class) does the work: its child
// window, its size, its card stack and endCard(); only the variant, the fill and the corners passed to it change.
bool FlatSkin::beginCard(const char* id, CardVariant variant, float width, float padding, float height,
                         std::optional<Color> color, float rounding) const {
    const Scheme& s = md::scheme();
    const Color fill = color.value_or(variant == CardVariant::Filled ? s.surfaceContainerHigh : s.surface);
    return Skin::beginCard(id, CardVariant::Outlined, width, padding, height, fill,
                           rounding >= 0 ? rounding : tokens().overlayRadius);
}

// The surface with a 1px outline and square corners (inverted: the inverse surface), at the item, not the mouse.
// When it shows is Material's rule: on hover after ImGui's delay, also over a disabled item, never in an exiting one.
void FlatSkin::tooltip(std::string_view s, TooltipAppearance appearance) const {
    if (md::inertDepth() != 0) return;
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        // Hovered but the delay hasn't passed: keep frames coming until it shows.
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) requestFrameAfter(0.1);
        return;
    }
    const Scheme& sc = md::scheme();
    const bool inverted = appearance == TooltipAppearance::Inverted;
    const Metrics m = metrics(tokens());
    ImGui::PushStyleColor(ImGuiCol_PopupBg, (inverted ? sc.inverseSurface : sc.surface).vec4());
    ImGui::PushStyleColor(ImGuiCol_Text, (inverted ? sc.inverseOnSurface : sc.onSurface).vec4());
    ImGui::PushStyleColor(ImGuiCol_Border, sc.outline.vec4());
    const ImVec2 pad{dp(8), dp(4)};
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f); // a tooltip takes the window rounding
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, m.stroke);
    {
        const FontScope fs{TextStyle::BodySmall};
        const ImVec2 text = ImGui::CalcTextSize(s.data(), s.data() + s.size());
        md::placeTooltip({text.x + 2.0f * pad.x, text.y + 2.0f * pad.y}, true, dp(4));
    }
    ImGui::BeginTooltip();
    {
        const FontScope fs{TextStyle::BodySmall};
        ImGui::TextUnformatted(s.data(), s.data() + s.size());
    }
    ImGui::EndTooltip();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(3);
}

// A hairline in the outline color, centered in a band `gap` high (Material's is 1dp with no band): the size changes,
// so dividerSize() changes with it.
ImVec2 FlatSkin::dividerSize(float width) const {
    const Metrics m = metrics(tokens());
    return {width, std::round(m.gap) + std::max(1.0f, m.stroke)};
}

void FlatSkin::divider(float insetStart, float insetEnd, float width) const {
    const Metrics m = metrics(tokens());
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = width > 0.0f ? width : md::itemWidth(-1.0f, 0.0f); // 0: the available width
    const ImVec2 sz = dividerSize(w);
    ImGui::Dummy(sz);
    md::hLine(ImGui::GetWindowDrawList(), p.x + dp(insetStart), p.x + w - dp(insetEnd),
              std::round(p.y + (sz.y - 1.0f) * 0.5f), md::scheme().outline, std::max(1.0f, m.stroke));
}

float FlatSkin::scrollViewRounding() const { return 0.0f; }

// ---------------------------------------------------------------- the design

Design flatDesign() {
    Design d;
    // Seed: a Lua theme with `design = "flat"` and no `seed` starts from it. The skin draws its accent from the key
    // color, and Material's scheme (what the fallback controls draw with) is generated from it too.
    d.seed = parseHex("#E8590C");

    // Tokens: Material's, squared and compact. The base Skin's tokens() returns these (with the theme's `tokens`
    // overrides applied), so the Material controls FlatSkin doesn't draw are square and compact too.
    d.tokens = [](const Theme&) {
        SkinTokens k = material::tokens();
        k.controlHeight = 32.0f;
        k.compactHeight = 24.0f;
        k.controlRadius = 0.0f;
        k.overlayRadius = 0.0f;
        k.strokeWidth = 1.0f;
        k.focusStrokeWidth = 2.0f;
        k.focusOffset = 0.0f;
        k.paddingX = 12.0f;
        k.gap = 8.0f;
        k.iconSize = 16.0f;
        k.density = 0.875f; // compact: heights, paddings and gaps at 7/8
        return k;
    };

    // Type ramp: Material's, with smaller body and label text and regular-weight labels.
    d.typeScale = material::typeScale();
    const auto style = [&](TextStyle t) -> TextStyleInfo& { return d.typeScale[static_cast<std::size_t>(t)]; };
    style(TextStyle::BodyLarge).size = 15.0f;
    style(TextStyle::BodyMedium).size = 13.0f;
    style(TextStyle::LabelLarge).size = 13.0f;
    style(TextStyle::LabelLarge).weight = Weight::Regular;

    // Text faces: fonts bundled with the library (an app names its own, "app:/fonts/...").
    d.regularFont = "imlui:/fonts/Selawik-Regular.ttf";
    d.mediumFont = "imlui:/fonts/Selawik-Semibold.ttf";

    // Icons: a few Material names drawn from the bundled Fluent icon font (its glyphs at 20px: "dismiss_20"); every
    // other name stays Material Icons. One shared set, so every theme applied reuses it.
    static const auto icons = [] {
        auto set = std::make_shared<IconSet>();
        set->font = "imlui:/fonts/FluentSystemIcons-Regular.ttf";
        set->codepoints = "imlui:/fonts/FluentSystemIcons-Regular.codepoints";
        set->names = {{"close", "dismiss"}, {"check", "checkmark"}, {"add", "add"},
                      {"delete", "delete"}, {"search", "search"},   {"settings", "settings"}};
        set->sizes = {20};
        return std::shared_ptr<const IconSet>{std::move(set)};
    }();
    d.icons = icons;

    // ImGui's own style (scrollbars, popups, trees, menu bars): Material's mapping, then square with 1px borders.
    d.imguiStyle = [](const Theme& t, ImGuiStyle& st) {
        material::applyImGuiStyle(t, st);
        st.WindowRounding = st.ChildRounding = st.FrameRounding = st.PopupRounding = 0.0f;
        st.ScrollbarRounding = st.GrabRounding = st.TabRounding = 0.0f;
        st.WindowBorderSize = st.PopupBorderSize = st.FrameBorderSize = 1.0f;
    };
    return d;
}

std::unique_ptr<Skin> makeFlatSkin() { return std::make_unique<FlatSkin>(); }

void registerFlatSkin() { registerSkin(std::string{flatDesignName}, flatDesign(), makeFlatSkin); }

} // namespace example
