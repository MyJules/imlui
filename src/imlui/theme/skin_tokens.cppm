// Skin tokens: the values a design draws with that a script can set by name (`theme { tokens = { ... } }`,
// `registerDesign(name, { tokens = ... })`), and the generic machinery that declares them.
//
// Two sets. The **shared** tokens are SkinTokens: the metrics of a flat design (control height, corner radii, stroke
// widths, focus and underline styles, paddings, density) that every skin and the ImGui style under each read, so one
// `controlHeight` restyles Material, Fluent and an app's skin alike, and the selection, hover and pressed fills the optional
// features' neutral looks draw with (their defaults the theme's scheme's: schemeTokenColors()). A **skin's own** tokens are the values only it
// reads (Fluent's alias colors, Material's state-layer opacities): it declares them with a field table over the struct
// it draws with, a TokenField per token (its TokenSpec: name, kind, range or choices, doc; and how to read and set it
// in the struct), and its Design names the schema (Design::skinTokens, imlui.theme.theme), so the theme layer checks,
// resolves and lists them with no knowledge of the skin. The shared set is declared the same way (sharedTokenFields()).
//
// A token's value comes in as a TokenValue (a number, a bool, or text: an Enum choice's name, a Color's color spec) and
// is resolved (resolveToken()) to a TokenResolved (a number, a bool, a choice's index, a color), color roles against
// the theme's scheme. A skin reads the resolved values back into its struct with applyResolved().
//
// It lives in the theme layer, not with the skins: the theme maps the shared tokens onto ImGuiStyle and resolves every
// design's tokens when it is applied, and imlui.theme can't import imlui.skin (the widgets import the theme, the skins
// import the widgets).
export module imlui.theme.skin_tokens;

import std;

import imlui.color;
import imlui.theme.scheme;
import imlui.theme.scheme_color;

export namespace imlui {

/// How a skin draws the button variants that map to its accent (filled, tonal).
enum class ButtonFill {
    Filled,  ///< an accent background, text on accent
    Outline, ///< transparent inside, an accent stroke and accent text
};

/// A shared color token's value that stands for the scheme's own (schemeTokenColors()): what SkinTokens' colors hold
/// until a theme's scheme resolves them (applyTokenOverrides(), designTokens()). Not a color: its alpha is negative.
inline constexpr Color schemeTokenColor{0.0f, 0.0f, 0.0f, -1.0f};

/// A flat design's metrics, the shared tokens. Lengths are dp (scaled by the DPI factor and zoom when drawn). `density`
/// multiplies the heights, paddings and gaps inside controls, not the radii, the strokes and submenuGap. The member
/// defaults are Fluent 2's medium metrics (the Fluent design's tokens, imlui.skin.fluent.design); Material's are imlui.skin.material.design's.
struct SkinTokens {
    float controlHeight = 32.0f;      ///< a standard control's height: buttons, text fields, combo boxes
    float compactHeight = 24.0f;      ///< a compact control's height: list rows in menus, small buttons
    float controlRadius = 4.0f;       ///< the corner radius of controls
    float overlayRadius = 8.0f;       ///< the corner radius of overlays and containers: cards, flyouts, dialogs
    float strokeWidth = 1.0f;         ///< a control's border width (0: none)
    float focusStrokeWidth = 2.0f;    ///< the keyboard focus rectangle's outer stroke width (0: none)
    float focusOffset = 0.0f;         ///< how far the focus rectangle lies outside the control
    bool inputUnderline = true;       ///< inputs carry an accent underline at their bottom edge when focused
    float inputUnderlineWidth = 2.0f; ///< the focused underline's width (1dp at rest)
    ButtonFill buttonFill = ButtonFill::Filled; ///< how accent buttons are drawn
    float paddingX = 12.0f;                     ///< the horizontal padding inside controls (before the label)
    float gap = 8.0f;                           ///< the gap between a control's parts (icon and label, label and glyph)
    float iconSize = 20.0f;                     ///< the size of icons inside controls
    float submenuGap = 0.0f;                    ///< the space between a menu and its submenu (0: edge to edge)
    float density = 1.0f;                       ///< multiplies heights, paddings and gaps: < 1 compact, > 1 roomy
    /// The selection, hover and pressed fills the optional features' neutral looks draw with (a Table's selected row,
    /// a dock tab's state): schemeTokenColor (the scheme's, below) until a theme resolves them. A skin with looks of its
    /// own sets them to what its controls draw with, so a look built from scratch on it matches.
    Color selectedFill = schemeTokenColor;    ///< a selected row's or item's background (`secondaryContainer`)
    Color selectedContent = schemeTokenColor; ///< text and icons on selectedFill (`onSecondaryContainer`)
    Color hoverFill = schemeTokenColor;       ///< the layer over a hovered row or item (`onSurface/0.08`)
    Color pressedFill = schemeTokenColor;     ///< the layer over a pressed one (pressedFillFor(hoverFill))

    friend bool operator==(const SkinTokens&, const SkinTokens&) = default;
};

/// The kind of a token's value.
enum class TokenKind {
    Number, ///< a number in TokenSpec::min..max
    Bool,
    Enum,  ///< one of TokenSpec::choices, by name
    Color, ///< a color spec: "#RRGGBB[AA]", a role ("surface"), "role/alpha" (or {r, g, b, a} from Lua)
};

/// A token's declaration: what a script names it, what it takes, what it does.
struct TokenSpec {
    std::string_view name{};
    TokenKind kind = TokenKind::Number;
    std::string_view doc{};
    float min = 0.0f, max = 0.0f;                ///< a Number's accepted range
    std::span<const std::string_view> choices{}; ///< an Enum's names, by value (the first is value 0)
    /// Non-empty: why the skin test kit's DeclaredTokens check doesn't ask that changing it changes what the skin draws
    /// (it lists the token as skipped, with this reason): a token no control draws with yet, or one drawn only in a
    /// state the kit doesn't reach.
    std::string_view unchecked{};
    /// Non-empty: the optional feature whose look alone draws it (a skin's token for a feature's control: "calendar"),
    /// so DeclaredTokens checks it only in a program that links that feature, and lists it as skipped elsewhere.
    std::string_view feature{};
};

/// A token's value as given: a number, a bool, or text (an Enum choice's name, a Color's color spec).
using TokenValue = std::variant<float, bool, std::string>;

/// One token override, by name (`theme { tokens = { controlHeight = 40 } }`).
struct TokenOverride {
    std::string name;
    TokenValue value;

    friend bool operator==(const TokenOverride&, const TokenOverride&) = default;
};

/// A token's value as a skin draws with it: a Number's float, a Bool's bool, an Enum's choice index, a Color's color.
using TokenResolved = std::variant<float, bool, int, Color>;

/// A token of struct `T`: its spec, and how to read it from a `T` and set it in one.
template <class T>
struct TokenField {
    TokenSpec spec;
    TokenResolved (*get)(const T&) = nullptr;
    void (*set)(T&, const TokenResolved&) = nullptr;
};

/// The class and value type of a pointer to a data member.
template <auto Member>
struct TokenMember;
template <class C, class V, V C::* Member>
struct TokenMember<Member> {
    using Class = C;
    using Value = V;
};

/// `value` as a TokenResolved of the alternative `V` stores (an enum as its index).
template <class V>
constexpr TokenResolved toResolved(const V& value) {
    if constexpr (std::is_enum_v<V>)
        return static_cast<int>(value);
    else
        return value;
}

/// Sets `target` from `value` when `value` holds the alternative `V` stores (an enum: its index); else leaves it.
template <class V>
constexpr void fromResolved(V& target, const TokenResolved& value) {
    if constexpr (std::is_enum_v<V>) {
        if (const int* i = std::get_if<int>(&value)) target = static_cast<V>(*i);
    } else if (const V* v = std::get_if<V>(&value)) {
        target = *v;
    }
}

/// The kind a token stored as `V` must declare: a float a Number, a bool a Bool, a Color a Color, an enum (or its int
/// index) an Enum. Any other type can't be a token.
template <class V>
consteval TokenKind tokenKindOf() {
    if constexpr (std::is_same_v<V, float>)
        return TokenKind::Number;
    else if constexpr (std::is_same_v<V, bool>)
        return TokenKind::Bool;
    else if constexpr (std::is_same_v<V, Color>)
        return TokenKind::Color;
    else {
        static_assert(std::is_enum_v<V> || std::is_same_v<V, int>, "a token is a float, a bool, a Color or an enum");
        return TokenKind::Enum;
    }
}

/// `spec`, which must declare the kind a `V` member stores (tokenKindOf()): a mismatch fails to compile (a throw in a
/// constant evaluation), since fromResolved() would never set the member.
template <class V>
consteval TokenSpec checkedTokenSpec(TokenSpec spec) {
    if (spec.kind != tokenKindOf<V>()) throw "a token's kind doesn't match its member's type";
    return spec;
}

/// The TokenField of data member `Member` (a float, a bool, a Color or an enum of the struct; an enum's spec lists its
/// choices in the enum's order). Compile time only: the spec's kind is checked against the member's type.
template <auto Member>
consteval TokenField<typename TokenMember<Member>::Class> tokenField(TokenSpec spec) {
    using C = TokenMember<Member>::Class;
    return {checkedTokenSpec<typename TokenMember<Member>::Value>(spec),
            [](const C& s) { return toResolved(s.*Member); },
            [](C& s, const TokenResolved& v) { fromResolved(s.*Member, v); }};
}

/// The TokenField of member `Inner` of the struct member `Outer` (Fluent's `statusDanger.foreground1`), checked alike.
template <auto Outer, auto Inner>
consteval TokenField<typename TokenMember<Outer>::Class> tokenField(TokenSpec spec) {
    using C = TokenMember<Outer>::Class;
    return {checkedTokenSpec<typename TokenMember<Inner>::Value>(spec),
            [](const C& s) { return toResolved((s.*Outer).*Inner); },
            [](C& s, const TokenResolved& v) { fromResolved((s.*Outer).*Inner, v); }};
}

/// The specs of `fields`, in their order (a skin's TokenSchema::specs).
template <class T, std::size_t N>
constexpr std::array<TokenSpec, N> tokenSpecs(const std::array<TokenField<T>, N>& fields) {
    std::array<TokenSpec, N> specs{};
    for (std::size_t i = 0; i < N; ++i)
        specs[i] = fields[i].spec;
    return specs;
}

/// The values of `fields` in `s`, in the fields' order (a skin's defaults from its struct).
template <class T>
std::vector<TokenResolved> readTokenValues(const T& s, std::span<const TokenField<T>> fields) {
    std::vector<TokenResolved> out;
    out.reserve(fields.size());
    for (const TokenField<T>& f : fields)
        out.push_back(f.get(s));
    return out;
}

/// Sets `fields` in `s` from `values` (in the fields' order). Values of another count (another schema's) set nothing.
template <class T>
void applyResolved(T& s, std::span<const TokenField<T>> fields, std::span<const TokenResolved> values) {
    if (values.size() != fields.size()) return;
    for (std::size_t i = 0; i < fields.size(); ++i)
        fields[i].set(s, values[i]);
}

/// The shared tokens, SkinTokens' fields, in declaration order.
[[nodiscard]] std::span<const TokenField<SkinTokens>> sharedTokenFields();
/// Their specs.
[[nodiscard]] std::span<const TokenSpec> sharedTokenSpecs();
/// The shared token named `name`, or nullptr.
[[nodiscard]] const TokenSpec* findToken(std::string_view name);
/// The token named `name` in `specs`, or nullptr.
[[nodiscard]] const TokenSpec* findToken(std::span<const TokenSpec> specs, std::string_view name);

/// Why `value` can't set the token `spec` declares ("" when it can): a value of the wrong kind, a number that isn't
/// finite or is out of the range, an unknown choice, text that isn't a color spec.
[[nodiscard]] std::string tokenValueProblem(const TokenSpec& spec, const TokenValue& value);
/// tokenValueProblem() of the shared token `name`; "unknown token" when there is none.
[[nodiscard]] std::string tokenProblem(std::string_view name, const TokenValue& value);

/// `value` resolved for the token `spec` declares (a Color's roles against `scheme`), or nullopt when it can't set it.
[[nodiscard]] std::optional<TokenResolved> resolveToken(const TokenSpec& spec, const TokenValue& value,
                                                        const Scheme& scheme);
/// `value` as a TokenValue a script could give (a Color as "#RRGGBBAA", an Enum as its choice's name).
[[nodiscard]] TokenValue tokenValueOf(const TokenSpec& spec, const TokenResolved& value);

/// `base` with its colors still schemeTokenColor set from `scheme` (schemeTokenColors()), then the shared tokens of
/// `overrides` applied in order (a color's roles against `scheme`); one that isn't a shared token, or has a
/// tokenProblem(), is skipped, and so is a color without `colors` (a theme in high contrast, takesColorTokens()).
/// Overrides that set hoverFill and not pressedFill press as their hover does: pressedFillFor() it, not `base`'s.
[[nodiscard]] SkinTokens applyTokenOverrides(SkinTokens base, std::span<const TokenOverride> overrides,
                                             const Scheme& scheme, bool colors = true);
/// `tokens` with each color still schemeTokenColor set to the scheme's: selectedFill `secondaryContainer`,
/// selectedContent `onSecondaryContainer`, hoverFill `onSurface` at 8%, pressedFill pressedFillFor(hoverFill).
[[nodiscard]] SkinTokens schemeTokenColors(SkinTokens tokens, const Scheme& scheme);
/// The pressed fill of a design or theme that sets hoverFill and not pressedFill: `hover` at 1.5 times its alpha as
/// drawn (8 bits, so the default `onSurface` at 8% and the same written "#RRGGBB14" press alike). A hover too opaque
/// for that (its alpha above 2/3) presses opaque, with the scheme's `onSurface` at 8% over it, so an opaque hover fill
/// still presses to another color.
[[nodiscard]] Color pressedFillFor(Color hover, const Scheme& scheme);

} // namespace imlui

module :private;

namespace imlui {

namespace {

constexpr std::array<std::string_view, 2> buttonFillNames{"filled", "outline"};

/// Why the kit's DeclaredTokens check doesn't ask the shared colors to change what a skin draws.
constexpr std::string_view neutralLooksOnly =
    "drawn by the optional features' neutral looks, which a skin with looks of its own doesn't use";

constexpr std::array<TokenField<SkinTokens>, 19> sharedFields{
    tokenField<&SkinTokens::controlHeight>({.name = "controlHeight",
                                            .doc = "A standard control's height (dp): buttons, text fields, combo "
                                                   "boxes.",
                                            .min = 8.0f,
                                            .max = 200.0f}),
    tokenField<&SkinTokens::compactHeight>({.name = "compactHeight",
                                            .doc = "A compact control's height (dp): menu rows, small buttons.",
                                            .min = 8.0f,
                                            .max = 200.0f}),
    tokenField<&SkinTokens::controlRadius>(
        {.name = "controlRadius", .doc = "The corner radius of controls (dp).", .min = 0.0f, .max = 100.0f}),
    tokenField<&SkinTokens::overlayRadius>(
        {.name = "overlayRadius",
         .doc = "The corner radius of overlays and containers (dp): cards, flyouts, dialogs.",
         .min = 0.0f,
         .max = 100.0f}),
    tokenField<&SkinTokens::strokeWidth>(
        {.name = "strokeWidth", .doc = "A control's border width (dp); 0: none.", .min = 0.0f, .max = 8.0f}),
    tokenField<&SkinTokens::focusStrokeWidth>(
        {.name = "focusStrokeWidth",
         .doc = "The keyboard focus rectangle's outer stroke width (dp); 0: none.",
         .min = 0.0f,
         .max = 8.0f}),
    tokenField<&SkinTokens::focusOffset>({.name = "focusOffset",
                                          .doc = "How far the focus rectangle lies outside the control (dp).",
                                          .min = 0.0f,
                                          .max = 16.0f}),
    tokenField<&SkinTokens::inputUnderline>(
        {.name = "inputUnderline",
         .kind = TokenKind::Bool,
         .doc = "Whether inputs carry an accent underline at their bottom edge when focused."}),
    tokenField<&SkinTokens::inputUnderlineWidth>(
        {.name = "inputUnderlineWidth", .doc = "The focused input underline's width (dp).", .min = 0.0f, .max = 8.0f}),
    tokenField<&SkinTokens::buttonFill>(
        {.name = "buttonFill",
         .kind = TokenKind::Enum,
         .doc = "How accent buttons (`filled`, `tonal`) are drawn: `\"filled\"` or `\"outline\"`.",
         .choices = buttonFillNames}),
    tokenField<&SkinTokens::paddingX>(
        {.name = "paddingX", .doc = "The horizontal padding inside controls (dp).", .min = 0.0f, .max = 100.0f}),
    tokenField<&SkinTokens::gap>({.name = "gap",
                                  .doc = "The gap between a control's parts (dp): icon and label, label and glyph.",
                                  .min = 0.0f,
                                  .max = 100.0f}),
    tokenField<&SkinTokens::iconSize>(
        {.name = "iconSize", .doc = "The size of icons inside controls (dp).", .min = 8.0f, .max = 64.0f}),
    tokenField<&SkinTokens::submenuGap>({.name = "submenuGap",
                                         .doc = "The space between a menu and the submenu beside it (dp); 0: edge "
                                                "to edge.",
                                         .min = 0.0f,
                                         .max = 100.0f}),
    tokenField<&SkinTokens::density>(
        {.name = "density",
         .doc = "Multiplies heights, paddings and gaps (not radii, strokes or submenuGap): below 1 "
                "compact, above 1 roomy.",
         .min = 0.5f,
         .max = 2.0f}),
    tokenField<&SkinTokens::selectedFill>(
        {.name = "selectedFill",
         .kind = TokenKind::Color,
         .doc = "A selected row's or item's background, in the features' neutral looks (a Table's selected row). "
                "Default: the scheme's `secondaryContainer`.",
         .unchecked = neutralLooksOnly}),
    tokenField<&SkinTokens::selectedContent>(
        {.name = "selectedContent",
         .kind = TokenKind::Color,
         .doc = "Text and icons on `selectedFill`. Default: the scheme's `onSecondaryContainer`.",
         .unchecked = neutralLooksOnly}),
    tokenField<&SkinTokens::hoverFill>(
        {.name = "hoverFill",
         .kind = TokenKind::Color,
         .doc = "The layer over a hovered row or item in the features' neutral looks (a sorting header, a dock tab, a "
                "day). Default: the scheme's `onSurface/0.08`; Material's `onSurface` at its `hoverOpacity`.",
         .unchecked = neutralLooksOnly}),
    tokenField<&SkinTokens::pressedFill>(
        {.name = "pressedFill",
         .kind = TokenKind::Color,
         .doc = "The layer over a pressed row or item in the features' neutral looks. Default: Material's `onSurface` "
                "at its `pressedOpacity`; Fluent's `subtleBackgroundPressed`; else, and wherever `hoverFill` is set "
                "without it, `hoverFill` at 1.5 times its alpha (an opaque one: with `onSurface/0.08` over it).",
         .unchecked = neutralLooksOnly}),
};

constexpr std::array<TokenSpec, sharedFields.size()> sharedSpecs = tokenSpecs(sharedFields);

/// `"a"`, `"a" or "b"`, `one of "a", "b", "c"`.
std::string choiceList(std::span<const std::string_view> choices) {
    std::string out;
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (i > 0) out += choices.size() == 2 ? " or " : ", ";
        out += std::format("\"{}\"", choices[i]);
    }
    return choices.size() > 2 ? "one of " + out : out;
}

std::optional<int> choiceIndex(const TokenSpec& spec, std::string_view name) {
    const auto it = std::ranges::find(spec.choices, name);
    if (it == spec.choices.end()) return std::nullopt;
    return static_cast<int>(it - spec.choices.begin());
}

/// "#RRGGBBAA", always eight digits.
std::string tokenColorHex(Color c) {
    c = clampColor(c);
    const auto b = [](float x) { return static_cast<unsigned>(std::lround(x * 255.0f)); };
    return std::format("#{:02X}{:02X}{:02X}{:02X}", b(c.r), b(c.g), b(c.b), b(c.a));
}

} // namespace

std::span<const TokenField<SkinTokens>> sharedTokenFields() { return sharedFields; }
std::span<const TokenSpec> sharedTokenSpecs() { return sharedSpecs; }

const TokenSpec* findToken(std::span<const TokenSpec> specs, std::string_view name) {
    const auto it = std::ranges::find(specs, name, &TokenSpec::name);
    return it == specs.end() ? nullptr : &*it;
}

const TokenSpec* findToken(std::string_view name) { return findToken(sharedSpecs, name); }

std::string tokenValueProblem(const TokenSpec& spec, const TokenValue& value) {
    switch (spec.kind) {
    case TokenKind::Number: {
        const float* v = std::get_if<float>(&value);
        if (!v || !std::isfinite(*v) || *v < spec.min || *v > spec.max)
            return std::format("expected a number in {}..{}", spec.min, spec.max);
        return {};
    }
    case TokenKind::Bool:
        return std::holds_alternative<bool>(value) ? std::string{} : std::string{"expected a boolean"};
    case TokenKind::Enum: {
        const std::string* s = std::get_if<std::string>(&value);
        return s && choiceIndex(spec, *s) ? std::string{} : "expected " + choiceList(spec.choices);
    }
    case TokenKind::Color: {
        const std::string* s = std::get_if<std::string>(&value);
        if (!s) return R"(expected a color: "#RRGGBB[AA]", a role, "role/alpha" or {r, g, b, a})";
        const std::string problem = colorSpecProblem(*s);
        return problem.empty() ? problem : "invalid color: " + problem;
    }
    }
    return {};
}

std::string tokenProblem(std::string_view name, const TokenValue& value) {
    const TokenSpec* spec = findToken(name);
    return spec ? tokenValueProblem(*spec, value) : std::string{"unknown token"};
}

std::optional<TokenResolved> resolveToken(const TokenSpec& spec, const TokenValue& value, const Scheme& scheme) {
    if (!tokenValueProblem(spec, value).empty()) return std::nullopt;
    switch (spec.kind) {
    case TokenKind::Number: return std::get<float>(value);
    case TokenKind::Bool: return std::get<bool>(value);
    case TokenKind::Enum: return *choiceIndex(spec, std::get<std::string>(value));
    case TokenKind::Color:
        if (const std::optional<Color> c = resolveColor(std::get<std::string>(value), scheme)) return *c;
        return std::nullopt;
    }
    return std::nullopt;
}

TokenValue tokenValueOf(const TokenSpec& spec, const TokenResolved& value) {
    if (const float* f = std::get_if<float>(&value)) return *f;
    if (const bool* b = std::get_if<bool>(&value)) return *b;
    if (const Color* c = std::get_if<Color>(&value)) return tokenColorHex(*c);
    const int i = std::get<int>(value);
    return i >= 0 && static_cast<std::size_t>(i) < spec.choices.size()
               ? std::string{spec.choices[static_cast<std::size_t>(i)]}
               : std::string{};
}

SkinTokens schemeTokenColors(SkinTokens tokens, const Scheme& scheme) {
    const auto fill = [](Color& c, Color value) {
        if (c == schemeTokenColor) c = value;
    };
    fill(tokens.selectedFill, scheme.secondaryContainer);
    fill(tokens.selectedContent, scheme.onSecondaryContainer);
    fill(tokens.hoverFill, scheme.onSurface.withAlpha(0.08f));
    fill(tokens.pressedFill, pressedFillFor(tokens.hoverFill, scheme));
    return tokens;
}

Color pressedFillFor(Color hover, const Scheme& scheme) {
    const float drawn = static_cast<float>(static_cast<int>(clampUnit(hover.a) * 255.0f + 0.5f)) / 255.0f;
    if (drawn * 1.5f <= 1.0f) return hover.withAlpha(drawn * 1.5f);
    return overlay(hover.withAlpha(1.0f), scheme.onSurface, 0.08f);
}

SkinTokens applyTokenOverrides(SkinTokens base, std::span<const TokenOverride> overrides, const Scheme& scheme,
                               bool colors) {
    base = schemeTokenColors(base, scheme);
    bool hoverSet = false, pressedSet = false;
    for (const TokenOverride& o : overrides) {
        const auto it = std::ranges::find(sharedFields, o.name, [](const auto& f) { return f.spec.name; });
        if (it == sharedFields.end() || (it->spec.kind == TokenKind::Color && !colors)) continue;
        const std::optional<TokenResolved> v = resolveToken(it->spec, o.value, scheme);
        if (!v) continue;
        it->set(base, *v);
        hoverSet = hoverSet || it->spec.name == "hoverFill";
        pressedSet = pressedSet || it->spec.name == "pressedFill";
    }
    if (hoverSet && !pressedSet) base.pressedFill = pressedFillFor(base.hoverFill, scheme);
    return base;
}

} // namespace imlui
