// A field's label wider than its room: Material's floating label (md::field::drawFieldDecor) cut with an ellipsis where
// the text ends, at rest, floating and while it moves between the two, its asterisk kept and the outlined notch no
// wider than what is drawn; and every field under Material and Fluent drawing nothing past its item with a long label.
// (The terminal's are tests/terminal/skin_test.cpp's.)
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.controls;
import imlui.draw.primitives;
import imlui.runtime.animation;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.inputs;
import imlui.skin.fluent.look;
import imlui.skin.material;
import imlui.test.headless_frame;
import imlui.text.shaping;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.widgets.field;
import imlui.widgets.theme_access;

using namespace imlui;

namespace {

constexpr std::string_view longLabel = "A label that is much longer than the field it is in";
constexpr float fringe = 1.0f; ///< an anti-aliased edge's
constexpr float far = 3.4e38f;

/// A glyph drawn: where in the font atlas (its top-left UV), where on screen, in which color.
struct Glyph {
    ImVec2 uv;
    float left = 0, right = 0;
    ImU32 col = 0;
};

/// What one call drew into the window's draw list, each triangle within its command's clip rect, its transparent
/// vertices (an anti-aliased fringe) left out.
struct Drawn {
    float textLeft = far, textRight = -far; ///< the glyphs' (UVs spanning rows of the atlas: neither its white pixel
                                            ///< nor an anti-aliased line's row)
    int glyphs = 0;
    std::vector<Glyph> glyphList;                 ///< one a triangle (two a glyph)
    float left = far, right = -far;               ///< everything's
    std::vector<std::pair<float, float>> topEdge; ///< the shapes' x spans within 3px of the top edge at `top`
};

/// Collects what `draw` adds to the current window's draw list; `top` is the field's top (for Drawn::topEdge).
template <class F>
Drawn collect(F&& draw, float top) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // No clip around it but the ones it pushes: the element's own would hide what spills over.
    dl->PushClipRect({-1e5f, -1e5f}, {1e5f, 1e5f}, false);
    const auto from = static_cast<unsigned>(dl->IdxBuffer.Size);
    std::forward<F>(draw)();
    dl->PopClipRect();
    const ImVec2 white = ImGui::GetIO().Fonts->TexUvWhitePixel;
    Drawn d;
    for (const ImDrawCmd& cmd : dl->CmdBuffer)
        for (unsigned i = std::max(cmd.IdxOffset, from); i + 3 <= cmd.IdxOffset + cmd.ElemCount; i += 3) {
            float lo = far, hi = -far, loY = far, hiY = -far;
            float loU = far, loV = far, hiV = -far;
            ImU32 col = 0;
            for (unsigned k = 0; k < 3; ++k) {
                const ImDrawVert& v =
                    dl->VtxBuffer[static_cast<int>(cmd.VtxOffset + dl->IdxBuffer[static_cast<int>(i + k)])];
                if (v.uv.x != white.x || v.uv.y != white.y) {
                    loU = std::min(loU, v.uv.x);
                    loV = std::min(loV, v.uv.y);
                    hiV = std::max(hiV, v.uv.y);
                }
                if ((v.col >> 24) == 0) continue;
                col = v.col;
                lo = std::min(lo, v.pos.x);
                hi = std::max(hi, v.pos.x);
                loY = std::min(loY, v.pos.y);
                hiY = std::max(hiY, v.pos.y);
            }
            const bool glyph = hiV > loV;
            lo = std::max(lo, cmd.ClipRect.x);
            hi = std::min(hi, cmd.ClipRect.z);
            if (lo > hi || hiY < cmd.ClipRect.y || loY > cmd.ClipRect.w) continue;
            d.left = std::min(d.left, lo);
            d.right = std::max(d.right, hi);
            if (glyph) {
                d.textLeft = std::min(d.textLeft, lo);
                d.textRight = std::max(d.textRight, hi);
                ++d.glyphs; // two triangles a glyph
                d.glyphList.push_back({{loU, loV}, lo, hi, col});
            } else if (loY >= top - 1.0f && hiY <= top + 3.0f && std::max(loY, cmd.ClipRect.y) <= top + 3.0f) {
                d.topEdge.emplace_back(lo, hi);
            }
        }
    d.glyphs /= 2;
    return d;
}

/// The widest stretch of [x0, x1] that `spans` leave uncovered: the outlined border's notch. Empty (equal ends) when
/// they cover it all.
std::pair<float, float> widestGap(std::vector<std::pair<float, float>> spans, float x0, float x1) {
    std::ranges::sort(spans);
    std::pair<float, float> best{x0, x0};
    float at = x0;
    for (const auto& [lo, hi] : spans) {
        if (lo > at && lo - at > best.second - best.first) best = {at, std::min(lo, x1)};
        at = std::max(at, hi);
    }
    if (x1 > at && x1 - at > best.second - best.first) best = {at, x1};
    return best;
}

class FieldLabelFitTest : public ::testing::Test {
protected:
    /// One ImGui frame: `body` runs inside a full-display window.
    template <class F>
    void frame(F&& body) {
        ImGui::NewFrame();
        const ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos({0.0f, 0.0f});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##labels", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        std::forward<F>(body)();
        ImGui::End();
        ImGui::Render();
    }

    /// A Material field 200 x 56 at (20, 20) whose text starts after a leading icon's room with `lead` and ends before
    /// a trailing icon's (52dp from the end), as a text field with both icons lays it out.
    static widgets::field::FieldFrame fieldFrame(bool outlined, bool lead) {
        widgets::field::FieldFrame f;
        f.p = {20.0f, 20.0f};
        f.w = dp(200);
        f.h = dp(56);
        f.outlined = outlined;
        f.inputX = f.p.x + (lead ? dp(52) : dp(16));
        f.inputW = f.w - (f.inputX - f.p.x) - dp(52);
        return f;
    }

    /// The decor of `f` with `label` in a frame, the label floating (focused) or at rest (empty, unfocused). The icons
    /// are left out, so the glyphs drawn are the label's.
    Drawn decor(const widgets::field::FieldFrame& f, std::string_view label, bool required, bool floating,
                ImGuiID id = 1) {
        Drawn d;
        frame([&] {
            d = collect(
                [&] {
                    md::field::drawFieldDecor(f, label, required, floating, false, floating, false, false, {}, {}, id,
                                              false);
                },
                f.p.y);
        });
        return d;
    }

    test::HeadlessFrame m_h; ///< the ImGui context with the fonts, per test
};

} // namespace

// fitLabel(): the label as it was when it fits; else cut with an ellipsis within the room, the asterisk after the cut;
// only the asterisk when not even an ellipsis fits before it, nothing when not even that fits.
TEST_F(FieldLabelFitTest, FitLabelCutsTheLabelAndKeepsTheAsterisk) {
    frame([] {
        ImFont* fnt = font(TextStyle::BodyLarge);
        const float size = fontPixels(TextStyle::BodyLarge);
        const auto width = [&](std::string_view s) { return text::textExtent(fnt, size, s).x; };
        EXPECT_EQ(md::field::fitLabel(fnt, size, "Name", false, dp(200)), "Name");
        EXPECT_EQ(md::field::fitLabel(fnt, size, "Name", true, dp(200)), "Name*");
        EXPECT_EQ(md::field::fitLabel(fnt, size, "", true, dp(200)), "");
        for (const float room : {dp(40), dp(100), dp(150)}) {
            const std::string plain = md::field::fitLabel(fnt, size, longLabel, false, room);
            EXPECT_LE(width(plain), room) << room;
            EXPECT_GT(width(plain), room - dp(24)) << room; // as much as fits
            EXPECT_TRUE(plain.ends_with(draw::ellipsis(fnt, size))) << plain;
            const std::string required = md::field::fitLabel(fnt, size, longLabel, true, room);
            EXPECT_LE(width(required), room + 0.5f) << room;
            EXPECT_TRUE(required.ends_with(draw::ellipsis(fnt, size) + "*")) << required;
        }
        const float star = width("*");
        EXPECT_EQ(md::field::fitLabel(fnt, size, longLabel, true, star + 1.0f), "*");
        EXPECT_EQ(md::field::fitLabel(fnt, size, longLabel, true, star - 1.0f), "");
        EXPECT_EQ(md::field::fitLabel(fnt, size, longLabel, false, 1.0f), "");
        // At a style's own size the cut is that style's fitText().
        EXPECT_EQ(draw::fitText(fnt, size, longLabel, dp(100)),
                  draw::fitText(TextStyle::BodyLarge, longLabel, dp(100)));
    });
}

// The label ends where the text does (before the trailing icon's room), at rest (bodyLarge, after the leading icon's
// room) and floating (bodySmall; outlined: over the border, from the field's padding), in both variants, required or
// not: a long one is cut there, as much of it as fits shown; a short one is drawn whole.
TEST_F(FieldLabelFitTest, ALongLabelEndsWhereTheTextDoes) {
    for (const bool outlined : {false, true})
        for (const bool lead : {false, true})
            for (const bool floating : {false, true})
                for (const bool required : {false, true}) {
                    const auto f = fieldFrame(outlined, lead);
                    const float end = f.inputX + f.inputW;
                    const std::string where =
                        std::format("outlined {} lead {} floating {} required {}", outlined, lead, floating, required);
                    const Drawn cut = decor(f, longLabel, required, floating);
                    EXPECT_GT(cut.glyphs, 4) << where;
                    EXPECT_LT(cut.glyphs, static_cast<int>(longLabel.size())) << where;
                    EXPECT_LE(cut.textRight, end + fringe) << where;
                    EXPECT_GT(cut.textRight, end - dp(24)) << where; // the room is used
                    EXPECT_GE(cut.textLeft, f.p.x) << where;
                    EXPECT_LE(cut.right, f.p.x + f.w + fringe) << where;
                    const Drawn whole = decor(f, "Name", required, floating);
                    EXPECT_EQ(whole.glyphs, required ? 5 : 4) << where;
                    EXPECT_LE(whole.textRight, end) << where;
                }
}

// The outlined field's notch is the floating label's: as wide as the cut label drawn (and its 4dp on each side), inside
// the field's corners; a long label no longer opens the border past the field's end.
TEST_F(FieldLabelFitTest, TheOutlinedNotchIsAsWideAsTheCutLabel) {
    const float rnd = dp(widgets::shape().extraSmall);
    for (const bool required : {false, true})
        for (const std::string_view label : {std::string_view{"Name"}, longLabel}) {
            const auto f = fieldFrame(true, false);
            const Drawn d = decor(f, label, required, true);
            const auto [gap0, gap1] = widestGap(d.topEdge, f.p.x, f.p.x + f.w);
            const std::string where = std::format("'{}' required {}", label, required);
            EXPECT_GT(gap1 - gap0, dp(8)) << where; // there is a notch
            EXPECT_GE(gap0, f.p.x + rnd - fringe) << where;
            EXPECT_LE(gap1, f.p.x + f.w - rnd + fringe) << where;
            EXPECT_LE(gap0, d.textLeft) << where;
            EXPECT_GE(gap1, d.textRight - fringe) << where;
            EXPECT_LE(gap1, d.textRight + dp(4) + fringe) << where;
        }
}

// While the label floats up (focused) and back (unfocused), its cut follows its size and place: every frame within
// the room, the glyphs kept only growing on the way up and only shrinking on the way down (no ellipsis jumping back and
// forth), from the rest's cut to the floating one's and back.
TEST_F(FieldLabelFitTest, TheCutFollowsTheFloatingLabelSmoothly) {
    ASSERT_FALSE(motion::reduced());
    for (const bool outlined : {false, true})
        for (const bool lead : {false, true}) {
            const auto f = fieldFrame(outlined, lead);
            const float end = f.inputX + f.inputW;
            const std::string where = std::format("outlined {} lead {}", outlined, lead);
            const ImGuiID id = outlined ? 7 : 8;
            const int rest = decor(f, longLabel, true, false, id).glyphs;
            std::vector<int> up, down;
            std::set<float> places;
            for (int i = 0; i < 40; ++i) {
                const Drawn d = decor(f, longLabel, true, true, id);
                EXPECT_LE(d.textRight, end + fringe) << where << " frame " << i;
                up.push_back(d.glyphs);
                places.insert(d.textRight);
            }
            for (int i = 0; i < 40; ++i) {
                const Drawn d = decor(f, longLabel, true, false, id);
                EXPECT_LE(d.textRight, end + fringe) << where << " back, frame " << i;
                down.push_back(d.glyphs);
            }
            EXPECT_GT(places.size(), 5u) << where; // it moved over several frames
            EXPECT_GT(up.back(), rest) << where;   // bodySmall (and outlined, a wider room) shows more of it
            EXPECT_TRUE(std::ranges::is_sorted(up)) << where;
            EXPECT_TRUE(std::ranges::is_sorted(down, std::greater<>{})) << where;
            EXPECT_EQ(down.back(), rest) << where;
        }
}

// ---------------------------------------------------------------- the elements, under each design

namespace {

/// Renders its child, everything it draws unclipped but by its own clip rects, and keeps what it drew and its item.
class LabelExtent final : public Element {
public:
    static void declare(TypeBuilder<LabelExtent>&) {}
    void render(Frame& frame) override {
        frame.forEachChild([&](Frame::Child& child) {
            const ImVec2 top = ImGui::GetCursorScreenPos();
            m_drawn = collect([&] { child.render(); }, top.y);
            if (!child.isVisual()) return;
            m_min = ImGui::GetItemRectMin();
            m_max = ImGui::GetItemRectMax();
        });
    }
    Drawn m_drawn;
    ImVec2 m_min{}, m_max{};
};

/// A LabelExtent's record.
struct Shown {
    Drawn m_drawn;
    ImVec2 m_min{}, m_max{};
};

class FieldLabelElementsTest : public ::testing::Test {
protected:
    FieldLabelElementsTest() { m_h.registerType<LabelExtent>("LabelExtent"); }
    ~FieldLabelElementsTest() override {
        setTheme(Theme{});
        applyPendingTheme();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// Each field with a long label (the label in the field under Material, above it under Fluent), filled and outlined,
// empty (the label at rest) and with a value (floating), required or not: nothing drawn further right than with a short
// label, nor past the item but what the skin's drawOutset() allows.
TEST_F(FieldLabelElementsTest, ALongLabelStaysInsideEachField) {
    struct Control {
        ControlKind kind;
        std::string_view empty, filled; ///< the element with `{0}` for its other props, empty and with a value
    };
    const Control controls[] = {
        {ControlKind::TextField, "TextField {{ {0} }}", R"(TextField {{ text = "Ada", {0} }})"},
        {ControlKind::TextField, "TextArea {{ {0} }}", R"(TextArea {{ text = "Ada", {0} }})"},
        {ControlKind::TextField, R"(TextField {{ trailingIcon = "search", icon = "person", {0} }})",
         R"(TextField {{ text = "Ada", trailingIcon = "search", icon = "person", {0} }})"},
        {ControlKind::Dropdown, R"(ComboBox {{ options = {{ "a", "b" }}, {0} }})",
         R"(ComboBox {{ options = {{ "a", "b" }}, value = "a", {0} }})"},
        {ControlKind::SpinBox, "SpinBox {{ value = 3, {0} }}", "SpinBox {{ value = 3, {0} }}"},
        {ControlKind::TextField, "DatePicker {{ {0} }}", R"(DatePicker {{ date = "2026-01-15", {0} }})"},
    };
    for (const std::string_view design : {"material", "fluent"}) {
        run(std::format(R"(theme {{ design = "{}" }})", design));
        ASSERT_TRUE(applyPendingTheme());
        for (const Control& c : controls)
            for (const std::string_view variant : {"filled", "outlined"})
                for (const bool withValue : {false, true})
                    for (const bool required : {false, true}) {
                        const auto drawn = [&](std::string_view label) {
                            const std::string props = std::format(R"(width = 200, variant = "{}", label = "{}", {})",
                                                                  variant, label, required ? "required = true" : "");
                            const std::string element =
                                std::vformat(withValue ? c.filled : c.empty, std::make_format_args(props));
                            run(std::format("root = LabelExtent {{ {} }}", element));
                            m_h.renderFrames("root", 30); // the label settled
                            const LabelExtent& e = *m_h.instance<LabelExtent>("root");
                            return Shown{e.m_drawn, e.m_min, e.m_max};
                        };
                        const Shown shortOne = drawn("Name");
                        const Shown longOne = drawn(longLabel);
                        const std::string where =
                            std::format("{} {} {} value {} required {}", design, withValue ? c.filled : c.empty,
                                        variant, withValue, required);
                        EXPECT_FLOAT_EQ(longOne.m_max.x - longOne.m_min.x, dp(200)) << where;
                        EXPECT_LE(longOne.m_drawn.right, shortOne.m_drawn.right + fringe) << where;
                        const Outset o = skin().drawOutset(c.kind);
                        EXPECT_LE(longOne.m_drawn.right, longOne.m_max.x + o.right + fringe) << where;
                        EXPECT_GE(longOne.m_drawn.left, longOne.m_min.x - o.left - fringe) << where;
                    }
    }
}

namespace {

/// The glyphs of `ch` among `drawn`'s, told by their place in the font atlas: `ch` in any style's font at any style's
/// size that has it loaded (none loaded here, which could grow the atlas and move what was drawn).
std::vector<Glyph> glyphsOf(const Drawn& drawn, ImWchar ch) {
    std::vector<ImVec2> uvs;
    constexpr int styles = static_cast<int>(TextStyle::Count);
    for (int s = 0; s < styles; ++s)
        for (int z = 0; z < styles; ++z) {
            ImFontBaked* baked = font(static_cast<TextStyle>(s))->GetFontBaked(fontPixels(static_cast<TextStyle>(z)));
            if (!baked || !baked->IsGlyphLoaded(ch)) continue;
            if (const ImFontGlyph* g = baked->FindGlyphNoFallback(ch)) uvs.push_back({g->U0, g->V0});
        }
    std::vector<Glyph> out;
    for (std::size_t i = 0; i + 1 < drawn.glyphList.size(); i += 2) { // two triangles a glyph
        const Glyph& g = drawn.glyphList[i];
        if (std::ranges::any_of(uvs, [&](ImVec2 uv) { return uv.x == g.uv.x && uv.y == g.uv.y; })) out.push_back(g);
    }
    return out;
}

} // namespace

// A long required label keeps its asterisk: in every field, under Material (in the field, at rest and floating) and
// Fluent (above the box, and in the side column), empty or with a value, the label is cut with an ellipsis and one
// asterisk is drawn after it, inside the label's room: the field's width, Fluent's side column less its 12dp gap.
// Fluent's is its red one.
TEST_F(FieldLabelElementsTest, ALongRequiredLabelKeepsItsAsterisk) {
    const std::string_view controls[] = {
        "TextField {{ {0} }}",
        R"(TextField {{ text = "Ada", {0} }})",
        R"(TextArea {{ text = "Ada", {0} }})",
        R"(TextField {{ trailingIcon = "search", icon = "person", {0} }})",
        R"(ComboBox {{ options = {{ "a", "b" }}, value = "a", {0} }})",
        "SpinBox {{ value = 3, {0} }}",
        R"(DatePicker {{ date = "2026-01-15", {0} }})",
        R"(TimePicker {{ time = "09:30", {0} }})",
        R"(ColorPicker {{ color = "#336699", {0} }})",
    };
    for (const std::string_view design : {"material", "fluent"}) {
        run(std::format(R"(theme {{ design = "{}" }})", design));
        ASSERT_TRUE(applyPendingTheme());
        const bool fluentLook = design == "fluent";
        const std::string end = draw::ellipsis(fluentLook ? fluent::bodyStyle : TextStyle::BodyLarge);
        const ImWchar ellipsisChar = end == "..." ? ImWchar{'.'} : ImWchar{0x2026};
        for (const std::string_view control : controls)
            for (const std::string_view position : {"top", "side"}) {
                const std::string props = std::format(
                    R"(width = 200, label = "{}", required = true, labelPosition = "{}")", longLabel, position);
                const std::string element = std::vformat(control, std::make_format_args(props));
                run(std::format("root = LabelExtent {{ {} }}", element));
                m_h.renderFrames("root", 30); // the label settled
                const LabelExtent& e = *m_h.instance<LabelExtent>("root");
                const std::string where = std::format("{} {} {}", design, element, position);
                float roomEnd = e.m_max.x;
                if (fluentLook && position == "side")
                    roomEnd = e.m_min.x + std::round(dp(200) * fluent::horizontalLabelFraction) - dp(12);
                const std::vector<Glyph> stars = glyphsOf(e.m_drawn, '*');
                EXPECT_EQ(stars.size(), 1u) << where;
                if (stars.size() != 1) continue;
                const Glyph& star = stars.front();
                EXPECT_LE(star.right, roomEnd + fringe) << where;
                EXPECT_GE(star.left, e.m_min.x) << where;
                const std::vector<Glyph> ellipses = glyphsOf(e.m_drawn, ellipsisChar);
                EXPECT_FALSE(ellipses.empty()) << where;
                if (ellipses.empty()) continue;
                EXPECT_LE(ellipses.back().right, star.left + fringe) << where; // the asterisk after the cut
                if (fluentLook) {
                    const auto* fs = dynamic_cast<const FluentSkin*>(&skin());
                    ASSERT_NE(fs, nullptr);
                    EXPECT_EQ(star.col, fs->look().colors.paletteRedForeground3.u32()) << where;
                }
            }
    }
}
